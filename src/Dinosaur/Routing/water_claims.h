/* Follow water claims through query preparation, publication and movement callbacks. */
static void dino_trace_stage(unsigned flag,const char *stage,uint64_t actor,uint64_t detail){
    if(atomic_load(&dino_water_trace_stages)&flag)return;
    if(atomic_fetch_or(&dino_water_trace_stages,flag)&flag)return;
    char line[144];
    snprintf(line,sizeof(line),"DINOSAUR WATER TRACE %s actor=%llx detail=%llx\r\n",stage,
             (unsigned long long)actor,(unsigned long long)detail);
    startup_log_line(line);
}

typedef struct {
    uint64_t actor;
    const void *frame;
    unsigned generation;
    DWORD tick;
    size_t count;
    uint64_t points[64];
} FPDinoWaterQueryTrace;

static FPDinoWaterQueryTrace dino_water_query_trace[16];
typedef struct {
    uint64_t actor,water;
    unsigned generation,span;
    DWORD tick;
    float x,z,target[3];
    int have_target;
} FPDinoWaterRouteTrace;

static _Thread_local FPDinoWaterRouteTrace *active_dino_water_claim;
static FPDinoWaterRouteTrace dino_water_pending_trace;
enum { FP_DINO_EDGE_PROBE_POINTS=5 };
static struct {
    FPDinoWaterRouteTrace route;
    FPDinosaurBankExit edge,landings[FP_DINO_EDGE_PROBE_POINTS];
    unsigned landing_count;
    size_t points;
    unsigned serial;
} dino_pending_exit;
static struct {
    uint64_t actor,water;
    unsigned generation,span;
    FPDinosaurBankExit exits[2];
    unsigned count;
} dino_sampled_banks;

static void dino_sample_water_banks(void *movement,const void *job){
    if(atomic_load(&water_world_active)&&dino_bank_grid_index&&dino_bank_terrain_index&&
       (!atomic_load(&dino_terrain_ready)||atomic_load(&dino_admissions_waiting)||atomic_load(&dino_landing_pending))){
        FPDinosaurTerrainView terrain;
        if(dinosaur_bank_terrain_view(&terrain,&dino_bank_methods,job,
                                      *dino_bank_grid_index,*dino_bank_terrain_index)){
            atomic_store(&dino_terrain_ready,1);
            dino_sample_admissions(&terrain);
        }
    }
    if(atomic_load(&dino_water_stream_trace_complete)&&!atomic_load(&dino_water_banks_ready)&&
       atomic_load(&water_world_active)){
        AcquireSRWLockShared(&dino_water_trace_lock);
        FPDinoWaterRouteTrace trace=dino_pending_exit.route;
        FPDinosaurBankExit edge=dino_pending_exit.edge,landings[FP_DINO_EDGE_PROBE_POINTS];
        unsigned landing_count=dino_pending_exit.landing_count;
        memcpy(landings,dino_pending_exit.landings,landing_count*sizeof(*landings));
        size_t points=dino_pending_exit.points;
        unsigned serial=dino_pending_exit.serial;
        ReleaseSRWLockShared(&dino_water_trace_lock);
        const FPSpanSnapshot *snapshot=cached_spans();
        FPDinosaurTerrainView view;
        int expired=trace.generation!=snapshot->generation||GetTickCount()-trace.tick>2000;
        if(!expired&&trace.actor&&trace.span<snapshot->count&&
           dinosaur_bank_terrain_view(&view,&dino_bank_methods,job,
                                      *dino_bank_grid_index,*dino_bank_terrain_index)){
            float height=INFINITY;
            FPDinosaurBankExit landing=edge;
            for(unsigned i=0;i<landing_count;i++){
                float y=dinosaur_stock_ground_y(&view,landings[i].x,landings[i].z);
                if(isfinite(y)&&y<height){
                    height=y;
                    landing=landings[i];
                }
            }
            if(!isfinite(height)||edge.y-height<=.5f){
                AcquireSRWLockExclusive(&dino_water_trace_lock);
                if(dino_pending_exit.serial==serial)atomic_store(&dino_water_stream_trace_complete,0);
                ReleaseSRWLockExclusive(&dino_water_trace_lock);
                stock_dino_apply_motion(movement);
                return;
            }
            FPDinosaurBankExit exits[2]={{0}};
            unsigned count=dinosaur_bank_exits(&snapshot->spans[trace.span],
                                              dinosaur_dry_bank_y,&view,exits);
            AcquireSRWLockExclusive(&dino_water_trace_lock);
            int record=dino_pending_exit.serial==serial&&atomic_load(&dino_water_stream_trace_complete)&&
                       !atomic_load(&dino_water_banks_ready);
            if(record){
                dino_sampled_banks.actor=trace.actor;
                dino_sampled_banks.water=trace.water;
                dino_sampled_banks.generation=trace.generation;
                dino_sampled_banks.span=trace.span;
                dino_sampled_banks.count=count;
                memcpy(dino_sampled_banks.exits,exits,count*sizeof(*exits));
                atomic_store(&dino_water_banks_ready,1);
            }
            ReleaseSRWLockExclusive(&dino_water_trace_lock);
            if(record){
                char line[330];
                snprintf(line,sizeof(line),"DINOSAUR UNSAFE EXIT actor=%llx water=%llx span=%u "
                    "points=%zu edge=%.3f,%.3f,%.3f landing=%.3f,%.3f,%.3f drop=%.3f "
                    "banks=%u first=%.3f,%.3f,%.3f second=%.3f,%.3f,%.3f\r\n",
                    (unsigned long long)trace.actor,(unsigned long long)trace.water,trace.span,points,
                    edge.x,edge.y,edge.z,landing.x,height,landing.z,edge.y-height,count,
                    exits[0].x,exits[0].y,exits[0].z,exits[1].x,exits[1].y,exits[1].z);
                startup_log_line(line);
            }
        }else if(expired){
            AcquireSRWLockExclusive(&dino_water_trace_lock);
            if(dino_pending_exit.serial==serial)atomic_store(&dino_water_stream_trace_complete,0);
            ReleaseSRWLockExclusive(&dino_water_trace_lock);
        }
    }
    stock_dino_apply_motion(movement);
}

static void dino_trace_water_query(const void *node,const void *frame,unsigned char status,uint64_t actor){
    if(atomic_load(&dino_water_trace_complete))return;
    const FPWaterGoalList *result=dinosaur_water_results(node,frame,status);
    if(!result||!result->count)return;
    FPDinoWaterQueryTrace trace={.actor=actor,.frame=*(const void *const *)frame,
        .generation=cached_spans()->generation,.tick=GetTickCount()};
    const size_t slots=sizeof(trace.points)/sizeof(trace.points[0]);
    trace.count=result->count<slots?result->count:slots;
    memcpy(trace.points,result->ids,trace.count*sizeof(trace.points[0]));
    dino_trace_stage(1,"query",actor,result->count);
    AcquireSRWLockExclusive(&dino_water_trace_lock);
    dino_water_query_trace[actor%16]=trace;
    ReleaseSRWLockExclusive(&dino_water_trace_lock);
}

static int dino_trace_prepare(const void *frame,const void *context,FPDinoWaterRouteTrace *trace,
                              FPDinoWaterQueryTrace *query){
    if(atomic_load(&dino_water_trace_complete)||!atomic_load(&water_world_active))return 0;
    uint64_t actor=*(const uint64_t *)((const char *)context+0x40);
    const void *data=*(const void *const *)frame;
    AcquireSRWLockShared(&dino_water_trace_lock);
    *query=dino_water_query_trace[actor%16];
    ReleaseSRWLockShared(&dino_water_trace_lock);
    const FPSpanSnapshot *snapshot=cached_spans();
    DWORD now=GetTickCount();
    if(!actor||!data||query->actor!=actor||query->generation!=snapshot->generation||
       now-query->tick>15000)return 0;
    if(query->frame!=data){
        dino_trace_stage(2,"claim-different-frame",actor,0);
        return 0;
    }

    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact support=dinosaur_contacts[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    if(support.id!=actor||support.generation!=query->generation||
       support.span>=snapshot->count||now-support.tick>400){
        dino_trace_stage(4,"claim-without-deck-contact",actor,0);
        return 0;
    }
    *trace=(FPDinoWaterRouteTrace){.actor=actor,.generation=query->generation,.span=support.span,
        .tick=now,.x=support.x,.z=support.z};
    return 1;
}

static void dino_trace_publish(void *node,const void *frame,FPDinoWaterRouteTrace *trace,
                               FPDinoWaterQueryTrace *query){
    FPWaterGoalList water={query->count,query->points,query->count};
    trace->water=dinosaur_claimed_water(node,frame,&water);
    if(!trace->water)return;
    dino_trace_stage(8,"claimed-water",trace->actor,trace->water);
    if(trace->have_target)dino_trace_stage(16,"move-request",trace->actor,trace->water);
    /* Log the claim even if the movement child uses another entry point. */
    if(!(atomic_load(&dino_water_trace_stages)&64)){
        void *manager=*(void *const *)((const char *)node+0x80);
        float water_position[3];
        if(manager&&dinosaur_goal_position(manager,trace->water,water_position)&&
           !(atomic_fetch_or(&dino_water_trace_stages,64)&64)){
            char line[256];
            snprintf(line,sizeof(line),"DINOSAUR WATER CLAIM actor=%llx water=%llx span=%u "
                "from=%.3f,%.3f point=%.3f,%.3f,%.3f\r\n",
                (unsigned long long)trace->actor,(unsigned long long)trace->water,trace->span,
                trace->x,trace->z,water_position[0],water_position[1],water_position[2]);
            startup_log_line(line);
        }
    }
    AcquireSRWLockExclusive(&dino_water_trace_lock);
    if(!dino_water_pending_trace.actor||trace->tick-dino_water_pending_trace.tick>15000)
        dino_water_pending_trace=*trace;
    else if(trace->have_target&&trace->actor==dino_water_pending_trace.actor&&
            trace->water==dino_water_pending_trace.water&&
            trace->generation==dino_water_pending_trace.generation){
        memcpy(dino_water_pending_trace.target,trace->target,sizeof(trace->target));
        dino_water_pending_trace.have_target=1;
    }
    ReleaseSRWLockExclusive(&dino_water_trace_lock);
}

static void dino_trace_claim_start(void *node,const void *frame,const void *context){
    FPDinoWaterRouteTrace trace;
    FPDinoWaterQueryTrace query;
    if(!dino_trace_prepare(frame,context,&trace,&query)){
        stock_claim_start(node,frame,context);
        return;
    }
    FPDinoWaterRouteTrace *outer=active_dino_water_claim;
    active_dino_water_claim=&trace;
    stock_claim_start(node,frame,context);
    active_dino_water_claim=outer;
    dino_trace_publish(node,frame,&trace,&query);
}

static unsigned char dino_trace_claim_tick(void *node,const void *frame,const void *context){
    FPDinoWaterRouteTrace trace;
    FPDinoWaterQueryTrace query;
    if(!dino_trace_prepare(frame,context,&trace,&query))return stock_claim_tick(node,frame,context);
    FPDinoWaterRouteTrace *outer=active_dino_water_claim;
    active_dino_water_claim=&trace;
    unsigned char status=stock_claim_tick(node,frame,context);
    active_dino_water_claim=outer;
    dino_trace_publish(node,frame,&trace,&query);
    return status;
}

static void dino_trace_move_start(void *node,const void *frame,const void *context){
    FPDinoWaterRouteTrace *trace=active_dino_water_claim;
    if(trace&&trace->actor==*(const uint64_t *)((const char *)context+0x40)){
        const float *goal=stock_dino_move_goal(node,frame);
        if(goal){
            memcpy(trace->target,goal,sizeof(trace->target));
            trace->have_target=isfinite(trace->target[0])&&isfinite(trace->target[1])&&
                               isfinite(trace->target[2]);
        }
    }
    stock_dino_move_start(node,frame,context);
}

static void dino_trace_waypoint(void *manager,uint64_t actor,const float *position,uint64_t key){
    if(!atomic_load(&dino_water_trace_complete)&&atomic_load(&water_world_active)){
        FPDinoWaterRouteTrace trace;
        AcquireSRWLockShared(&dino_water_trace_lock);
        trace=dino_water_pending_trace;
        ReleaseSRWLockShared(&dino_water_trace_lock);
        if(trace.actor==actor&&trace.water&&GetTickCount()-trace.tick<=15000&&
           cached_spans()->generation==trace.generation&&!atomic_exchange(&dino_water_trace_complete,1)){
            char line[320];
            snprintf(line,sizeof(line),"DINOSAUR WATER ROUTE actor=%llx water=%llx span=%u from=%.3f,%.3f "
                "request=%d goal=%.3f,%.3f,%.3f observed=%.3f,%.3f,%.3f key=%llx\r\n",
                (unsigned long long)actor,(unsigned long long)trace.water,trace.span,trace.x,trace.z,
                trace.have_target,trace.target[0],trace.target[1],trace.target[2],
                position[0],position[1],position[2],
                (unsigned long long)key);
            startup_log_line(line);
        }
    }
    stock_dino_waypoint(manager,actor,position,key);
}
