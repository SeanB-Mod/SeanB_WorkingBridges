/* Associate sampled animation and collision poses with their original crowd record. */
typedef void (*FPGuestPoseCommit)(void*,unsigned);
typedef void* (*FPGuestComposePose)(const void*,float*,unsigned);
static FPGuestComposePose original_guest_compose_pose;
static FPGuestPoseCommit original_guest_pose_commit;
static atomic_uint guest_pose_notes;

/* Follow one captured transform through the particle pass. The transform
   manager comes from the current native owner, never from a saved pointer. */
static SRWLOCK guest_pose_watch_lock=SRWLOCK_INIT;
static struct {
    uintptr_t manager;
    unsigned row,parent,world;
    ULONGLONG expires;
    float local_y,parent_y;
    unsigned notes;
} guest_pose_watch;

static void trace_guest_pose_read(uintptr_t manager,const char*phase,uintptr_t site,unsigned written_row){
    if(!manager||!atomic_load(&guest_pose_notes)||!atomic_load(&water_world_active)||
       !TryAcquireSRWLockExclusive(&guest_pose_watch_lock))return;
    ULONGLONG now=GetTickCount64();
    if(manager!=guest_pose_watch.manager||now>guest_pose_watch.expires||
       (site&&written_row!=guest_pose_watch.row&&written_row!=guest_pose_watch.parent)||
       guest_pose_watch.world!=atomic_load(&guest_graph_world)||guest_pose_watch.notes>=12){
        ReleaseSRWLockExclusive(&guest_pose_watch_lock);
        return;
    }
    unsigned row=guest_pose_watch.row,parent=guest_pose_watch.parent;
    uintptr_t parents=read_pointer((const void*)manager,0x2e8);
    uintptr_t poses=read_pointer((const void*)manager,0x310);
    if(!parents||!poses||read_u32((const void*)parents,row*4)!=parent){
        ReleaseSRWLockExclusive(&guest_pose_watch_lock);
        return;
    }
    float local_y=read_float((const void*)poses,row*32+20);
    float parent_y=parent>0&&parent<65536?read_float((const void*)poses,parent*32+20):0.f;
    int changed=isfinite(local_y)&&isfinite(parent_y)&&
        ((!site&&guest_pose_watch.notes<2)||fabsf(local_y-guest_pose_watch.local_y)>.25f||
        fabsf(parent_y-guest_pose_watch.parent_y)>.25f);
    if(changed){
        guest_pose_watch.local_y=local_y;
        guest_pose_watch.parent_y=parent_y;
        guest_pose_watch.notes++;
    }
    ReleaseSRWLockExclusive(&guest_pose_watch_lock);
    if(!changed)return;
    char line[240];
    snprintf(line,sizeof(line),
        "GUEST POSE FOLLOW phase=%s site=%llx owner=%llx row=%u parent=%u local_y=%.3f parent_y=%.3f tick=%llu\r\n",
        phase,(unsigned long long)site,(unsigned long long)manager,row,parent,local_y,parent_y,(unsigned long long)now);
    startup_log_line(line);
}

static void trace_guest_particle_pose(void*owner,const char*phase){
    if(FP_WIDE_TRACE_ENABLED&&atomic_load(&guest_pose_notes))
        trace_guest_pose_read(read_pointer(owner,0x328),phase,0,0);
}

static int restore_guest_reattachment(void*owner,unsigned row);

static void trace_guest_other_pose_commit(void*owner,unsigned row){
    uintptr_t caller=(uintptr_t)__builtin_return_address(0);
    /* These crowd paths initialize a newly attached guest's local pose. */
    uintptr_t site=caller-guest_context_base-5;
    if(site==wb_refs[110]||site==wb_refs[109])restore_guest_reattachment(owner,row);
    original_guest_pose_commit(owner,row);
    if(FP_WIDE_TRACE_ENABLED&&atomic_load(&guest_pose_notes))
        trace_guest_pose_read((uintptr_t)owner,"write",caller-guest_context_base-5,row);
}

/* The locomotion job's current record is held in RBX at this call.
   Only a matching transform row identifies the watched guest here. */
static void trace_guest_animation_pose(void*owner,unsigned row,const void*state){
    original_guest_pose_commit(owner,row);
    if(FP_WIDE_TRACE_ENABLED&&row<65536&&atomic_load(&water_world_active)){
        _Alignas(16) float wide_pose[8];
        original_guest_compose_pose(owner,wide_pose,row);
        fp_wide_record(FP_WIDE_ANIMATION,(uintptr_t)owner,row,wide_pose[4],wide_pose[5],wide_pose[6],0,0,read_u32(state,0x64));
    }
    if(!FP_WIDE_TRACE_ENABLED||!atomic_load(&guest_pose_notes)||!TryAcquireSRWLockShared(&guest_pose_watch_lock))return;
    ULONGLONG now=GetTickCount64();
    int match=guest_pose_watch.manager==(uintptr_t)owner&&guest_pose_watch.row==row&&
        guest_pose_watch.world==atomic_load(&guest_graph_world)&&now<=guest_pose_watch.expires;
    ReleaseSRWLockShared(&guest_pose_watch_lock);
    if(!match||!readable(state,0x68)||read_u32(state,0x58)!=row)return;
    static atomic_uint records;
    if(atomic_load(&records)>=32||atomic_fetch_add(&records,1)>=32)return;
    _Alignas(16) float pose[8];
    original_guest_compose_pose(owner,pose,row);
    char line[256];
    snprintf(line,sizeof(line),
        "GUEST ANIMATION POSE owner=%llx row=%u animation=%u state=%u world_xyz=%.3f,%.3f,%.3f tick=%llu\r\n",
        (unsigned long long)(uintptr_t)owner,row,read_u32(state,0x5c),read_u32(state,0x64),
        pose[4],pose[5],pose[6],(unsigned long long)now);
    startup_log_line(line);
}

/* This commit follows the game's baked-bone blend. Match descendants
   through the current transform hierarchy, with a bounded traversal. */
static void trace_guest_bone_pose(void*owner,unsigned row,const void*batch,size_t index_offset){
    original_guest_pose_commit(owner,row);
    static atomic_uint records,other_records;
    if(!FP_WIDE_TRACE_ENABLED||!atomic_load(&guest_pose_notes)||row>=65536||(atomic_load(&records)>=40&&atomic_load(&other_records)>=8)||
       !TryAcquireSRWLockShared(&guest_pose_watch_lock))return;
    ULONGLONG now=GetTickCount64();
    unsigned root=guest_pose_watch.row;
    int active=guest_pose_watch.manager==(uintptr_t)owner&&
        guest_pose_watch.world==atomic_load(&guest_graph_world)&&now<=guest_pose_watch.expires;
    ReleaseSRWLockShared(&guest_pose_watch_lock);
    if(!active||row==root)return;
    uintptr_t parents=read_pointer(owner,0x2e8);
    if(!parents)return;
    unsigned ancestor=row;
    for(unsigned depth=0;depth<32&&ancestor<65536&&ancestor!=root;depth++){
        unsigned next=read_u32((const void*)parents,ancestor*4);
        if(next==ancestor)return;
        ancestor=next;
    }
    if(ancestor!=root)return;
    uintptr_t joint_table=read_pointer(batch,0x438);
    unsigned joint=joint_table?read_u32((const void*)joint_table,index_offset):UINT32_MAX;
    /* These indices are shared by the checked AM/AF crowd model variants.
       Reserve records for these joints while retaining some unmapped samples. */
    int tracked_joint=joint==1||joint==81||joint==82||joint==96||joint==97;
    if(tracked_joint){
        if(atomic_load(&records)>=40||atomic_fetch_add(&records,1)>=40)return;
    }else if(atomic_load(&other_records)>=8||atomic_fetch_add(&other_records,1)>=8)return;
    _Alignas(16) float pose[8];
    original_guest_compose_pose(owner,pose,row);
    char line[256];
    snprintf(line,sizeof(line),
        "GUEST BAKED BONE owner=%llx root=%u bone=%u joint=%u world_xyz=%.3f,%.3f,%.3f tick=%llu\r\n",
        (unsigned long long)(uintptr_t)owner,root,row,joint,pose[4],pose[5],pose[6],(unsigned long long)now);
    startup_log_line(line);
}

typedef void (*FPGuestCollisionGround)(const void*,uint64_t);
typedef void (*FPGuestCollisionSample)(const float*,void*,void*,float*,void*,void*);
static FPGuestCollisionGround original_guest_collision_ground;
static FPGuestCollisionSample original_guest_collision_sample;
typedef struct {uint64_t body;FPGuestContext guest;} FPGuestCollisionIdentity;
static FPGuestCollisionIdentity guest_collision_identities[128];
static SRWLOCK guest_collision_identity_lock=SRWLOCK_INIT;
static _Thread_local FPGuestCollisionIdentity guest_collision_actor;
static _Thread_local unsigned guest_collision_match;

static void remember_guest_collision_body(const void*owner,unsigned row,uint64_t body){
    if(!body||row>=65536||!atomic_load(&water_world_active))return;
    FPGuestContext guest={.owner=(uintptr_t)owner,.row=row};
    if(!guest_avoidance_was_on_deck(&guest)){
        uintptr_t parents=read_pointer(owner,0x2e8);
        unsigned parent=parents?read_u32((const void*)parents,row*4):UINT32_MAX;
        if(!parent||parent>=65536)return;
        guest.row=parent;
        if(!guest_avoidance_was_on_deck(&guest))return;
    }
    if(!TryAcquireSRWLockExclusive(&guest_collision_identity_lock))return;
    guest_collision_identities[(body^(body>>32))&127]=(FPGuestCollisionIdentity){body,guest};
    ReleaseSRWLockExclusive(&guest_collision_identity_lock);
}

static void guest_collision_ground(const void*manager,uint64_t body){
    FPGuestCollisionIdentity previous=guest_collision_actor;
    unsigned previous_match=guest_collision_match;
    guest_collision_actor=(FPGuestCollisionIdentity){.body=body};
    guest_collision_match=0;
    if(body&&atomic_load(&water_world_active)&&TryAcquireSRWLockShared(&guest_collision_identity_lock)){
        FPGuestCollisionIdentity candidate=guest_collision_identities[(body^(body>>32))&127];
        if(candidate.body==body){
            guest_collision_match=1;
            if(candidate.guest.owner==read_pointer(manager,0x328)){
                guest_collision_actor=candidate;
                guest_collision_match=2;
            }
        }
        ReleaseSRWLockShared(&guest_collision_identity_lock);
    }
    original_guest_collision_ground(manager,body);
    guest_collision_actor=previous;
    guest_collision_match=previous_match;
}

static void guest_collision_sample(const float*xz,void*field,void*terrain,float*height,void*normal,void*hint){
    original_guest_collision_sample(xz,field,terrain,height,normal,hint);
    fp_wide_record(FP_WIDE_COLLISION,guest_collision_actor.guest.owner,guest_collision_actor.body,xz[0],*height,xz[1],0,0,guest_collision_match);
    FPGuestCollisionIdentity actor=guest_collision_actor;
    if(!actor.body||!atomic_load(&water_world_active)||!isfinite(*height))return;
    const FPSpanSnapshot*snapshot=cached_spans();
    float base=*height,deck=base;
    if(guest_collision_match==2){
        actor.guest.local[0]=xz[0];
        actor.guest.local[1]=base;
        actor.guest.local[2]=xz[1];
        deck=recover_guest_avoidance_deck(snapshot,&actor.guest,0,xz[0],xz[1],base,base,base);
    }
    int applied=deck!=base;
    if(applied)*height=deck;
    float nearby_deck;
    int on_footprint=cached_max_deck(snapshot,xz[0],xz[1],&nearby_deck);
    unsigned category=applied?4:on_footprint?guest_collision_match+1:0;
    static atomic_uint notes[5];
    if(atomic_load(&notes[category])>=8||atomic_fetch_add(&notes[category],1)>=8)return;
    char line[256];
    snprintf(line,sizeof(line),
        "GUEST COLLISION SAMPLE body=%llx row=%llu xz=%.3f,%.3f terrain=%.3f footprint=%d candidate=%.3f match=%u applied=%d\r\n",
        (unsigned long long)actor.body,(unsigned long long)actor.guest.row,xz[0],xz[1],
        base,on_footprint,on_footprint?nearby_deck:base,guest_collision_match,applied);
    startup_log_line(line);
}

