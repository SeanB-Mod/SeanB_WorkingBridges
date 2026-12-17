/* Coordinate asynchronous bank queries with the waiting behaviour and its ticket. */
typedef struct {
    FPDinoReachProfile request;
    FPDinosaurBankExit origin,goal;
    unsigned generation,span,entry,local_test;
    uint64_t ticket;
    void *movement_dispatcher;
} FPDinoReachBankOffer;
static SRWLOCK dino_reach_offer_lock=SRWLOCK_INIT;
static SRWLOCK dino_reach_broker_lock=SRWLOCK_INIT;
static FPDinoReachBankOffer dino_reach_offer;
static FPGBroker dino_reach_broker;
typedef struct {
    uint64_t actor,ticket;
    const void *node;
    uintptr_t frame_data;
    unsigned world,generation,verdict,span,entry;
    DWORD deadline;
    FPDinosaurBankExit goal,bank;
} FPDinoReachWait;
static FPDinoReachWait dino_reach_waits[256];
static uint64_t dino_reach_ticket;

static void dino_clear_reach_wait(uint64_t actor,const void *node){
    if(!actor)return;
    AcquireSRWLockExclusive(&dino_reach_offer_lock);
    FPDinoReachWait *wait=&dino_reach_waits[(actor^(actor>>32))&255];
    if(wait->actor==actor&&wait->node==node)wait->ticket=0;
    ReleaseSRWLockExclusive(&dino_reach_offer_lock);
}

static int dino_reach_wait_result(uint64_t actor,const void *node,uintptr_t frame_data){
    if(!actor||!frame_data)return -1;
    int result=-1;
    FPDinoAcceptedGoal accepted={0};
    AcquireSRWLockExclusive(&dino_reach_offer_lock);
    FPDinoReachWait *wait=&dino_reach_waits[(actor^(actor>>32))&255];
    if(wait->ticket&&wait->actor==actor&&wait->node==node&&wait->frame_data==frame_data){
        if(wait->world!=atomic_load(&dino_route_stop_world)||
           wait->generation!=atomic_load(&span_generation)||(LONG)(GetTickCount()-wait->deadline)>=0)
            result=2;
        else result=(int)wait->verdict;
        if(result==1)accepted=(FPDinoAcceptedGoal){actor,wait->world,wait->generation,GetTickCount(),wait->goal,wait->bank,wait->span,wait->entry};
        if(result)wait->ticket=0;
    }
    ReleaseSRWLockExclusive(&dino_reach_offer_lock);
    if(accepted.actor){
        AcquireSRWLockExclusive(&dino_accepted_goal_lock);
        unsigned slot=(actor^(actor>>32))&255;
        dino_accepted_goals[slot]=accepted;
        dino_bridge_approved_goals[slot]=accepted;
        dino_bridge_approval_reports[slot]=0;
        ReleaseSRWLockExclusive(&dino_accepted_goal_lock);
        char line[180];
        snprintf(line,sizeof(line),"DINOSAUR BRIDGE REACH accepted actor=%llx goal=%.2f,%.2f,%.2f\r\n",
                 (unsigned long long)actor,accepted.goal.x,accepted.goal.y,accepted.goal.z);
        startup_log_line(line);
    }
    return result;
}

static void dino_poll_reach_banks_locked(void *dispatcher,const void *registry,FPDinosaurTerrainView *terrain){
    if(!readable(registry,0x70)||!readable(dispatcher,0x2c8+sizeof(uintptr_t)))return;
    static FPHIdentity identity;
    static int slots[5]={-1,-1,-1,-1,-1},outcomes[5];
    static unsigned direct_count,direct_span,direct_entry,direct_cells[2],mid_cell,reported_banks;
    static uintptr_t active_grid;
    static uint64_t active_ticket;
    static void *active_dispatcher;
    static DWORD deadline;
    static unsigned initialized,attempts,local_test;
    if(!initialized){fpg_init(&dino_reach_broker);initialized=1;}
    const unsigned world=atomic_load(&dino_route_stop_world);
    const FPSpanSnapshot *snapshot=cached_spans();
    uintptr_t service_list=read_pointer(registry,0x68);
    /* Dispatcher registry slot read by the stock caller before site 110. */
    unsigned index=read_u32((void *)guest_context_base,wb_refs[394]);
    uintptr_t owner=0;
    if(service_list&&index<read_pointer(registry,0x60)&&
       index<=(UINTPTR_MAX-service_list)/sizeof(uintptr_t))
        owner=read_pointer((void *)service_list,(size_t)index*sizeof(uintptr_t));
    uintptr_t grid=0;
    if(owner==(uintptr_t)dispatcher&&readable((void *)owner,0x2c8+sizeof(uintptr_t)))
        grid=read_pointer((void *)owner,0x2c8);
    if(active_dispatcher){
        if(active_dispatcher!=dispatcher)return;
        grid=read_pointer(dispatcher,0x2c8);
    }
    int live=grid&&readable((void *)grid,0x838);
    unsigned revision=live?read_u32((void *)grid,0x824):0;
    if(active_grid){
        int same_world=identity.world==world&&live&&active_grid==grid;
        int current=same_world&&identity.surface==snapshot->generation&&identity.revision==revision;
        for(unsigned leg=0;leg<5;leg++){
            if(slots[leg]<0)continue;
            FPHGround proof;
            int taken=current?fpg_take(&dino_reach_broker,slots[leg],identity,revision,&proof):0;
            if(taken){outcomes[leg]=taken>0?(int)proof.state:-1;slots[leg]=-1;}
            else if(!current||(LONG)(GetTickCount()-deadline)>=0){
                if(same_world)fpg_cancel(&dino_reach_broker,slots[leg]);
                else atomic_store(&dino_reach_broker.slot[slots[leg]].state,FPG_CANCELLED);
                slots[leg]=-1;
                outcomes[leg]=-1;
            }
        }
        if(slots[0]<0&&slots[1]<0&&!reported_banks){
            reported_banks=1;
            char line[172];
            snprintf(line,sizeof(line),"DINOSAUR BANK PROOF actor=%llx profile=%llu approach=%d onward=%d local=%u movementGrid=%u\r\n",
                     (unsigned long long)identity.uid,(unsigned long long)identity.profile,outcomes[0],outcomes[1],local_test,(unsigned)(active_dispatcher!=NULL));
            startup_log_line(line);
            if(active_ticket){
                AcquireSRWLockExclusive(&dino_reach_offer_lock);
                FPDinoReachWait *wait=&dino_reach_waits[(identity.uid^(identity.uid>>32))&255];
                if(wait->actor==identity.uid&&wait->ticket==active_ticket)
                    wait->verdict=current&&outcomes[0]==FPH_APPROVED&&outcomes[1]==FPH_APPROVED?1:2;
                ReleaseSRWLockExclusive(&dino_reach_offer_lock);
            }
        }
        if(reported_banks&&slots[2]<0&&slots[3]<0&&slots[4]<0){
            if(outcomes[2]!=-2){
#ifdef FP_DINO_REGION_DECK
                if(current)dino_live_region_counts((void*)active_grid,snapshot,revision,(unsigned)identity.profile);
#endif
                char result[300];
                snprintf(result,sizeof(result),"DINOSAUR DIRECT BANK ROUTE span=%u from=%c profile=%llu cells=%x,%x verdict=%d gridRevision=%u current=%d grid=%llx generation=%u\r\n",
                         direct_span,direct_entry?'B':'A',(unsigned long long)identity.profile,
                         direct_cells[0],direct_cells[1],outcomes[2],revision,current,(unsigned long long)active_grid,(unsigned)identity.surface);
                startup_log_line(result);
                if(outcomes[3]!=-2){
                    snprintf(result,sizeof(result),"DINOSAUR ROAMING MIDSPAN span=%u from=%c profile=%llu cells=%x,%x "
                             "toDeck=%d returnToBank=%d gridRevision=%u current=%d grid=%llx generation=%u\r\n",direct_span,direct_entry?'B':'A',
                             (unsigned long long)identity.profile,direct_cells[0],mid_cell,outcomes[3],outcomes[4],revision,current,(unsigned long long)active_grid,(unsigned)identity.surface);
                    startup_log_line(result);
                }
            }
            active_grid=0;
            active_dispatcher=NULL;
        }
        return;
    }
    AcquireSRWLockExclusive(&dino_reach_offer_lock);
    FPDinoReachBankOffer offer=dino_reach_offer;
    if(!offer.request.actor||(offer.movement_dispatcher&&offer.movement_dispatcher!=dispatcher)){
        ReleaseSRWLockExclusive(&dino_reach_offer_lock);
        return;
    }
    if(offer.request.world!=world||offer.generation!=snapshot->generation||
       offer.span>=snapshot->count||(offer.local_test&&attempts>=8)){
        dino_reach_offer=(FPDinoReachBankOffer){0};
        ReleaseSRWLockExclusive(&dino_reach_offer_lock);
        return;
    }
    // The terrain service is for bank sampling. Submit route proofs only
    // on a live navigation grid that matches the original reach request.
    uintptr_t movement_grid=read_pointer(dispatcher,0x2c8);
    int use_movement_grid=movement_grid&&movement_grid==offer.request.grid;
    if(use_movement_grid)grid=movement_grid;
    if((offer.movement_dispatcher&&!use_movement_grid)||!grid||
       grid!=offer.request.grid||!readable((void *)grid,0x838)){
        // Keep a live ticket available for the dispatcher that owns its grid.
        FPDinoReachWait *wait=&dino_reach_waits[(offer.request.actor^(offer.request.actor>>32))&255];
        if(!offer.ticket||wait->ticket!=offer.ticket||(LONG)(GetTickCount()-wait->deadline)>=0)
            dino_reach_offer=(FPDinoReachBankOffer){0};
        ReleaseSRWLockExclusive(&dino_reach_offer_lock);
        return;
    }
    dino_reach_offer=(FPDinoReachBankOffer){0};
    ReleaseSRWLockExclusive(&dino_reach_offer_lock);
    revision=read_u32((void *)grid,0x824);
    FPSurveyGrid geometry;
    FPDinosaurBridgeCrossing crossing;
    FPDinosaurBankExit ends[2][2];
    const FPSpan *span=&snapshot->spans[offer.span];
    local_test=offer.local_test;
    if(local_test){
        FPDinosaurBankExit bank;
        if(dinosaur_bank_at_end(span,offer.entry^1,dinosaur_dry_bank_y,terrain,&bank)){
            float dx=span->bx-span->ax,dz=span->bz-span->az;
            float direction=(offer.entry?-3.f:3.f)/hypotf(dx,dz);
            offer.goal.x=bank.x+dx*direction;
            offer.goal.z=bank.z+dz*direction;
            offer.goal.y=dinosaur_dry_bank_y(terrain,offer.goal.x,offer.goal.z);
        }else offer.goal.y=NAN;
    }
    if(!survey_grid((void *)grid,&geometry)||
       !dinosaur_crossing_ground_legs(span,offer.entry,offer.origin,offer.goal,
                                     dinosaur_dry_bank_y,terrain,&crossing,ends)){
        FPDinosaurBankExit bank;
        const int entry_ok=dinosaur_crossing_bank(span,offer.entry,dinosaur_dry_bank_y,terrain,&bank);
        const int exit_ok=dinosaur_crossing_bank(span,offer.entry^1,dinosaur_dry_bank_y,terrain,&bank);
        const float origin_ground=dinosaur_stock_ground_y(terrain,offer.origin.x,offer.origin.z);
        _Alignas(16) const float origin_xz[4]={offer.origin.x,offer.origin.z,0,0};
        float water_y=NAN;
        const int water=terrain->methods->water(origin_xz,terrain->grid,&water_y);
        const char *origin_status=!isfinite(origin_ground)?"missing terrain":
            (water&&(!isfinite(water_y)||water_y>origin_ground+.02f))?"wet":"height mismatch";
        char line[224];
        snprintf(line,sizeof(line),
            "DINOSAUR BANK PROOF rejected actor=%llx span=%u grid=%d entry=%d exit=%d originY=%.2f groundY=%.2f waterY=%.2f origin=%s\r\n",
            (unsigned long long)offer.request.actor,offer.span,survey_grid((void *)grid,&geometry),
            entry_ok,exit_ok,offer.origin.y,origin_ground,water?water_y:NAN,origin_status);
        startup_log_line(line);
        ++attempts;
        return;
    }
    FPDinosaurBankExit deck_points[FP_DINO_BRIDGE_CROSSING_POINTS];
    if(!dinosaur_crossing_points(crossing,0.f,.5f,deck_points))return;
    uint32_t cells[2][2];
    for(unsigned leg=0;leg<2;leg++)for(unsigned side=0;side<2;side++)
        if(!fpg_cell(ends[leg][side].x,ends[leg][side].z,geometry.ox,geometry.oz,
                     geometry.step,geometry.nx,geometry.nz,&cells[leg][side]))return;
    if(offer.ticket){
        AcquireSRWLockExclusive(&dino_reach_offer_lock);
        FPDinoReachWait *wait=&dino_reach_waits[(offer.request.actor^(offer.request.actor>>32))&255];
        if(wait->ticket==offer.ticket&&wait->actor==offer.request.actor)wait->bank=crossing.bank[0];
        ReleaseSRWLockExclusive(&dino_reach_offer_lock);
    }
    identity=(FPHIdentity){.world=world,.revision=revision,.surface=offer.generation,
                          .intent=++attempts,.profile=offer.request.profile,.uid=offer.request.actor};
    FPGAPI api=dino_reach_ground_api();
    for(unsigned leg=0;leg<2;leg++){
        outcomes[leg]=-1;
        double length=hypot(ends[leg][0].x-ends[leg][1].x,ends[leg][0].z-ends[leg][1].z);
        slots[leg]=fpg_submit(&dino_reach_broker,api,(void *)grid,identity,revision,
                             cells[leg][0],cells[leg][1],leg*2+1,leg*2+2,fmax(length,.1),FPH_STOCK_GROUND);
    }
    reported_banks=0;
    for(unsigned leg=2;leg<5;leg++){
        slots[leg]=-1;
        outcomes[leg]=-2;
    }
    if(!offer.local_test&&direct_count<16){
        direct_span=offer.span;
        direct_entry=offer.entry;
        direct_cells[0]=cells[0][1];
        direct_cells[1]=cells[1][0];
        double length=hypot(ends[0][1].x-ends[1][0].x,ends[0][1].z-ends[1][0].z);
        slots[2]=fpg_submit(&dino_reach_broker,api,(void *)grid,identity,revision,
                            direct_cells[0],direct_cells[1],2,3,fmax(length,.1),FPH_STOCK_GROUND);
        outcomes[2]=-1;
        float mid_x=(span->ax+span->bx)*.5f,mid_z=(span->az+span->bz)*.5f;
        if(fpg_cell(mid_x,mid_z,geometry.ox,geometry.oz,geometry.step,geometry.nx,geometry.nz,&mid_cell)){
            double mid_length=fmax(hypot(ends[0][1].x-mid_x,ends[0][1].z-mid_z),.1);
            slots[3]=fpg_submit(&dino_reach_broker,api,(void *)grid,identity,revision,
                                direct_cells[0],mid_cell,2,5,mid_length,FPH_STOCK_GROUND);
            slots[4]=fpg_submit(&dino_reach_broker,api,(void *)grid,identity,revision,
                                mid_cell,direct_cells[0],5,2,mid_length,FPH_STOCK_GROUND);
            outcomes[3]=outcomes[4]=-1;
        }
        direct_count++;
    }
    active_grid=grid;
    active_ticket=offer.ticket;
    active_dispatcher=use_movement_grid?dispatcher:NULL;
    deadline=GetTickCount()+2000;
}

static void dino_poll_reach_banks(void *dispatcher,const void *registry,FPDinosaurTerrainView *terrain){
    if(!TryAcquireSRWLockExclusive(&dino_reach_broker_lock))return;
    dino_poll_reach_banks_locked(dispatcher,registry,terrain);
    ReleaseSRWLockExclusive(&dino_reach_broker_lock);
}
static unsigned char dino_observe_reach_tick(void *node,const void *frame,const void *context){
    static atomic_uint entered,samples,opposite_samples;
    int defer=0;
    uint64_t previous_actor=dino_reach_actor;
    dino_reach_actor=readable(context,0x48)?read_pointer(context,0x40):0;
    int waiting=dino_reach_wait_result(dino_reach_actor,node,read_pointer(frame,0));
    if(waiting>=0){
        dino_reach_actor=previous_actor;
        return (unsigned char)waiting;
    }
    unsigned char result=stock_dino_reach_tick(node,frame,context);
    dino_reach_actor=previous_actor;
    if(!atomic_load(&water_world_active))return result;
    if(!atomic_exchange(&entered,1))startup_log_line("DINOSAUR CAN-GET-TO entered\r\n");
    if(!result||!readable(node,0x34)||
       !readable(frame,8)||!readable(context,0x48))return result;
    uintptr_t transform=read_pointer(node,0x18);
    if(read_pointer(node,0x28))transform=read_pointer(frame,0)+read_u32(node,0x30);
    if(!readable((const void *)transform,0x20))return result;
    FPDinosaurBankExit goal;
    memcpy(&goal,(const char *)transform+0x10,sizeof(goal));
    if(!isfinite(goal.x)||!isfinite(goal.z))return result;
    /* Stock returns 1 for success. With status clear, it returns 2 for
       a nonpositive path cost or for excessive relative path length. */
    float path_cost=NAN;
    unsigned native_status=0;
    uintptr_t frame_data=read_pointer(frame,0);
    unsigned state_offset=read_u32(node,0x10);
    if(frame_data&&state_offset<=UINTPTR_MAX-frame_data){
        const void *state=(const void *)(frame_data+state_offset);
        if(readable(state,0xb2)){
            path_cost=read_float(state,0xa8);
            native_status=((const unsigned char *)state)[0xb1];
        }
    }
    const uint64_t actor=read_pointer(context,0x40);
    FPDinosaurBankExit origin={NAN,NAN,NAN};
    AcquireSRWLockShared(&dino_recent_pose_lock);
    FPDinoRecentPose recent=dino_recent_poses[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dino_recent_pose_lock);
    if(actor&&recent.actor==actor&&recent.world==atomic_load(&dino_route_stop_world)&&
       GetTickCount()-recent.tick<=400)
        origin=recent.position;
    const FPSpanSnapshot *snapshot=cached_spans();
    int nearby_logged=0;
    for(unsigned i=0;i<snapshot->count;i++){
        const FPSpan *span=&snapshot->spans[i];
        float da=hypotf(goal.x-span->ax,goal.z-span->az),db=hypotf(goal.x-span->bx,goal.z-span->bz);
        unsigned entry;
        if(dinosaur_crossing_direction(span,origin,goal,&entry)&&
           hypotf(origin.x-(entry?span->bx:span->ax),origin.z-(entry?span->bz:span->az))<=dino_bridge_bank_approach&&
           (entry?da:db)<=45.f){
            AcquireSRWLockShared(&dino_reach_profile_lock);
            FPDinoReachProfile profile=dino_reach_profiles[(actor^(actor>>32))&255];
            ReleaseSRWLockShared(&dino_reach_profile_lock);
            if(profile.actor!=actor||profile.world!=atomic_load(&dino_route_stop_world))
                profile=(FPDinoReachProfile){.profile=UINT_MAX};
            if(result==2&&path_cost==0.f&&!native_status&&profile.queued&&
               profile.mode==0&&profile.option==0&&profile.grid&&
               profile.profile>0&&profile.profile<=255&&TryAcquireSRWLockExclusive(&dino_reach_offer_lock)){
                FPDinoReachWait *wait=&dino_reach_waits[(actor^(actor>>32))&255];
                if(frame_data&&(!dino_reach_offer.request.actor||dino_reach_offer.local_test)&&
                   (!wait->ticket||wait->world!=profile.world||(LONG)(GetTickCount()-wait->deadline)>=0)){
                    uint64_t ticket=++dino_reach_ticket;
                    *wait=(FPDinoReachWait){actor,ticket,node,frame_data,profile.world,snapshot->generation,
                                            0,i,entry,GetTickCount()+2400,goal};
                    dino_reach_offer=(FPDinoReachBankOffer){profile,origin,goal,snapshot->generation,i,entry,0,ticket};
                    defer=1;
                }
                ReleaseSRWLockExclusive(&dino_reach_offer_lock);
            }
            uintptr_t scheduler_grid=atomic_load(&dino_scheduler_grid);
            char line[340];
            snprintf(line,sizeof(line),"DINOSAUR OPPOSITE BANK actor=%llx span=%u from=%c "
                     "recent_pose=%.2f,%.2f,%.2f goal=%.2f,%.2f,%.2f result=%u cost=%.3g status=%u profile=%u gridsReady=%u sameGrid=%u queue=%u mode=%u option=%u\r\n",
                     (unsigned long long)actor,i,entry?'B':'A',origin.x,origin.y,origin.z,
                     goal.x,goal.y,goal.z,(unsigned)result,path_cost,native_status,profile.profile,
                     (unsigned)(profile.grid&&scheduler_grid),
                     (unsigned)(profile.grid&&profile.grid==scheduler_grid),profile.queued,profile.mode,profile.option);
            if(atomic_fetch_add(&opposite_samples,1)<24)startup_log_line(line);
            if(defer)return 0;
        }
        if(fminf(da,db)>45.f)continue;
        if(result==1&&actor){
            AcquireSRWLockExclusive(&dino_accepted_goal_lock);
            dino_accepted_goals[(actor^(actor>>32))&255]=(FPDinoAcceptedGoal){
                actor,atomic_load(&dino_route_stop_world),snapshot->generation,GetTickCount(),goal};
            ReleaseSRWLockExclusive(&dino_accepted_goal_lock);
        }
        if(!nearby_logged&&atomic_fetch_add(&samples,1)<24){
            nearby_logged=1;
            char line[210];
            snprintf(line,sizeof(line),"DINOSAUR CAN-GET-TO actor=%llx span=%u goal_end=%c "
                     "goal=%.2f,%.2f,%.2f recent_pose=%.2f,%.2f,%.2f result=%u\r\n",
                     (unsigned long long)actor,i,da<=db?'A':'B',
                     goal.x,goal.y,goal.z,origin.x,origin.y,origin.z,(unsigned)result);
            startup_log_line(line);
        }

    }
    return result;
}
