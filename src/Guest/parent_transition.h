/* Remember the supported pose while the engine detaches and replaces the parent. */
typedef void (*FPGuestAttachParent)(void*,unsigned,unsigned);
static FPGuestAttachParent original_guest_attach_parent;
typedef struct {
    uintptr_t owner;
    unsigned row,world;
    ULONGLONG tick;
    FPSpan span;
    float x,z;
} FPDetachedDeck;
static FPDetachedDeck guest_detached_decks[128];
static SRWLOCK guest_detached_deck_lock=SRWLOCK_INIT;

/* The live capture showed a valid root at deck height one update before
   it acquired a crowd parent. Key the handoff to that same actor row. */
static void remember_root_deck(const FPGuestContext*guest,float x,float z,float current,float ground){
    if(!guest->owner||guest->row>=65536)return;
    FPDeckGuest support=deck_guest_read(guest,deck_guest_slot(guest));
    float deck;
    if(!support.valid||!fp_span_height(&support.span,x,z,ground,&deck)||
       fabsf(current-deck)>.15f)return;
    if(!TryAcquireSRWLockExclusive(&guest_detached_deck_lock))return;
    guest_detached_decks[guest->row&127]=(FPDetachedDeck){
        guest->owner,(unsigned)guest->row,support.world,GetTickCount64(),support.span,x,z};
    ReleaseSRWLockExclusive(&guest_detached_deck_lock);
}

static void remember_guest_detached_deck(const FPGuestContext*guest,unsigned row,const float pose[8]){
    if(!TryAcquireSRWLockShared(&guest_avoidance_track_lock))return;
    FPGuestAvoidanceTrack track=guest_avoidance_tracks[guest_avoidance_slot(guest)];
    ReleaseSRWLockShared(&guest_avoidance_track_lock);
    unsigned world=atomic_load(&guest_graph_world);
    ULONGLONG now=GetTickCount64();
    float deck;
    if(!guest_avoidance_match(&track,guest,world,now)||
       !fp_span_height(&track.span,pose[4],pose[6],-1000000.f,&deck)||
       !isfinite(pose[5])||fabsf(pose[5]-deck)>.2f)return;
    if(!TryAcquireSRWLockExclusive(&guest_detached_deck_lock))return;
    guest_detached_decks[row&127]=(FPDetachedDeck){guest->owner,row,world,now,track.span,pose[4],pose[6]};
    ReleaseSRWLockExclusive(&guest_detached_deck_lock);
}

typedef unsigned char (*FPGuestReactionReparent)(void*,uint64_t,uint64_t,unsigned char);
static FPGuestReactionReparent original_guest_reaction_reparent;
static _Thread_local void* guest_reaction_transform;

/* Only the crowd reaction caller enables this capture. The composed
   position inside the native reparent routine is still on the old parent. */
static unsigned char guest_reaction_reparent(void*owner,uint64_t actor,uint64_t parent,unsigned char preserve){
    static atomic_uint events;
    if(atomic_load(&water_world_active)&&atomic_load(&events)<32&&
       atomic_fetch_add(&events,1)<32){
        char line[192];
        snprintf(line,sizeof(line),
            "GUEST REACTION BEGIN actor=%llx parent_entity=%llx owner=%llx tick=%llu\r\n",
            (unsigned long long)actor,(unsigned long long)parent,
            (unsigned long long)(uintptr_t)owner,(unsigned long long)GetTickCount64());
        startup_log_line(line);
    }
    void*previous=guest_reaction_transform;
    guest_reaction_transform=owner;
    unsigned char result=original_guest_reaction_reparent(owner,actor,parent,preserve);
    guest_reaction_transform=previous;
    return result;
}

static void* guest_reaction_source_pose(const void*owner,float*pose,unsigned row){
    void*result=original_guest_compose_pose(owner,pose,row);
    if(guest_reaction_transform!=owner||row>=65536||!atomic_load(&water_world_active))return result;
    fp_wide_record(FP_WIDE_REACTION,(uintptr_t)owner,row,pose[4],pose[5],pose[6],0,0,0);
    static atomic_uint events;
    if(atomic_load(&events)<32&&atomic_fetch_add(&events,1)<32){
        char line[224];
        snprintf(line,sizeof(line),
            "GUEST REACTION SOURCE owner=%llx row=%u xyz=%.3f,%.3f,%.3f tick=%llu\r\n",
            (unsigned long long)(uintptr_t)owner,row,pose[4],pose[5],pose[6],
            (unsigned long long)GetTickCount64());
        startup_log_line(line);
    }
    uintptr_t parents=read_pointer(owner,0x2e8);
    unsigned prior=parents?read_u32((const void*)parents,row*4):UINT32_MAX;
    if(!prior||prior>=65536)return result;
    FPGuestContext guest={.owner=(uintptr_t)owner,.row=prior};
    remember_guest_detached_deck(&guest,row,pose);
    return result;
}

static int restore_guest_reattachment(void*owner,unsigned row){
    if(row>=65536||!atomic_load(&water_world_active)||
       !TryAcquireSRWLockShared(&guest_detached_deck_lock))return 0;
    FPDetachedDeck remembered=guest_detached_decks[row&127];
    ReleaseSRWLockShared(&guest_detached_deck_lock);
    if(remembered.owner!=(uintptr_t)owner||remembered.row!=row||
       remembered.world!=atomic_load(&guest_graph_world)||
       GetTickCount64()-remembered.tick>750)return 0;
    uintptr_t parents=read_pointer(owner,0x2e8),poses=read_pointer(owner,0x310);
    if(!parents||!poses)return 0;
    unsigned parent=read_u32((const void*)parents,row*4);
    if(!parent||parent>=65536||parent==row)return 0;
    _Alignas(16) float world_pose[8],parent_pose[8];
    original_guest_compose_pose(owner,world_pose,row);
    if(!isfinite(world_pose[5])||hypotf(world_pose[4]-remembered.x,world_pose[6]-remembered.z)>4.f)return 0;
    const FPSpanSnapshot*snapshot=cached_spans();
    float deck=NAN;
    for(unsigned i=0;i<snapshot->count;i++){
        if(!memcmp(&snapshot->spans[i],&remembered.span,sizeof(FPSpan))&&
           cached_span_height(snapshot,i,world_pose[4],world_pose[6],-1000000.f,&deck))break;
    }
    float lift=deck-world_pose[5];
    if(!isfinite(lift)||lift<.35f)return 0;
    original_guest_compose_pose(owner,parent_pose,parent);
    /* Crowd parents may yaw. A tilted or scaled parent requires the full
       inverse transform and is left to the normal height follower. */
    if(!isfinite(parent_pose[0])||!isfinite(parent_pose[2])||
       fabsf(parent_pose[0])>.001f||fabsf(parent_pose[2])>.001f||
       !isfinite(parent_pose[7])||fabsf(parent_pose[7]-1.f)>.001f)return 0;
    unsigned char*local=(unsigned char*)poses+(size_t)row*32+20;
    float local_y=read_float(local,0)+lift;
    if(!isfinite(local_y))return 0;
    memcpy(local,&local_y,sizeof(local_y));
    static atomic_uint notes;
    if(atomic_load(&notes)<24&&atomic_fetch_add(&notes,1)<24){
        char line[224];
        snprintf(line,sizeof(line),
            "GUEST REATTACH DECK owner=%llx row=%u parent=%u from=%.3f deck=%.3f\r\n",
            (unsigned long long)(uintptr_t)owner,row,parent,world_pose[5],deck);
        startup_log_line(line);
    }
    return 1;
}

static void guest_attach_deck_parent(void*owner,unsigned parent,unsigned row){
    original_guest_attach_parent(owner,parent,row);
    if(parent&&parent<65536&&restore_guest_reattachment(owner,row))
        original_guest_pose_commit(owner,row);
}

typedef void (*FPGuestRemoveParent)(void*,unsigned);
static FPGuestRemoveParent original_guest_remove_parent;

/* The old parent is cleared here, before the caller assigns the new
   parent. The caller holds the transform lock across both operations. */
static void trace_guest_detachment(void*owner,unsigned row){
    uintptr_t site=(uintptr_t)__builtin_return_address(0)-guest_context_base-5;
    static atomic_uint notes;
    if(row>=65536||!atomic_load(&water_world_active)){
        original_guest_remove_parent(owner,row);
        return;
    }
    uintptr_t parents=read_pointer(owner,0x2e8);
    unsigned prior=parents?read_u32((const void*)parents,row*4):UINT32_MAX;
    FPGuestContext guest={.owner=(uintptr_t)owner,.row=prior};
    if(!prior||prior>=65536||!guest_avoidance_was_on_deck(&guest)){
        original_guest_remove_parent(owner,row);
        return;
    }
    _Alignas(16) float before[8],after[8];
    original_guest_compose_pose(owner,before,row);
    original_guest_remove_parent(owner,row);
    original_guest_compose_pose(owner,after,row);
    if(site==wb_refs[48])remember_guest_detached_deck(&guest,row,after);
    fp_wide_record(FP_WIDE_DETACH,(uintptr_t)owner,row,after[4],after[5],after[6],before[5],0,prior);
    if(atomic_load(&notes)>=32||atomic_fetch_add(&notes,1)>=32)return;
    char line[272];
    snprintf(line,sizeof(line),
        "GUEST DETACH site=%llx owner=%llx row=%u prior=%u from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f\r\n",
        (unsigned long long)site,(unsigned long long)(uintptr_t)owner,row,prior,
        before[4],before[5],before[6],after[4],after[5],after[6]);
    startup_log_line(line);
}

static void trace_guest_pose_commit(void*owner,unsigned row,const void*wrapper,unsigned particle){
    original_guest_pose_commit(owner,row);
    if(FP_WIDE_TRACE_ENABLED&&row<65536&&atomic_load(&water_world_active)){
        _Alignas(16) float wide_pose[8];
        original_guest_compose_pose(owner,wide_pose,row);
        uintptr_t parent_rows=read_pointer(owner,0x2e8);
        unsigned wide_parent=parent_rows?read_u32((const void*)parent_rows,row*4):UINT32_MAX;
        uintptr_t entities=read_pointer(owner,0x2e0);
        uint64_t entity=entities?read_pointer((const void*)entities,(size_t)row*8):0;
        fp_wide_record_entity(FP_WIDE_WRITE,(uintptr_t)owner,row,entity,
            wide_pose[4],wide_pose[5],wide_pose[6],0,0,wide_parent);
    }
    if(!FP_WIDE_TRACE_ENABLED||row>=65536||particle>=65536||!atomic_load(&guest_avoidance_height_notes)||
       atomic_load(&guest_pose_notes)>=32)return;
    FPGuestContext c={.owner=(uintptr_t)owner,.row=row};
    uintptr_t parents=read_pointer(owner,0x2e8);
    unsigned parent=parents?read_u32((const void*)parents,row*4):UINT32_MAX;
    unsigned world=atomic_load(&guest_graph_world);
    ULONGLONG now=GetTickCount64();
    if(!TryAcquireSRWLockExclusive(&guest_avoidance_track_lock))return;
    FPGuestAvoidanceTrack*t=&guest_avoidance_tracks[guest_avoidance_slot(&c)];
    if(!guest_avoidance_match(t,&c,world,now)&&parent>0&&parent<65536){
        c.row=parent;
        t=&guest_avoidance_tracks[guest_avoidance_slot(&c)];
    }
    int observed=guest_avoidance_match(t,&c,world,now)&&t->reported==1;
    if(observed)t->reported=2;
    ReleaseSRWLockExclusive(&guest_avoidance_track_lock);
    if(!observed||atomic_fetch_add(&guest_pose_notes,1)>=32)return;
    uintptr_t poses=read_pointer(owner,0x310),flags=read_pointer(wrapper,0x3d0);
    if(!poses)return;
    const unsigned char*flag=(const unsigned char*)(flags+particle);
    int align=flags&&readable(flag,1)?*flag:-1;
    float local_y=read_float((const void*)poses,row*32+20);
    float parent_y=parent>0&&parent<65536?read_float((const void*)poses,parent*32+20):0.f;
    _Alignas(16) float composed[8];
    original_guest_compose_pose(owner,composed,row);
    if(TryAcquireSRWLockExclusive(&guest_pose_watch_lock)){
        if(guest_pose_watch.world!=world||now>guest_pose_watch.expires){
            guest_pose_watch.manager=(uintptr_t)owner;
            guest_pose_watch.row=row;
            guest_pose_watch.parent=parent;
            guest_pose_watch.world=world;
            guest_pose_watch.expires=now+2000;
            guest_pose_watch.local_y=local_y;
            guest_pose_watch.parent_y=parent_y;
            guest_pose_watch.notes=0;
        }
        ReleaseSRWLockExclusive(&guest_pose_watch_lock);
    }
    char line[240];
    snprintf(line,sizeof(line),
        "GUEST POSE COMMIT owner=%llx row=%u parent=%u local_y=%.3f parent_y=%.3f world_xyz=%.3f,%.3f,%.3f align=%d tick=%llu\r\n",
        (unsigned long long)(uintptr_t)owner,row,parent,local_y,parent_y,composed[4],composed[5],composed[6],align,(unsigned long long)now);
    startup_log_line(line);
}
