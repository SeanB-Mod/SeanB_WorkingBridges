/* Retain region ownership during a crossing and extend timeouts only for eligible moves. */
/* A crossing owns its destination regions until its movement leg clears.
   The service pointer is an identity, never an invitation to call a retired
   world's provider. Only the matching scheduler can poll or release it. */
typedef struct {
    FPDinoCrossingOwner owner;
    void *navigation;
    FPDinoNativeCorridor region[FP_DINO_BRIDGE_CROSSING_POINTS-1];
    unsigned count;
} FPDinoCrossingRegions;

static int dino_release_crossing_regions(FPDinoCrossingRegions *regions,void *navigation){
    if(!navigation||regions->navigation!=navigation)return 0;
    for(unsigned i=0;i<regions->count;i++)
        dino_release_corridor(dino_stock_corridor,navigation,&regions->region[i]);
    *regions=(FPDinoCrossingRegions){0};
    return 1;
}

static int dino_pin_crossing_regions(FPDinoCrossingRegions *regions,
    FPDinoCrossingOwner owner,void *navigation,const FPSurveyGrid *grid,
    unsigned char profile,const FPDinoCrossingRoute *route){
    if(regions->navigation||!navigation||!grid||!route||!owner.actor||!owner.task)return 0;
    const unsigned count=FP_DINO_BRIDGE_CROSSING_POINTS-1;
    uint32_t cells[FP_DINO_BRIDGE_CROSSING_POINTS-1];
    for(unsigned i=0;i<count;i++){
        FPDinosaurBankExit point=route->deck[i+1];
        if(!fpg_cell(point.x,point.z,grid->ox,grid->oz,grid->step,grid->nx,grid->nz,&cells[i]))
            return 0;
    }
    regions->navigation=navigation;
    regions->owner=owner;
    for(unsigned i=0;i<count;i++){
        if(!dino_pin_destination_region(dino_stock_corridor,navigation,profile,cells[i],
                                        &regions->region[i])){
            dino_release_crossing_regions(regions,navigation);
            return 0;
        }
        regions->count++;
    }
    return 1;
}

typedef struct {
    const FPDinoCrossingRoute *route;
    const FPDinoCrossingRegions *regions;
    unsigned cursor;
} FPDinoCrossingKeyCursor;

static int dino_crossing_region_key(void *context,FPDinoCrossingOwner owner,
                                    FPDinosaurBankExit point,uint64_t *key){
    FPDinoCrossingKeyCursor *cursor=context;
    const FPDinoCrossingRegions *regions=cursor->regions;
    unsigned index=cursor->cursor;
    if(index>=regions->count||!dinosaur_crossing_same_owner(regions->owner,owner)||
       !dinosaur_same_position(point,cursor->route->deck[index+1],.001f)||
       !dino_destination_region_key(dino_stock_region_ready,regions->navigation,
                                     &regions->region[index],key))return 0;
    cursor->cursor++;
    return 1;
}

static int dino_poll_crossing_regions(const FPDinoCrossingRegions *regions,
    FPDinoCrossingOwner owner,void *navigation,const FPDinoCrossingRoute *route,
    float position_w,FPDinoCrossingWaypoints *waypoints){
    if(!navigation||regions->navigation!=navigation||
       !dinosaur_crossing_same_owner(owner,regions->owner))return 0;
    FPDinoCrossingKeyCursor cursor={route,regions,0};
    return dinosaur_prepare_crossing_waypoints(waypoints,owner,route,position_w,
                                                dino_crossing_region_key,&cursor);
}

typedef struct {
    FPDinoCrossingOwner owner;
    FPDinoMoveContext move;
    FPDinosaurBankExit origin,destination;
    void *publisher,*navigation;
    unsigned span,entry;
} FPDinoCrossingOffer;

typedef struct {
    FPDinoCrossingOffer offer;
    FPDinosaurBridgeCrossing crossing;
    FPDinoPairedBuild pair;
    FPDinoCrossingRegions regions;
    FPDinoNativeCorridor joins[2],bank_refs[2];
    uint32_t join_cells[2];
    FPDinoCrossingRoute route;
    FPDinoCrossingWaypoints waypoints;
    FPGVector stream;
    FPDinoNativeCorridor crossing_corridor;
    const void *published_stream,*published_records;
    size_t published_count;
    unsigned reported_cursor,reported_flags;
    DWORD motion_sample_tick;
    DWORD grid_refresh_started;
    DWORD protected_stop_tick;
    FPDinosaurBankExit timeout_pose;
    float timeout_last_progress,timeout_elapsed;
    unsigned timeout_reported;
    FPDinosaurContact deck_contact;
    unsigned state,proof_nodes_only,worker_wait_logged,join_mask;
    FPDinoLegStatus worker_leg_status;
    DWORD deadline;
    unsigned char nodes[2][FP_DINO_PLAN_NODES*FP_DINO_NATIVE_NODE_BYTES];
    unsigned char points[2][FP_DINO_PLAN_WAYPOINTS*FP_DINOSAUR_WAYPOINT_BYTES];
    unsigned char crossing_nodes[(2*FP_DINO_PLAN_NODES+FP_DINO_BRIDGE_CROSSING_POINTS)*FP_DINO_NATIVE_NODE_BYTES];
} FPDinoCrossingCandidate;

enum { FP_DINO_CROSSING_OFFERED=1,FP_DINO_CROSSING_PROVING,
       FP_DINO_CROSSING_REGIONS,FP_DINO_CROSSING_CORRIDOR,
       FP_DINO_CROSSING_PREPARED,FP_DINO_CROSSING_PUBLISHED };
static FPDinoCrossingCandidate dino_crossing_candidate;
static SRWLOCK dino_crossing_candidate_lock=SRWLOCK_INIT;
static uint64_t dino_crossing_last_task;


static void dino_trace_stop_grid(uint64_t actor,const char *stage){
    if(!TryAcquireSRWLockShared(&dino_crossing_candidate_lock))return;
    const FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    if(candidate->state==FP_DINO_CROSSING_PUBLISHED&&offer->owner.actor==actor){
        const unsigned revision=readable(offer->move.grid,0x828)?read_u32(offer->move.grid,0x824):UINT_MAX;
        char line[204];
        snprintf(line,sizeof(line),
                 "DINOSAUR BRIDGE STOP GRID actor=%llx stage=%s route=%llx proof=%u live=%u contact=%u\r\n",
                 (unsigned long long)actor,stage,(unsigned long long)offer->move.route,
                 offer->owner.grid_revision,revision,(unsigned)(candidate->deck_contact.id==actor));
        startup_log_line(line);
    }
    ReleaseSRWLockShared(&dino_crossing_candidate_lock);
}

static void dino_trace_crossing_move_tick(uint64_t actor,unsigned char result,const void *node,const void *frame){
    if(!TryAcquireSRWLockShared(&dino_crossing_candidate_lock))return;
    const FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const unsigned stage=candidate->state;
    const uint64_t command=stage&&candidate->offer.owner.actor==actor?
        candidate->offer.owner.task:0;
    ReleaseSRWLockShared(&dino_crossing_candidate_lock);
    if(!command||!readable(node,0x14)||!readable(frame,sizeof(uintptr_t)))return;
    const unsigned char *state=(const unsigned char *)read_pointer(frame,0)+read_u32(node,0x10);
    if(!readable(state,0x11e))return;
    static atomic_uint_fast64_t reported;
    if(atomic_exchange(&reported,command)==command)return;
    float remaining;
    memcpy(&remaining,state+0x118,sizeof(remaining));
    char line[230];
    snprintf(line,sizeof(line),
             "DINOSAUR BRIDGE TASK result actor=%llx command=%llx stage=%u result=%u mode=%u countdown=%.3f\r\n",
             (unsigned long long)actor,(unsigned long long)command,stage,(unsigned)result,
             read_u32(state,0x38),remaining);
    startup_log_line(line);
}

/* Only postpone the expiration branch. The stock tick still processes
   cancellation, arrival and its usual movement state transitions. */
static void dino_extend_crossing_timeout(uint64_t actor,const void *node,const void *frame,float delta,int drinking){
    if(actor!=atomic_load(&dino_crossing_actor)||!readable(node,0x14)||
       !readable(frame,sizeof(uintptr_t))||!TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return;
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoMoveContext move;
    const unsigned slot=(actor^(actor>>32))&255;
    AcquireSRWLockShared(&dino_route_stop_lock);
    move=dino_moves[slot];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    if(candidate->state!=FP_DINO_CROSSING_PUBLISHED||offer->owner.actor!=actor||
       move.actor!=actor||move.command!=offer->owner.task||move.world!=offer->owner.world||
       move.world!=atomic_load(&dino_route_stop_world)||move.revision!=atomic_load(&span_generation)||
       move.revision!=offer->owner.bridge_revision||move.grid!=offer->move.grid||
       !readable(move.grid,0x828)||read_u32(move.grid,0x824)!=offer->owner.grid_revision)
        goto done;
    candidate->timeout_elapsed+=delta;
    if(candidate->timeout_elapsed>180.f)goto done;
    AcquireSRWLockShared(&dino_recent_pose_lock);
    const FPDinoRecentPose pose=dino_recent_poses[slot];
    ReleaseSRWLockShared(&dino_recent_pose_lock);
    if(pose.actor!=actor||pose.world!=move.world||GetTickCount()-pose.tick>400)goto done;
    if(hypotf(pose.position.x-candidate->timeout_pose.x,pose.position.z-candidate->timeout_pose.z)>=.15f){
        candidate->timeout_pose=pose.position;
        candidate->timeout_last_progress=candidate->timeout_elapsed;
    }
    if(candidate->timeout_elapsed-candidate->timeout_last_progress>3.f)goto done;
    const uintptr_t data=read_pointer(frame,0);
    const unsigned offset=read_u32(node,0x10);
    if(!data||offset>UINTPTR_MAX-data)goto done;
    unsigned char *state=(unsigned char *)(data+offset);
    const unsigned timer=drinking?0x90:0x118;
    if(drinking){
        if(!readable(state,timer+sizeof(float))||state[0x88]||state[0x8c])goto done;
    }else if(!readable(state,0x11e)||read_u32(state,0x38)!=0)goto done;
    const float remaining=read_float(state,timer);
    if(isfinite(remaining)&&remaining>0.f&&remaining<=delta){
        const float extended=delta+.5f;
        memcpy(state+timer,&extended,sizeof(extended));
        if(!candidate->timeout_reported++){
            startup_log_line(drinking?"DINOSAUR BRIDGE TASK extended drinking-action timeout\r\n":
                                     "DINOSAUR BRIDGE TASK extended verified crossing timeout\r\n");
        }
    }
done:
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
}
