/* Validate route ownership and apply admission checks during native waypoint conversion. */
enum { FP_DINO_PLAN_NODES=4096,FP_DINO_PLAN_WAYPOINTS=4096 };
static atomic_uint_fast64_t dino_query_serial;

static uint64_t *dino_private_submit(void *context,void *grid,uint64_t *handle,
                                     const FPGNativeRequest *request){
    (void)context;
    return stock_dino_full_query(grid,handle,request);
}

static void dino_private_cancel(void *context,void *grid,uint64_t handle){
    (void)context;
    stock_dino_cancel_query(grid,handle);
}

static uint64_t dino_current_route(void *dispatcher,uint64_t actor){
    unsigned row=UINT32_MAX;
    stock_dino_actor_row((unsigned char *)dispatcher+0x2f0,&row,actor);
    uintptr_t routes=read_pointer(dispatcher,0x438);
    if(row==UINT32_MAX||!routes||row>(UINTPTR_MAX-routes)/8)return UINT64_MAX;
    const void *record=(const void *)(routes+(size_t)row*8);
    return readable(record,8)?read_pointer(record,0):UINT64_MAX;
}

static int dino_same_move(FPDinoMoveContext *move,uint64_t actor,void *dispatcher){
    AcquireSRWLockShared(&dino_route_stop_lock);
    *move=dino_moves[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    return move->actor==actor&&move->dispatcher==dispatcher&&move->settings.valid&&
        move->world==atomic_load(&dino_route_stop_world)&&
        move->revision==atomic_load(&span_generation)&&
        move->proof_template.mode==FP_DINO_FULL_ROUTE_MODE;
}

#include "../dinosaur_native_exit_runtime.h"

/* All three stock waypoint converters obtain their navigation service from
   the route publisher at +0x2d8. The stop command has a separate receiver. */
static void *dino_route_navigation(const void *publisher){
    return readable(publisher,0x2e0)?(void *)read_pointer(publisher,0x2d8):NULL;
}

static void dino_retire_live_plan(int engine_live){
    dino_retire_crossing_candidate(engine_live);
}

static unsigned char dino_convert_with_admission(void *navigation,const void *corridor,
                                                  const float *origin,const float *goal,
                                                  const float *limit,FPGVector *output,
                                                  unsigned char *status){
    const uint64_t actor=dino_route_job_actor;
    if(!actor||!atomic_load(&water_world_active))
        return dino_stock_converter.convert(navigation,corridor,origin,goal,limit,output,status);
    /* Terrain validation is independent of whether this route has the
       profile and movement command required to build a bank detour. */
    if(stock_dino_stop_command&&(!atomic_load(&dino_terrain_ready)||!navigation||
       dino_route_navigation(dino_route_job_publisher)!=navigation))
        return dino_stock_converter.convert(navigation,corridor,origin,goal,limit,output,status);
    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact contact=dinosaur_contacts[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    const FPSpanSnapshot *snapshot=cached_spans();
    if(contact.id!=actor||contact.generation!=snapshot->generation||contact.span>=snapshot->count||
       GetTickCount()-contact.tick>400)
        return dino_stock_converter.convert(navigation,corridor,origin,goal,limit,output,status);
    if(!output||!status||output->count>output->capacity||
       output->count>SIZE_MAX/FP_DINOSAUR_WAYPOINT_BYTES)return 0;
    FPGVector shadow={0};
    const unsigned char *previous=output->data;
    if(output->count&&!readable(previous,(size_t)output->count*FP_DINOSAUR_WAYPOINT_BYTES))return 0;
    for(size_t i=0;i<output->count;i++){
        _Alignas(16) unsigned char point[FP_DINOSAUR_WAYPOINT_BYTES];
        memcpy(point,previous+i*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(point));
        stock_dino_append_waypoint(&shadow,point);
    }
    unsigned char next_status=*status;
    unsigned char ok=dino_stock_converter.convert(navigation,corridor,origin,goal,limit,&shadow,&next_status);
    dino_visit_stage(actor,DINO_VISIT_CONVERT,0,ok&&shadow.count>0);
    if(!ok||shadow.count>shadow.capacity||shadow.count>SIZE_MAX/FP_DINOSAUR_WAYPOINT_BYTES||
       (shadow.count&&!readable(shadow.data,(size_t)shadow.count*FP_DINOSAUR_WAYPOINT_BYTES))||
       (shadow.count&&!dino_check_stock_exit(snapshot,contact,&shadow,navigation,1))){
        dino_stock_converter.release(&shadow);
        return 0;
    }
    dino_stock_converter.release(output);
    *output=shadow;
    *status=next_status;
    return 1;
}
