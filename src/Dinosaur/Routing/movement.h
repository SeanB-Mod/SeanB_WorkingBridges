/* Capture command values before native storage expires. Track stops against the same move. */
/* Capture by value while the original command and its option vectors are
   alive. Any later bank command must preserve this task's original target. */
static void dino_consume_move(void *dispatcher,uint64_t actor,const float *target,float scalar,
                              unsigned char mode,unsigned char flags,const void *from,
                              const void *goal,unsigned char options){
    uint64_t recorded=0;
    int bridge_move=0;
    if(actor&&dispatcher&&atomic_load(&water_world_active)&&target&&from&&goal&&
       isfinite(target[4])&&isfinite(target[5])&&isfinite(target[6])&&isfinite(target[7])){
        const unsigned i=(actor^(actor>>32))&255;
        const FPDinosaurBankExit destination={target[4],target[5],target[6]};
        dino_observe_approved_movement(actor,destination,FP_DINO_APPROVAL_CONSUMED);
        AcquireSRWLockShared(&dino_accepted_goal_lock);
        FPDinoAcceptedGoal approved=dino_bridge_approved_goals[i];
        ReleaseSRWLockShared(&dino_accepted_goal_lock);
        bridge_move=approved.actor==actor&&approved.world==atomic_load(&dino_route_stop_world)&&
            approved.generation==atomic_load(&span_generation)&&GetTickCount()-approved.tick<=15000&&
            dinosaur_same_position(destination,approved.goal,.5f);
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        const FPDinoRouteStop *route=&dino_route_stops[i];
        int detour_move=route->actor==actor&&route->dispatcher==dispatcher&&
            ((route->bank_response_pending&&route->detour.phase==FP_DINO_DETOUR_TO_BANK&&
              dinosaur_same_position(destination,route->detour.bank,.25f))||
             (route->has_original_target&&route->detour.phase==FP_DINO_DETOUR_TO_WATER&&
              dinosaur_same_position(destination,route->detour.water,.25f)));
        if(!detour_move){
            FPDinoRouteStop *previous=&dino_route_stops[i];
            if(previous->actor==actor&&previous->dispatcher==dispatcher){
                if(previous->ready_to_dispatch)atomic_fetch_sub(&dino_route_dispatch_ready,1);
                *previous=(FPDinoRouteStop){0};
            }
            FPDinoMoveContext *move=&dino_moves[i];
            FPDinoNativeExit *leg=&dino_native_exits[i];
            dino_native_consume(leg,move,dispatcher,actor,destination,
                atomic_load(&dino_route_stop_world),atomic_load(&span_generation),GetTickCount());
            *move=(FPDinoMoveContext){.dispatcher=dispatcher,.actor=actor,
                .command=atomic_fetch_add(&dino_command_serial,1)+1,.route=UINT64_MAX,
                .world=atomic_load(&dino_route_stop_world),.revision=atomic_load(&span_generation),
                .settings={.scalar=scalar,.position_w=target[7],.mode=mode,.flags=flags,
                           .options=options,.valid=1}};
            memcpy(move->target,target,sizeof(move->target));
            memcpy(move->settings.origin_override,from,sizeof(move->settings.origin_override));
            memcpy(move->settings.goal_settings,goal,sizeof(move->settings.goal_settings));
            recorded=move->command;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
    }
    if(recorded)dino_visit_goal(actor,target[4],target[6]);
    unsigned previous_gate=dino_dispatch_gate_result;
    dino_dispatch_gate_result=0;
    stock_dino_consume_move(dispatcher,actor,target,scalar,mode,flags,from,goal,options);
    unsigned dispatch_gate=dino_dispatch_gate_result;
    dino_dispatch_gate_result=previous_gate;
    if(recorded&&stock_dino_actor_row&&readable(dispatcher,0x440)){
        uint64_t route=dino_current_route(dispatcher,actor);
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        FPDinoMoveContext *move=&dino_moves[(actor^(actor>>32))&255];
        unsigned query_captured=0;
        if(move->command==recorded){
            move->route=route;
            query_captured=move->grid!=NULL;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
        dino_visit_stage(actor,DINO_VISIT_DISPATCH,query_captured,route!=UINT64_MAX);
        if(bridge_move){
            unsigned row=UINT32_MAX;
            stock_dino_actor_row((unsigned char *)dispatcher+0x2f0,&row,actor);
            uintptr_t statuses=read_pointer(dispatcher,0x430);
            unsigned status=UINT_MAX;
            if(statuses&&row!=UINT32_MAX&&row<=(UINTPTR_MAX-statuses)/sizeof(unsigned)&&
               readable((const void *)(statuses+(size_t)row*sizeof(unsigned)),sizeof(unsigned)))
                status=read_u32((const void *)statuses,(size_t)row*sizeof(unsigned));
            char line[195];
            snprintf(line,sizeof(line),"DINOSAUR BRIDGE DISPATCH actor=%llx status=%u gate=%u route=%llx fullQuery=%u\r\n",
                     (unsigned long long)actor,status,dispatch_gate,(unsigned long long)route,query_captured);
            startup_log_line(line);
            if(query_captured&&route!=UINT64_MAX)dino_prepare_dispatched_crossing(dispatcher,actor,recorded);
        }
    }
}

/* Use a native path to the verified entrance as the first leg of the
   original movement. Keep the task's destination and callback unchanged. */
static int dino_bridge_entrance_request(void *grid,const FPGNativeRequest *request,
                                        FPDinoMoveContext move,FPGNativeRequest *leg,uint32_t *cell){
    if(!move.command||!move.actor||!readable(request,sizeof(*request))||
       request->source.count!=1||request->destination.count!=1||
       !readable(request->destination.data,sizeof(uint32_t)))return 0;
    unsigned slot=(move.actor^(move.actor>>32))&255;
    AcquireSRWLockShared(&dino_accepted_goal_lock);
    FPDinoAcceptedGoal approved=dino_bridge_approved_goals[slot];
    ReleaseSRWLockShared(&dino_accepted_goal_lock);
    FPDinosaurBankExit goal={move.target[4],move.target[5],move.target[6]};
    if(approved.actor!=move.actor||approved.world!=move.world||approved.generation!=move.revision||
       GetTickCount()-approved.tick>2500||!dinosaur_same_position(goal,approved.goal,.25f)||
       !readable(move.dispatcher,0x2d8)||read_pointer(move.dispatcher,0x2c8)!=(uintptr_t)grid)return 0;
    uintptr_t publisher=read_pointer(move.dispatcher,0x2d0);
    if(!publisher||request->callback!=(void *)(publisher+0x2b8)||
       read_pointer((void *)publisher,0x2c0)!=(uintptr_t)grid)return 0;
    FPSurveyGrid map;
    uint32_t original;
    if(!survey_grid(grid,&map)||
       !fpg_cell(goal.x,goal.z,map.ox,map.oz,map.step,map.nx,map.nz,&original)||
       original!=read_u32(request->destination.data,0)||
       !fpg_cell(approved.bank.x,approved.bank.z,map.ox,map.oz,map.step,map.nx,map.nz,cell)||
       original==*cell)return 0;
    *leg=*request;
    leg->destination=(FPGVector){1,cell,1};
    return 1;
}

static uint64_t *dino_capture_full_query(void *grid,uint64_t *handle,
                                         const FPGNativeRequest *request,uint64_t actor){
    uint64_t command=0;
    FPDinoMoveContext captured={0};
    if(grid&&request&&actor&&request->mode==FP_DINO_FULL_ROUTE_MODE&&
       atomic_load(&water_world_active)){
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        FPDinoMoveContext *move=&dino_moves[(actor^(actor>>32))&255];
        if(move->actor==actor&&move->world==atomic_load(&dino_route_stop_world)){
            if(request->profile<14){
                atomic_store(&dino_strip_query_grids[request->profile],(uintptr_t)grid);
                atomic_fetch_or(&dino_strip_profiles,1u<<request->profile);
            }
            move->grid=grid;
            command=move->command;
            move->proof_template=(FPGNativeRequest){
                .profile=request->profile,.limit=request->limit,.callback=request->callback,
                .mode=request->mode,.option=request->option,.cookie=request->cookie};
            captured=*move;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
    }
    FPGNativeRequest entrance;
    uint32_t bank_cell;
    const unsigned bridge_entrance=dino_bridge_entrance_request(grid,request,captured,&entrance,&bank_cell);
    if(bridge_entrance){
        char line[160];
        snprintf(line,sizeof(line),"DINOSAUR BRIDGE ENTRANCE actor=%llx command=%llx cell=%x\r\n",
                 (unsigned long long)actor,(unsigned long long)command,bank_cell);
        startup_log_line(line);
        request=&entrance;
    }
    uint64_t *result=stock_dino_full_query(grid,handle,request);
    if(command&&result==handle&&readable(handle,sizeof(*handle))){
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        FPDinoMoveContext *move=&dino_moves[(actor^(actor>>32))&255];
        if(move->actor==actor&&move->command==command){
            move->query_handle=*handle;
            move->bridge_entrance=bridge_entrance;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
    }
    return result;
}

/* Use only the command-1 dispatch call site, after its stock cleanup. The
   native route key also prevents another stop for this actor releasing a
   detour whose original route was already superseded. */

static void dino_trace_stop_grid(uint64_t actor,const char *stage);
static void dino_observe_stop_request(void *dispatcher,uint64_t actor,unsigned char mode){
    unsigned slot=(actor^(actor>>32))&255;
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    if(dino_moves[slot].actor==actor&&dino_moves[slot].dispatcher==dispatcher){
        if(dino_native_exits[slot].active||dino_native_exits[slot].queued)dino_bank_stats.stopped++;
        dino_watch_bank(slot,0);
        dino_native_exits[slot]=(FPDinoNativeExit){.stopped=1};
    }
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
    dino_visit_stage(actor,DINO_VISIT_STOP,0,0);
    if(actor&&actor==atomic_load(&dino_crossing_actor)){
        const uintptr_t caller=(uintptr_t)__builtin_return_address(0);
        char line[155];
        snprintf(line,sizeof(line),"DINOSAUR BRIDGE STOP SOURCE actor=%llx caller=%llx mode=%u\r\n",
                 (unsigned long long)actor,(unsigned long long)(caller-guest_context_base),(unsigned)mode);
        startup_log_line(line);
        dino_trace_stop_grid(actor,"queued");
        if(caller==guest_context_base+wb_refs[95]){
            void *frames[12];
            const USHORT count=CaptureStackBackTrace(0,12,frames,NULL);
            char stack[280];
            size_t used=(size_t)snprintf(stack,sizeof(stack),"DINOSAUR BRIDGE STOP STACK actor=%llx",
                                         (unsigned long long)actor);
            for(USHORT n=0;n<count&&used+24<sizeof(stack);n++){
                uintptr_t address=(uintptr_t)frames[n];
                if(address>=guest_context_base&&address-guest_context_base<FP_EXPECTED_IMAGE_SIZE)
                    used+=(size_t)snprintf(stack+used,sizeof(stack)-used," %llx",
                                           (unsigned long long)(address-guest_context_base));
            }
            memcpy(stack+used,"\r\n",3);
            startup_log_line(stack);
        }
    }
    stock_dino_stop_command(dispatcher,actor,mode);
}

static void dino_route_stopped(void *movement,uint64_t actor,uint64_t route){
    unsigned world=atomic_load(&dino_route_stop_world);
    FPDinoRouteStop *pending=&dino_route_stops[(actor^(actor>>32))&255];
    uint64_t request=0,claim=0;
    if(actor&&route!=UINT64_MAX&&atomic_load(&water_world_active)){
        AcquireSRWLockShared(&dino_route_stop_lock);
        if(pending->actor==actor&&pending->movement==movement&&pending->route==route){
            request=pending->detour.stop_request;
            claim=pending->detour.claim;
        }
        ReleaseSRWLockShared(&dino_route_stop_lock);
    }
    if(actor&&actor==atomic_load(&dino_crossing_actor)){
        char line[132];
        snprintf(line,sizeof(line),"DINOSAUR BRIDGE STOP actor=%llx route=%llx\r\n",
                 (unsigned long long)actor,(unsigned long long)route);
        startup_log_line(line);
        dino_trace_stop_grid(actor,"consumed");
    }
    stock_dino_clear_movement(movement,actor,route);
    if(!request||!atomic_load(&water_world_active))return;
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    if(world==atomic_load(&dino_route_stop_world)&&pending->actor==actor&&
       pending->movement==movement&&pending->route==route){
        if(dinosaur_detour_stop_consumed(&pending->detour,claim,world,
                                       atomic_load(&span_generation),request)&&
           pending->dispatcher&&pending->settings.valid){
            pending->ready_to_dispatch=1;
            atomic_fetch_add(&dino_route_dispatch_ready,1);
            if(pending->has_original_target)atomic_store(&dino_observe_detour_pose,1);
        }
    }
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
}
