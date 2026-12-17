/* Check replacements at the position queue before they displace a protected exit. */
/* The guard belongs to the native position queue. Apply only to the
   known mode-zero caller while this actor has a watched bank leg.
   The guard rechecks ownership and a measured drop under its own locks. */
static int dino_protect_bank(void *,uint64_t,FPDinosaurBankExit);
/* Only the watched bank request can reject this replacement. Run the guard
   independently of logging so quiet builds preserve exit protection. */
static int dino_hold_unsafe_position(void *dispatcher,uint64_t actor,const float *position,
                                    unsigned mode,uintptr_t caller){
    unsigned i=(actor^(actor>>32))&255;
    if(!actor||mode||caller!=guest_context_base+wb_refs[102]||
       !(atomic_load(&dino_bank_active[i>>5])&(1u<<(i&31)))||
       !readable(position,3*sizeof(float)))return 0;
    return dino_protect_bank(dispatcher,actor,(FPDinosaurBankExit){position[0],position[1],position[2]});
}

static void dino_trace_active_queue(const char *kind,uintptr_t caller,uint64_t actor,
                                    const float *position,unsigned mode){
    if(!actor||!atomic_load(&water_world_active)||!readable(position,3*sizeof(float)))return;
    if(actor!=atomic_load(&dino_crossing_actor)){
        if(!TryAcquireSRWLockShared(&dino_accepted_goal_lock))return;
        const FPDinoAcceptedGoal approved=dino_bridge_approved_goals[(actor^(actor>>32))&255];
        ReleaseSRWLockShared(&dino_accepted_goal_lock);
        if(approved.actor!=actor||approved.world!=atomic_load(&dino_route_stop_world)||
           approved.generation!=atomic_load(&span_generation)||GetTickCount()-approved.tick>15000)return;
    }
    char line[210];
    snprintf(line,sizeof(line),
             "DINOSAUR BRIDGE REQUEUE kind=%s caller=%llx actor=%llx goal=%.2f,%.2f,%.2f mode=%u\r\n",
             kind,(unsigned long long)(caller-guest_context_base),(unsigned long long)actor,
             position[0],position[1],position[2],mode);
    startup_log_line(line);
    if(caller==guest_context_base+wb_refs[101]&&readable(dino_transform_action,0x1bc)&&
       readable(dino_transform_frame,sizeof(uintptr_t))){
        const void *node=dino_transform_action;
        const uintptr_t table=read_pointer(node,0);
        if(table==guest_context_base+wb_refs[370]){
            const uint32_t offset=read_u32(node,0x198);
            const uintptr_t frame=read_pointer(dino_transform_frame,0);
            const int from_frame=read_pointer(node,0x190)!=0;
            const void *value=(const void *)(from_frame?frame+offset:read_pointer(node,0x180));
            snprintf(line,sizeof(line),
                "DINOSAUR REQUEUE INPUT actor=%llx table=324c6e8 provider=8a5f50 source=%s offset=%x match=%u\r\n",
                (unsigned long long)actor,from_frame?"frame":"node",offset,
                (unsigned)(readable(value,0x1c)&&(const float *)value+4==position));
            startup_log_line(line);
        }
    }
    if(caller==guest_context_base+wb_refs[101]||caller==guest_context_base+wb_refs[98]){
        static atomic_uint stack_samples;
        if(atomic_fetch_add(&stack_samples,1)<32){
            void *frames[12];
            USHORT count=CaptureStackBackTrace(0,12,frames,NULL);
            char path[288];
            int written=snprintf(path,sizeof(path),"DINOSAUR REQUEUE STACK actor=%llx caller=%llx",
                (unsigned long long)actor,(unsigned long long)(caller-guest_context_base));
            if(written>0&&(size_t)written<sizeof(path)){
                size_t used=(size_t)written;
                for(USHORT j=0;j<count&&used+24<sizeof(path);j++){
                    uintptr_t address=(uintptr_t)frames[j];
                    if(address<guest_context_base||address-guest_context_base>=FP_EXPECTED_IMAGE_SIZE)continue;
                    written=snprintf(path+used,sizeof(path)-used," %llx",
                                     (unsigned long long)(address-guest_context_base));
                    if(written<=0||(size_t)written>=sizeof(path)-used)break;
                    used+=(size_t)written;
                }
                memcpy(path+used,"\r\n",3);
                startup_log_line(path);
            }
        }
    }
}

static int dino_keep_verified_crossing(void *dispatcher,uint64_t actor,const float *position,int near_pose);
static void dino_observe_transform_source(void *dispatcher,uint64_t actor,const float *target,
                                          float scalar,unsigned char mode,const void *from,
                                          const void *goal,unsigned char flags,unsigned char options){
    if(readable(target,7*sizeof(float)))
        dino_trace_active_queue("transform",(uintptr_t)__builtin_return_address(0),actor,target+4,mode);
    if(mode==0&&(uintptr_t)__builtin_return_address(0)==guest_context_base+wb_refs[101]&&
       readable(target,7*sizeof(float))&&readable(dino_transform_action,0x19c)&&
       readable(dino_transform_frame,sizeof(uintptr_t))&&
       read_pointer(dino_transform_action,0)==guest_context_base+wb_refs[370]&&
       read_pointer(dino_transform_action,0x190)){
        const unsigned offset=read_u32(dino_transform_action,0x198);
        const uintptr_t frame=read_pointer(dino_transform_frame,0);
        if((offset==0xf0||offset==0x100)&&frame&&offset<=UINTPTR_MAX-frame&&
           (uintptr_t)target==frame+offset&&
           dino_keep_verified_crossing(dispatcher,actor,target+4,0))return;
    }
    if(mode==0&&(uintptr_t)__builtin_return_address(0)==guest_context_base+wb_refs[98]&&
       readable(target,7*sizeof(float))&&dino_keep_verified_crossing(dispatcher,actor,target+4,1))return;
    if(mode==1&&(uintptr_t)__builtin_return_address(0)==guest_context_base+wb_refs[304]&&
       readable(target,7*sizeof(float))&&dino_keep_verified_crossing(dispatcher,actor,target+4,0))return;
    stock_dino_queue_transform(dispatcher,actor,target,scalar,mode,from,goal,flags,options);
}

static void dino_observe_queue_source(void *dispatcher,uint64_t actor,const float *position,
                                      float scalar,unsigned char mode,const void *from,
                                      const void *goal,unsigned char flags,unsigned char options){
    dino_trace_active_queue("position",(uintptr_t)__builtin_return_address(0),actor,position,mode);
    static atomic_uint samples;
    static _Atomic uintptr_t reported[64];
    if(actor&&position&&atomic_load(&water_world_active)&&atomic_load(&samples)<24&&
       isfinite(position[0])&&isfinite(position[2])){
        uintptr_t caller=(uintptr_t)__builtin_return_address(0)-guest_context_base;
        unsigned slot=(unsigned)((caller^(caller>>7)^(caller>>14))&63);
        if(!atomic_load(&reported[slot])){
            const FPSpanSnapshot *snapshot=cached_spans();
            for(unsigned i=0;i<snapshot->count;i++){
                const FPSpan *span=&snapshot->spans[i];
                if(fminf(hypotf(position[0]-span->ax,position[2]-span->az),
                         hypotf(position[0]-span->bx,position[2]-span->bz))>30.f)continue;
                uintptr_t empty=0;
                if(atomic_compare_exchange_strong(&reported[slot],&empty,caller)&&
                   atomic_fetch_add(&samples,1)<24){
                    char line[200];
                    snprintf(line,sizeof(line),"DINOSAUR MOVE SOURCE caller=%llx actor=%llx span=%u "
                             "goal=%.2f,%.2f,%.2f mode=%u\r\n",
                             (unsigned long long)caller,(unsigned long long)actor,i,
                             position[0],position[1],position[2],(unsigned)mode);
                    startup_log_line(line);
                }
                break;
            }
        }
    }
    if(position&&atomic_load(&water_world_active))
        dino_match_accepted_goal(actor,(FPDinosaurBankExit){position[0],position[1],position[2]},"queued");
    if(readable(position,3*sizeof(*position)))
        dino_observe_approved_movement(actor,(FPDinosaurBankExit){position[0],position[1],position[2]},
                                       FP_DINO_APPROVAL_QUEUED);
    if(mode==0&&(uintptr_t)__builtin_return_address(0)==guest_context_base+wb_refs[102]&&
       dino_keep_verified_crossing(dispatcher,actor,position,0))return;
    if(dino_hold_unsafe_position(dispatcher,actor,position,mode,(uintptr_t)__builtin_return_address(0)))return;
    stock_dino_queue_position(dispatcher,actor,position,scalar,mode,from,goal,flags,options);
}

static unsigned char dino_record_move_tick(void *node,const void *frame,const void *context){
    uint64_t actor=0;
    if(context&&atomic_load(&water_world_active)){
        float delta;
        memcpy(&actor,(const unsigned char *)context+0x40,sizeof(actor));
        memcpy(&delta,(const unsigned char *)context+0x3c,sizeof(delta));
        if(actor&&isfinite(delta)&&delta>0.f){
            AcquireSRWLockExclusive(&dino_route_stop_lock);
            FPDinoMoveContext *move=&dino_moves[(actor^(actor>>32))&255];
            if(move->actor==actor)move->simulation+=delta;
            ReleaseSRWLockExclusive(&dino_route_stop_lock);
            dino_extend_crossing_timeout(actor,node,frame,delta,0);
        }
    }
    unsigned char result=stock_dino_move_tick(node,frame,context);
    if(result&&actor)dino_trace_crossing_move_tick(actor,result,node,frame);
    return result;
}
