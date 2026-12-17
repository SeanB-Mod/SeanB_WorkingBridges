/* Carry the current deck through physics and reaction animation transfers. */
/* Crowd physics reads this composed pose immediately before looking up
   the actor's physics record. Observe only the watched root or its parent. */
static void* trace_guest_physics_pose(const void*owner,float*pose,unsigned row,uint64_t body){
    void*result=original_guest_compose_pose(owner,pose,row);
    remember_guest_collision_body(owner,row,body);
    fp_wide_record(FP_WIDE_PHYSICS,(uintptr_t)owner,row,pose[4],pose[5],pose[6],0,0,0);
    static atomic_uint records;
    if(!FP_WIDE_TRACE_ENABLED||!atomic_load(&guest_pose_notes)||atomic_load(&records)>=24||
       !TryAcquireSRWLockShared(&guest_pose_watch_lock))return result;
    ULONGLONG now=GetTickCount64();
    int match=guest_pose_watch.manager==(uintptr_t)owner&&
        (row==guest_pose_watch.row||row==guest_pose_watch.parent)&&
        guest_pose_watch.world==atomic_load(&guest_graph_world)&&now<=guest_pose_watch.expires;
    ReleaseSRWLockShared(&guest_pose_watch_lock);
    if(!match||atomic_fetch_add(&records,1)>=24)return result;
    char line[200];
    snprintf(line,sizeof(line),
        "GUEST PHYSICS POSE owner=%llx row=%u world_xyz=%.3f,%.3f,%.3f tick=%llu\r\n",
        (unsigned long long)(uintptr_t)owner,row,pose[4],pose[5],pose[6],(unsigned long long)now);
    startup_log_line(line);
    return result;
}

/* This world pose is copied to a second guest entity by the caller.
   Preserve its rotation and horizontal position, and require recent
   evidence of this exact guest using the same still-registered deck. */
static void* guest_transfer_deck_pose(const void*owner,float*pose,unsigned row){
    void*result=original_guest_compose_pose(owner,pose,row);
    if(row>=65536||!atomic_load(&water_world_active))return result;
    FPGuestContext context={.owner=(uintptr_t)owner,.row=row,
        .local={pose[4],pose[5],pose[6],pose[7]}};
    if(!guest_avoidance_was_on_deck(&context)){
        uintptr_t parents=read_pointer(owner,0x2e8);
        unsigned parent=parents?read_u32((const void*)parents,row*4):UINT32_MAX;
        if(!parent||parent>=65536)return result;
        context.row=parent;
        if(!guest_avoidance_was_on_deck(&context))return result;
    }
    const float previous=pose[5];
    pose[5]=recover_guest_avoidance_deck(cached_spans(),&context,0,
        pose[4],pose[6],previous,previous,previous);
    static atomic_uint records;
    if(pose[5]!=previous&&isfinite(previous)&&atomic_load(&records)<24&&
       atomic_fetch_add(&records,1)<24){
        char line[224];
        snprintf(line,sizeof(line),
            "GUEST TRANSFER DECK owner=%llx source=%u identity=%llu xz=%.3f,%.3f base=%.3f deck=%.3f\r\n",
            (unsigned long long)(uintptr_t)owner,row,(unsigned long long)context.row,
            pose[4],pose[6],previous,pose[5]);
        startup_log_line(line);
    }
    return result;
}

typedef void (*FPGuestStartClip)(const void*,const void*,const void*,const void*,float,unsigned char,float);
static FPGuestStartClip original_guest_start_clip;

static void trace_guest_start_clip(const void*manager,const void*state,const void*particle,
                                   const void*clip,float rate,unsigned char option,float blend){
    static atomic_uint notes;
    if(atomic_load(&water_world_active)&&atomic_load(&notes)<48&&
       readable(state,0x68)&&readable(clip,4)){
        const unsigned char* actor=state;
        unsigned group=actor[0x38],variant=actor[0x39];
        unsigned id=read_u32(clip,0),row=read_u32(state,0x58);
        uintptr_t settings=read_pointer(manager,0x310);
        if(id&&row<65536&&group<2&&variant<3&&settings){
            /* The settings loader resolves the eight JeepDive/JeepStep
               asset names into consecutive resource IDs in each record. */
            size_t record=(group*3u+variant)*0x358u;
            for(unsigned index=0;index<8;index++){
                if(read_u32((const void*)settings,record+0x138+index*4)!=id)continue;
                uintptr_t owner=read_pointer(manager,0x160);
                if(!owner||!readable((const void*)owner,0x328))break;
                _Alignas(16) float pose[8];
                original_guest_compose_pose((const void*)owner,pose,row);
                float deck;
                if(cached_max_deck(cached_spans(),pose[4],pose[6],&deck)&&
                   atomic_fetch_add(&notes,1)<48){
                    char line[256];
                    snprintf(line,sizeof(line),
                        "GUEST JEEP CLIP owner=%llx row=%u clip=%u reaction=%u xyz=%.3f,%.3f,%.3f deck=%.3f\\r\\n",
                        (unsigned long long)owner,row,id,index,pose[4],pose[5],pose[6],deck);
                    startup_log_line(line);
                }
                break;
            }
        }
    }
    if(FP_WIDE_TRACE_ENABLED&&atomic_load(&water_world_active)&&readable(state,0x68)&&readable(clip,4)){
        unsigned row=read_u32(state,0x58);
        uintptr_t owner=read_pointer(manager,0x160);
        if(row<65536&&owner){
            _Alignas(16) float wide_pose[8];
            original_guest_compose_pose((const void*)owner,wide_pose,row);
            fp_wide_record(FP_WIDE_CLIP,owner,row,wide_pose[4],wide_pose[5],wide_pose[6],rate,blend,read_u32(clip,0));
        }
    }
    original_guest_start_clip(manager,state,particle,clip,rate,option,blend);
}

