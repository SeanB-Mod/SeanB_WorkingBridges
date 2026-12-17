/* Check worker identity before staging a prepared crossing for the dispatcher. */
static int dino_crossing_owner_matches(FPDinoMoveContext move,const void *publisher){
    if(!readable(move.dispatcher,0x2d8))return 0;
    if(read_pointer(move.dispatcher,0x2d0)==(uintptr_t)publisher)return 1;
    if(read_pointer(publisher,0x2c0)!=(uintptr_t)move.grid)return 0;
    const unsigned slot=(move.actor^(move.actor>>32))&255;
    AcquireSRWLockShared(&dino_route_stop_lock);
    FPDinoResultSeen seen=dino_result_seen[slot];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    return (seen.source==2||(move.bridge_entrance&&seen.source!=0))&&
           seen.actor==move.actor&&seen.command==move.command&&
           seen.controller==publisher;
}

/* These records have different layouts. Look for evidence of a shared
   handle without assigning a meaning to any matching worker field. */
static void dino_observe_worker_handoff(FPDinoMoveContext move,const void *publisher,
                                        const void *stream,FPDinosaurBankExit goal){
    static atomic_uint samples;
    if(!move.route||atomic_load(&samples)>=6)return;
    const FPDinosaurBankExit target={move.target[4],move.target[5],move.target[6]};
    if(atomic_fetch_add(&samples,1)>=6)return;
    uint64_t matches=0;
    for(unsigned i=0;i<0x148/8;i++)
        if(read_pointer(stream,i*8)==move.route)matches|=UINT64_C(1)<<i;
    void *expected=(void *)read_pointer(move.dispatcher,0x2d0);
    const int service=dino_route_navigation(expected)==dino_route_navigation(publisher);
    const int receiver=readable(expected,0x2d0)&&
        read_pointer(expected,0x2c8)==read_pointer(publisher,0x2c8);
    const unsigned slot=(move.actor^(move.actor>>32))&255;
    AcquireSRWLockShared(&dino_route_stop_lock);
    FPDinoResultSeen seen=dino_result_seen[slot];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    const int same_command=seen.actor==move.actor&&seen.command==move.command;
    char line[300];
    snprintf(line,sizeof(line),"DINOSAUR CROSSING HANDOFF actor=%llx match_slots=%llx "
             "same_navigation=%d same_receiver=%d same_destination=%d result_seen=%d result_controller=%d result_source=%u\r\n",
             (unsigned long long)move.actor,(unsigned long long)matches,service,receiver,
             dinosaur_same_position(target,goal,.5f),same_command,
             same_command&&seen.controller==publisher,same_command?seen.source:0);
    startup_log_line(line);
}

static int dino_stage_crossing(FPDinoMoveContext move,void *publisher,void *navigation,
                               FPDinosaurBankExit origin,FPDinosaurBankExit destination,
                               unsigned span,unsigned entry,unsigned proof_nodes_only){
    if(!TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return 0;
    int offered=!dino_crossing_candidate.state&&dino_crossing_last_task!=move.command;
    if(offered){
        dino_crossing_candidate.offer=(FPDinoCrossingOffer){
            .owner={move.actor,move.command,move.world,move.revision,read_u32(move.grid,0x824)},
            .move=move,.origin=origin,.destination=destination,.publisher=publisher,
            .navigation=navigation,.span=span,.entry=entry
        };
        dino_crossing_candidate.state=FP_DINO_CROSSING_OFFERED;
        dino_crossing_candidate.proof_nodes_only=proof_nodes_only;
        dino_crossing_candidate.worker_leg_status=FP_DINO_LEG_WAITING;
        dino_crossing_candidate.worker_wait_logged=0;
        dino_crossing_candidate.reported_cursor=dino_crossing_candidate.reported_flags=UINT_MAX;
        dino_crossing_candidate.deadline=GetTickCount()+3000;
        if(!proof_nodes_only&&move.bridge_entrance)atomic_store(&dino_preparing_crossing_actor,move.actor);
        dino_crossing_last_task=move.command;
    }
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
    if(offered)dino_trace_stage(1024,"crossing-offered",move.actor,span);
    return offered;
}

static void dino_prepare_dispatched_crossing(void *dispatcher,uint64_t actor,uint64_t command){
    FPDinoMoveContext move;
    if(!dino_same_move(&move,actor,dispatcher)||move.command!=command||
       move.route==UINT64_MAX||!readable(move.grid,0x828)){
        startup_log_line("DINOSAUR BRIDGE DISPATCH preparation skipped: movement ownership\r\n");
        return;
    }
    void *publisher=(void *)read_pointer(dispatcher,0x2d0);
    void *navigation=dino_route_navigation(publisher);
    if(!navigation||read_pointer(dispatcher,0x2c8)!=(uintptr_t)move.grid){
        startup_log_line("DINOSAUR BRIDGE DISPATCH preparation skipped: navigation or query grid\r\n");
        return;
    }

    const unsigned slot=(actor^(actor>>32))&255;
    AcquireSRWLockShared(&dino_accepted_goal_lock);
    FPDinoAcceptedGoal approved=dino_bridge_approved_goals[slot];
    ReleaseSRWLockShared(&dino_accepted_goal_lock);
    AcquireSRWLockShared(&dino_recent_pose_lock);
    FPDinoRecentPose pose=dino_recent_poses[slot];
    ReleaseSRWLockShared(&dino_recent_pose_lock);
    FPDinosaurBankExit goal={move.target[4],move.target[5],move.target[6]};
    const FPSpanSnapshot *snapshot=cached_spans();
    if(approved.actor!=actor||approved.world!=move.world||approved.generation!=snapshot->generation||
       snapshot->generation!=move.revision||approved.span>=snapshot->count||
       pose.actor!=actor||pose.world!=move.world||GetTickCount()-pose.tick>400||
       !dinosaur_same_position(goal,approved.goal,.5f)){
        startup_log_line("DINOSAUR BRIDGE DISPATCH preparation skipped: stale proof or pose\r\n");
        return;
    }
    const FPSpan *span=&snapshot->spans[approved.span];
    unsigned entry;
    if(!dinosaur_crossing_direction(span,pose.position,goal,&entry)||entry!=approved.entry){
        startup_log_line("DINOSAUR BRIDGE DISPATCH preparation skipped: bank changed\r\n");
        return;
    }
    if(dino_stage_crossing(move,publisher,navigation,pose.position,goal,approved.span,entry,
                           !move.bridge_entrance))
        startup_log_line("DINOSAUR BRIDGE DISPATCH staged crossing preparation\r\n");
    else startup_log_line("DINOSAUR BRIDGE DISPATCH preparation skipped: candidate busy\r\n");
}

static void dino_offer_crossing(uint64_t actor,void *publisher,const void *route){
    if(!actor||!publisher||!stock_dino_motion_pose||!readable(route,0x14c))return;
    FPDinosaurBankExit route_origin,goal;
    memcpy(&route_origin,(const char *)route+0x130,sizeof(route_origin));
    memcpy(&goal,(const char *)route+0xa0,sizeof(goal));
    if(atomic_load(&water_world_active))dino_match_accepted_goal(actor,goal,"worker");
    dino_observe_approved_movement(actor,goal,FP_DINO_APPROVAL_WORKER);
    size_t waypoints=read_pointer(route,0);
    if(!atomic_load(&water_world_active)){
        dino_crossing_observe(1,actor,route_origin,goal,0,waypoints);
        return;
    }
    FPDinoMoveContext move;
    AcquireSRWLockShared(&dino_route_stop_lock);
    move=dino_moves[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    dino_crossing_observe(0,actor,route_origin,goal,move.revision,waypoints);
    if(move.actor==actor&&move.bridge_entrance&&
       TryAcquireSRWLockShared(&dino_crossing_candidate_lock)){
        static atomic_uint bridge_worker_samples;
        const FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
        const FPDinoCrossingOffer *offer=&candidate->offer;
        if(offer->owner.actor==actor&&offer->owner.task==move.command&&
           atomic_fetch_add(&bridge_worker_samples,1)<24){
            char line[220];
            snprintf(line,sizeof(line),
                "DINOSAUR BRIDGE JOB actor=%llx state=%u publisherMatch=%u navigationMatch=%u goalMatch=%u points=%zu\r\n",
                (unsigned long long)actor,(unsigned)candidate->state,
                (unsigned)(publisher==offer->publisher),
                (unsigned)(dino_route_navigation(publisher)==offer->navigation),
                (unsigned)dinosaur_same_position(goal,offer->destination,.25f),waypoints);
            startup_log_line(line);
        }
        ReleaseSRWLockShared(&dino_crossing_candidate_lock);
    }
    if(!dino_same_move(&move,actor,move.dispatcher)||move.route==UINT64_MAX||
       !readable(move.grid,0x828)){
        dino_crossing_observe(2,actor,route_origin,goal,move.revision,waypoints);
        return;
    }
    void *navigation=dino_route_navigation(publisher);
    if(!navigation){
        dino_crossing_observe(3,actor,route_origin,goal,move.revision,waypoints);
        return;
    }
    if(!dino_crossing_owner_matches(move,publisher)){
        int same_grid=read_pointer(publisher,0x2c0)==(uintptr_t)move.grid;
        if(same_grid)dino_observe_worker_handoff(move,publisher,route,goal);
        dino_crossing_observe(same_grid?8:9,actor,route_origin,goal,move.revision,waypoints);
        return;
    }
    void *motion=(void *)read_pointer(publisher,0x2c8);
    if(!motion)return;
    _Alignas(16) float local_pose[8];
    const float *pose=stock_dino_motion_pose(motion,local_pose,actor);
    if(!pose||!isfinite(pose[5])){
        dino_crossing_observe(4,actor,route_origin,goal,move.revision,waypoints);
        return;
    }
    FPDinosaurBankExit origin={pose[4],pose[5],pose[6]};
    const FPSpanSnapshot *snapshot=cached_spans();
    for(unsigned i=0;i<snapshot->count;i++){
        const FPSpan *span=&snapshot->spans[i];
        unsigned entry;
        if(!dinosaur_crossing_direction(span,origin,goal,&entry))continue;
        float x=entry?span->bx:span->ax,z=entry?span->bz:span->az,y=entry?span->by:span->ay;
        float approach_limit=move.bridge_entrance?dino_bridge_bank_approach:span->half_width+12.f;
        if(hypotf(origin.x-x,origin.z-z)>approach_limit||fabsf(origin.y-y)>1.f)continue;
        /* Keep the stock route when it already has movement to serve. */
        if(read_pointer(route,0)){
            dino_crossing_observe(7,actor,origin,goal,move.revision,waypoints);
            continue;
        }
        if(snapshot->generation!=move.revision)continue;
        const FPDinosaurBankExit task={move.target[4],move.target[5],move.target[6]};
        if(!dinosaur_same_position(goal,task,.5f)){
            dino_trace_stage(32768,"crossing-destination-mismatch",actor,i);
            continue;
        }
        if(!dino_stage_crossing(move,publisher,navigation,origin,task,i,entry,0))
            dino_crossing_observe(6,actor,origin,goal,move.revision,waypoints);
        return;
    }
    dino_crossing_observe(5,actor,origin,goal,move.revision,waypoints);
}
