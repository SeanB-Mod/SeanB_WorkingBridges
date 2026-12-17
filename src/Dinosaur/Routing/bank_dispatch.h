/* Use the latest pose when dispatching a bank request. Accept matching native streams. */
/* Use the engine's current sampled pose, including the ground pose after
   deck support has ended. Only the bank arrival queues the onward leg. */
typedef struct {
    uint64_t actor;
    unsigned world;
    DWORD tick;
    FPDinosaurBankExit position;
    int supported;
} FPDinoRecentPose;
static FPDinoRecentPose dino_recent_poses[256];
static SRWLOCK dino_recent_pose_lock=SRWLOCK_INIT;

static void dino_note_detour_pose(uint64_t actor,const float *position,int supported){
    if(actor&&atomic_load(&water_world_active)&&TryAcquireSRWLockExclusive(&dino_recent_pose_lock)){
        FPDinoRecentPose *recent=&dino_recent_poses[(actor^(actor>>32))&255];
        DWORD now=GetTickCount();
        unsigned world=atomic_load(&dino_route_stop_world);
        unsigned slot=(actor^(actor>>32))&255;
        int watching=!supported&&(atomic_load(&dino_bank_active[slot>>5])&(1u<<(slot&31)));
        if(watching||recent->actor!=actor||recent->world!=world||recent->supported!=supported||now-recent->tick>=100)
            *recent=(FPDinoRecentPose){actor,world,now,{position[0],position[1],position[2]},supported};
        ReleaseSRWLockExclusive(&dino_recent_pose_lock);
    }
    if(!actor||supported||!atomic_load(&dino_observe_detour_pose))return;
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    FPDinoRouteStop *pending=&dino_route_stops[(actor^(actor>>32))&255];
    FPDinoWaterDetour *trip=&pending->detour;
    if(pending->actor==actor&&pending->has_original_target&&
       trip->world==atomic_load(&dino_route_stop_world)&&
       trip->bridge_revision==atomic_load(&span_generation)&&
       !pending->ready_to_dispatch&&trip->phase==FP_DINO_DETOUR_TO_BANK&&
       pending->bank_route_accepted&&
       dinosaur_detour_arrived(trip,(FPDinosaurBankExit){position[0],position[1],position[2]},0)){
        pending->bank_response_pending=0;
        pending->ready_to_dispatch=1;
        atomic_fetch_add(&dino_route_dispatch_ready,1);
    }
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
}

/* This runs after stock has drained the movement command queue. A queue call
   here appends work for the next stock dispatch, outside its current pass. */
static void dino_dispatch_bank_position(void *dispatcher,const void *registry_context){
    stock_dino_dispatch_moves(dispatcher);
    if(!dispatcher||!atomic_load(&water_world_active)||!dino_bank_grid_index||
       !dino_bank_terrain_index)return;
    const void *registry=NULL;
    if(registry_context)memcpy(&registry,registry_context,sizeof(registry));
    FPDinosaurTerrainView terrain;
    if(!dinosaur_bank_registry_view(&terrain,&dino_bank_methods,registry,
                                    *dino_bank_grid_index,*dino_bank_terrain_index))return;
    atomic_store(&dino_scheduler_grid,(uintptr_t)terrain.grid);
    atomic_store(&dino_terrain_ready,1);
#ifdef FP_DINO_NARROW_STRIP_TRIAL
    dino_refresh_strip_banks(&terrain);
#endif
    dino_sample_admissions(&terrain);
    dino_request_native_exit(dispatcher,&terrain);
    dino_poll_crossing_candidate(dispatcher,&terrain);
    dino_poll_reach_banks(dispatcher,registry,&terrain);
    if(!atomic_load(&dino_route_dispatch_ready))return;
    for(unsigned i=0;i<sizeof(dino_route_stops)/sizeof(*dino_route_stops);i++){
        FPDinoRouteStop next={0};
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        FPDinoRouteStop *pending=&dino_route_stops[i];
        const FPDinoWaterDetour *trip=&pending->detour;
        if(pending->dispatcher==dispatcher&&pending->ready_to_dispatch){
            pending->ready_to_dispatch=0;
            atomic_fetch_sub(&dino_route_dispatch_ready,1);
            if(pending->actor&&pending->settings.valid&&trip->claim&&
               (trip->phase==FP_DINO_DETOUR_TO_BANK||trip->phase==FP_DINO_DETOUR_TO_WATER)&&
               trip->bank_request&&trip->water_request&&
               trip->bank_geometry&&trip->bank_points&&
               trip->world==atomic_load(&dino_route_stop_world)&&
               trip->bridge_revision==atomic_load(&span_generation))
                next=*pending;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
        if(!next.actor)continue;
        const FPDinoPositionSettings *settings=&next.settings;
        if(next.detour.phase==FP_DINO_DETOUR_TO_WATER){
            if(next.has_original_target&&next.detour.world==atomic_load(&dino_route_stop_world)&&
               next.detour.bridge_revision==atomic_load(&span_generation)&&
               atomic_load(&water_world_active))
                stock_dino_queue_transform(dispatcher,next.actor,next.original_target,
                    settings->scalar,settings->mode,settings->origin_override,
                    settings->goal_settings,settings->flags,settings->options);
            continue;
        }
        const FPDinosaurBankExit bank=next.detour.bank;
        AcquireSRWLockShared(&dinosaur_contact_lock);
        FPDinosaurContact support=dinosaur_contacts[(next.actor^(next.actor>>32))&255];
        ReleaseSRWLockShared(&dinosaur_contact_lock);
        const FPDinosaurBankExit origin=next.detour.bank_origin;
        float bank_floor=isfinite(bank.x)&&isfinite(bank.z)
            ?dinosaur_dry_bank_y(&terrain,bank.x,bank.z):NAN;
        if(!isfinite(bank.x)||!isfinite(bank.y)||!isfinite(bank.z)||!isfinite(settings->scalar)||
           !isfinite(settings->position_w)||!isfinite(bank_floor)||fabsf(bank_floor-bank.y)>.25f||
           support.id!=next.actor||support.generation!=next.detour.bridge_revision||
           GetTickCount()-support.tick>400||!(hypotf(support.x-origin.x,support.z-origin.z)<=.25f)||
           next.detour.world!=atomic_load(&dino_route_stop_world)||
           next.detour.bridge_revision!=atomic_load(&span_generation)||
           !atomic_load(&water_world_active)){
            AcquireSRWLockExclusive(&dino_route_stop_lock);
            FPDinoWaterDetour *current=&pending->detour;
            if(pending->actor==next.actor&&pending->dispatcher==dispatcher&&
               current->claim==next.detour.claim&&current->bank_request==next.detour.bank_request&&
               current->world==next.detour.world&&current->bridge_revision==next.detour.bridge_revision)
                dinosaur_detour_route_failed(current,support.id==next.actor&&
                    support.generation==atomic_load(&span_generation)&&GetTickCount()-support.tick<=400);
            ReleaseSRWLockExclusive(&dino_route_stop_lock);
            continue;
        }
        _Alignas(16) float position[4]={bank.x,bank.y,bank.z,settings->position_w};
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        int current=pending->actor==next.actor&&pending->dispatcher==dispatcher&&
            pending->detour.claim==next.detour.claim&&
            pending->detour.bank_request==next.detour.bank_request&&
            pending->detour.world==atomic_load(&dino_route_stop_world)&&
            pending->detour.bridge_revision==atomic_load(&span_generation)&&
            pending->detour.phase==FP_DINO_DETOUR_TO_BANK;
        if(current){
            pending->bank_response_pending=1;
            pending->bank_route_accepted=0;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
        if(!current)continue;
        stock_dino_queue_position(dispatcher,next.actor,position,settings->scalar,settings->mode,
                                  settings->origin_override,settings->goal_settings,
                                  settings->flags,settings->options);
    }
}

/* A new calculation may reach the same bank by a different edge. Only
   publish the geometry that was checked before the stop and dispatch. */
static int dino_accept_bank_stream(void *manager,uint64_t actor,const void *stream){
    if(!actor||!atomic_load(&water_world_active))return 1;
    FPDinoRouteStop *pending=&dino_route_stops[(actor^(actor>>32))&255];
    AcquireSRWLockShared(&dino_route_stop_lock);
    int matching=pending->actor==actor&&(pending->publisher?pending->publisher:pending->dispatcher)==manager&&
        pending->bank_response_pending;
    FPDinoWaterDetour trip=matching?pending->detour:(FPDinoWaterDetour){0};
    ReleaseSRWLockShared(&dino_route_stop_lock);
    if(!matching||!readable(stream,0xa0+sizeof(FPDinosaurBankExit)))return 1;
    FPDinosaurBankExit goal;
    memcpy(&goal,(const unsigned char *)stream+0xa0,sizeof(goal));
    if(!dinosaur_same_position(goal,trip.bank,.25f))return 1;
    size_t count;
    const void *records;
    memcpy(&count,stream,sizeof(count));
    memcpy(&records,(const unsigned char *)stream+8,sizeof(records));
    size_t bytes=count<=SIZE_MAX/FP_DINOSAUR_WAYPOINT_BYTES?count*FP_DINOSAUR_WAYPOINT_BYTES:0;
    uint64_t geometry=bytes&&readable(records,bytes)?dinosaur_route_geometry(records,bytes,count):0;
    int verified=geometry&&((geometry==trip.bank_geometry&&count==trip.bank_points)||
        (dinosaur_route_reaches(records,bytes,count,trip.bank,.25f)&&
         dino_admitted_bank(actor,geometry,trip.bank)));

    AcquireSRWLockExclusive(&dino_route_stop_lock);
    if(pending->actor==actor&&(pending->publisher?pending->publisher:pending->dispatcher)==manager&&
       pending->bank_response_pending&&
       pending->detour.world==trip.world&&pending->detour.claim==trip.claim&&
       pending->detour.bank_request==trip.bank_request){
        verified=verified&&trip.world==atomic_load(&dino_route_stop_world)&&
            trip.bridge_revision==atomic_load(&span_generation)&&
            pending->detour.phase==FP_DINO_DETOUR_TO_BANK;
        /* Keep classifying automatic retries of the same command. The
           planner owns replacement of this proof when it picks a new bank. */
        pending->bank_route_accepted=verified;
        if(!verified){
            pending->bank_failed=1;
            dinosaur_detour_route_failed(&pending->detour,1);
        }
    }
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
    if(!verified)dino_retry_rejected_bank(actor,geometry);
    return verified;
}
