/* Bounded numeric observation of native behaviour destination requests
   and crossing movement. Never alter targets, directions, routes or positions.
   No file writes, allocations, memory queries or additional engine calls. */
typedef void (*FPTravelRequest)(void*,uintptr_t,const void*,float);
static FPTravelRequest original_travel_transform,original_travel_position;
typedef void (*FPGuestNavPrepare)(void*);
static FPGuestNavPrepare original_guest_nav_prepare;
__declspec(dllexport) atomic_uintptr_t guest_native_navigation_owner;
__declspec(dllexport) atomic_uint guest_native_navigation_calls;
static void trace_guest_nav_prepare(void*owner){
    original_guest_nav_prepare(owner);
    atomic_store(&guest_native_navigation_owner,(uintptr_t)owner);
    atomic_fetch_add(&guest_native_navigation_calls,1);
}
/* Two separately typed active-stage observers. No engine calls beyond the
   original; retain exact ABI and delta-time argument. Counters saturate. */
typedef void (*FPGuestLogicalUpdate)(void*,float);
static FPGuestNavPrepare original_guest_particle_update;
static FPGuestLogicalUpdate original_guest_logical_update;
__declspec(dllexport) atomic_uintptr_t guest_particle_owner,guest_logical_owner;
__declspec(dllexport) atomic_uint guest_particle_calls,guest_logical_calls;
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
static void trace_guest_particle_pose(void*owner,const char*phase);
#endif
static void trace_guest_particles(void*owner){
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
    trace_guest_particle_pose(owner,"before");
#endif
    original_guest_particle_update(owner);
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
    trace_guest_particle_pose(owner,"after");
#endif
    if(atomic_load(&water_world_active)){
        atomic_store(&guest_particle_owner,(uintptr_t)owner);
        if(atomic_load(&guest_particle_calls)<4096)atomic_fetch_add(&guest_particle_calls,1);
    }
}
static void trace_guest_logical(void*owner,float delta){
    original_guest_logical_update(owner,delta);
    if(atomic_load(&water_world_active)){
        atomic_store(&guest_logical_owner,(uintptr_t)owner);
        if(atomic_load(&guest_logical_calls)<4096)atomic_fetch_add(&guest_logical_calls,1);
    }
}

typedef struct {
    uint64_t tick;uintptr_t owner,entity;unsigned world,kind;float parameter,target[8];
} FPGuestGoalTrace;
typedef struct {
    uint64_t tick;uintptr_t owner,row;unsigned world,parented,count;
    float x,z,current,returned,min_y,max_y,local[4],parent[4],rotation[4];
} FPGuestMovementTrace;
typedef struct {uintptr_t owner,row;unsigned count;float x,z;} FPGuestTraceTrack;
__declspec(dllexport) FPGuestGoalTrace guest_goal_trace[128];
__declspec(dllexport) FPGuestMovementTrace guest_movement_trace[192];
static FPGuestTraceTrack guest_trace_tracks[16];
__declspec(dllexport) unsigned guest_goal_trace_count,guest_movement_trace_count,guest_trace_track_count;
static atomic_uint guest_trace_active=1;
static SRWLOCK guest_trace_lock=SRWLOCK_INIT;
typedef void (*FPGuestDirectionSetter)(void*,unsigned,const float*);
static FPGuestDirectionSetter original_guest_direction_setter;
typedef struct {
    uint64_t tick;uintptr_t owner,path,context,caller;unsigned world,row;
    float vector[4];unsigned char state[224];
} FPGuestDirectionRecord;
__declspec(dllexport) FPGuestDirectionRecord guest_direction_records[160];
__declspec(dllexport) atomic_uint guest_direction_count;
static SRWLOCK guest_direction_lock=SRWLOCK_INIT;
/* A bounded station capture correlates the existing direction-writer
   record with the height samples by owner and row. The field key is opaque. */
static atomic_uint gyro_guest_samples;
static void gyro_guest_route_sample(void*owner,unsigned row,const void*path,const void*context,unsigned applied,float delta){
    if(!isfinite(delta)||delta<=0.f)return;
    if(!path||!context||atomic_load(&gyro_guest_samples)>=48)return;
    if(read_pointer(context,0x190)!=(uintptr_t)owner||read_u32(path,0x2c)!=row)return;
    float x=read_float(path,0x34),z=read_float(path,0x3c);
    if(!(fabsf(x-533.f)<=4.f&&fabsf(z+852.f)<=5.f))return;
    unsigned slot=atomic_fetch_add(&gyro_guest_samples,1);
    if(slot>=48)return;
    char line[320];
    snprintf(line,sizeof(line),"GYRO GUEST owner=%llx row=%u xz=%.3f,%.3f field_key=%llx goal=%llx mode=%u applied=%u transit_site=%u selected=%u bridge_endpoints=%llu,%llu delta=%.5f step_reason=%u\r\n",
        (unsigned long long)(uintptr_t)owner,row,x,z,
        (unsigned long long)read_pointer(path,0x40),
        (unsigned long long)read_pointer(path,0xd0),read_u32(path,0xbc),applied,bank_allow_transit,bank_support_selected,
        (unsigned long long)(bank_support_selected?bank_support_edge.a:0),
        (unsigned long long)(bank_support_selected?bank_support_edge.b:0),delta,gyro_step_reason);
    startup_log_line(line);
}
/* One record per destination and bank, reset when the park changes. */
static SRWLOCK rebuilt_guest_trace_lock=SRWLOCK_INIT;
static unsigned rebuilt_guest_trace_world;
static uint64_t rebuilt_guest_goals[2][64];
static unsigned rebuilt_guest_goal_count[2];
static void trace_rebuilt_bank(unsigned row,const void*path,const void*context,const float*input,
                               const float*applied,float delta){
    if(!path||!context||!input||!isfinite(delta)||delta<=0.f||read_u32(path,0x2c)!=row||
       *((const unsigned char*)path+0xb8)!=14||read_u32(path,0xbc)!=4)return;
    float x=read_float(path,0x34),z=read_float(path,0x3c);
    unsigned bank;
    if(fabsf(x-702.846f)<=15.f&&fabsf(z+731.845f)<=15.f)bank=0;
    else if(fabsf(x-658.480f)<=15.f&&fabsf(z+777.949f)<=15.f)bank=1;
    else return;
    uint64_t goal=read_pointer(path,0xd0);
    unsigned world=atomic_load(&guest_graph_world);
    if(!goal||!TryAcquireSRWLockExclusive(&rebuilt_guest_trace_lock))return;
    if(rebuilt_guest_trace_world!=world){
        rebuilt_guest_trace_world=world;
        rebuilt_guest_goal_count[0]=rebuilt_guest_goal_count[1]=0;
    }
    unsigned count=rebuilt_guest_goal_count[bank],i=0;
    while(i<count&&rebuilt_guest_goals[bank][i]!=goal)i++;
    int capture=i==count&&count<64;
    if(capture){rebuilt_guest_goals[bank][count]=goal;rebuilt_guest_goal_count[bank]=count+1;}
    ReleaseSRWLockExclusive(&rebuilt_guest_trace_lock);
    if(!capture)return;
    void*manager=(void*)read_pointer(context,0xa8);
    float destination[3]={NAN,NAN,NAN};
    /* Reuse the same destination resolver as the live bridge planner. */
    int resolved=manager&&readable(manager,0x318)&&bank_goal_position(manager,goal,destination);
    char line[320];
    snprintf(line,sizeof(line),
        "REBUILT DEST bank=%u world=%u goal=%llx row=%u xz=%.3f,%.3f native=%.3f,%.3f guided=%u resolved=%d destination=%.3f,%.3f,%.3f\r\n",
        bank,world,(unsigned long long)goal,row,x,z,input[0],input[1],applied!=input,
        resolved,destination[0],destination[1],destination[2]);
    startup_log_line(line);
}
/* ABI captured at the seven exact Crowd direction-writer callers. */
static void fp_guest_direction_impl(void*owner,unsigned row,const float*vector,
        uintptr_t caller,const void*path,const void*context,void*frame,float*register_position,float delta){
    bank_support_selected=0;gyro_step_reason=0;
    bank_allow_transit=caller==guest_context_base+fp_sites[34]+5;
    float corrected[4];
    const float*applied=atomic_load(&water_world_active)&&bank_direction(owner,row,vector,path,context,corrected)?corrected:vector;
    if(applied!=vector&&frame){
        if(bank_pending_step(caller,path,frame,register_position,delta,vector,applied))
            bank_commit_support(owner,row);
        else applied=vector;
    }
    if(atomic_load(&water_world_active))gyro_guest_route_sample(owner,row,path,context,applied!=vector,delta);
    if(atomic_load(&water_world_active))trace_rebuilt_bank(row,path,context,vector,applied,delta);
    /* Resolve the handle the original caller is about to use for its
       transform write. Publish support under the row read by the height sampler. */
    static atomic_uint transform_samples;
    if(bank_allow_transit&&applied!=vector&&bank_support_selected&&frame&&path&&context){
        const void*manager=(const void*)read_pointer(context,0xa8);
        const unsigned char prologue[]={0x48,0x89,0x5c,0x24,0x10,0x4c,0x89,0x44,0x24,0x18,0x55,0x56,0x57,0x48,0x83,0xec,0x20};
        uintptr_t address=guest_context_base+wb_refs[50];
        if(manager&&readable(manager,0x318)&&readable((const void*)address,sizeof(prologue))&&
           !memcmp((const void*)address,prologue,sizeof(prologue))){
            typedef void*(*Resolve)(const void*,unsigned*,uint64_t);
            unsigned resolved=UINT32_MAX;
            uint64_t handle=read_pointer(frame,0);
            if(handle)((Resolve)address)(manager,&resolved,handle);
            if(resolved<65536)bank_commit_support((void*)manager,resolved);
            if(atomic_load(&transform_samples)<32&&
               fabsf(read_float(path,0x34)-533.f)<=4.f&&fabsf(read_float(path,0x3c)+852.f)<=5.f&&
               atomic_fetch_add(&transform_samples,1)<32){
                char text[240];
                snprintf(text,sizeof(text),"GYRO TRANSFORM movement_owner=%llx row=%u transform_owner=%llx transform_row=%u handle=%llx\r\n",
                    (unsigned long long)(uintptr_t)owner,row,(unsigned long long)(uintptr_t)manager,resolved,(unsigned long long)handle);
                startup_log_line(text);
            }
        }
    }
    original_guest_direction_setter(owner,row,applied);
    if(!atomic_load(&water_world_active)||atomic_load(&guest_direction_count)>=160||!path||!vector)return;
    if(!TryAcquireSRWLockExclusive(&guest_direction_lock))return;
    unsigned index=atomic_load(&guest_direction_count);
    if(index<160){
        FPGuestDirectionRecord*v=&guest_direction_records[index];
        memset(v,0,sizeof(*v));v->tick=GetTickCount64();v->owner=(uintptr_t)owner;
        v->path=(uintptr_t)path;v->context=(uintptr_t)context;v->caller=caller;
        v->world=atomic_load(&guest_graph_world);v->row=row;
        memcpy(v->vector,vector,16);memcpy(v->state,path,224);
        atomic_store(&guest_direction_count,index+1);
    }
    ReleaseSRWLockExclusive(&guest_direction_lock);
}
void fp_guest_direction_probe(void*owner,unsigned row,const float*vector,uintptr_t caller,const void*path,const void*context){
    fp_guest_direction_impl(owner,row,vector,caller,path,context,NULL,NULL,0);
}
void fp_guest_step_probe(void*owner,unsigned row,const float*vector,uintptr_t caller,const void*path,const void*context,void*frame,float*register_position,float delta){
    fp_guest_direction_impl(owner,row,vector,caller,path,context,frame,register_position,delta);
}
extern void fp_guest_direction_relay(void);
__asm__(".text\n.globl fp_guest_direction_relay\n.seh_proc fp_guest_direction_relay\nfp_guest_direction_relay:\n"
"subq $120,%rsp\n.seh_stackalloc 120\n"
"movups %xmm7,80(%rsp)\n.seh_savexmm %xmm7,80\n.seh_endprologue\n"
"movq 120(%rsp),%r9\nmovq %r12,32(%rsp)\nmovq %r13,40(%rsp)\n"
"movq %rbp,48(%rsp)\nleaq 80(%rsp),%rax\nmovq %rax,56(%rsp)\nmovss %xmm12,64(%rsp)\n"
"callq fp_guest_step_probe\nmovups 80(%rsp),%xmm7\naddq $120,%rsp\nret\n.seh_endproc\n");

static void route_trace_reset(void){
    AcquireSRWLockExclusive(&guest_trace_lock);
    atomic_store(&guest_direction_count,0);
    guest_goal_trace_count=guest_movement_trace_count=guest_trace_track_count=0;
    atomic_store(&guest_particle_owner,0);atomic_store(&guest_logical_owner,0);
    atomic_store(&guest_particle_calls,0);atomic_store(&guest_logical_calls,0);
    atomic_store(&guest_native_navigation_owner,0);atomic_store(&guest_native_navigation_calls,0);
    memset(guest_trace_tracks,0,sizeof(guest_trace_tracks));
    atomic_store(&guest_trace_active,1);ReleaseSRWLockExclusive(&guest_trace_lock);
}
static int route_trace_active(void){return atomic_load(&guest_trace_active)!=0&&atomic_load(&navigation_active)!=0;}
static void trace_destination(void*owner,uintptr_t entity,const void*target,float parameter,unsigned kind){
    if(!atomic_load(&water_world_active)||!cached_spans()->count||!target)return;
    if(!TryAcquireSRWLockExclusive(&guest_trace_lock))return;
    if(guest_goal_trace_count<128){
        FPGuestGoalTrace*v=&guest_goal_trace[guest_goal_trace_count++];memset(v,0,sizeof(*v));
        v->tick=GetTickCount64();v->owner=(uintptr_t)owner;v->entity=entity;
        v->world=atomic_load(&guest_graph_world);v->kind=kind;v->parameter=parameter;
        /* These are exactly the16/32 bytes read by the original callee. */
        memcpy(v->target,target,kind==1?32:16);
    }
    ReleaseSRWLockExclusive(&guest_trace_lock);
}
static void trace_travel_transform(void*owner,uintptr_t entity,const void*target,float parameter){
    trace_destination(owner,entity,target,parameter,1);
    original_travel_transform(owner,entity,target,parameter);
}
static void trace_travel_position(void*owner,uintptr_t entity,const void*target,float parameter){
    trace_destination(owner,entity,target,parameter,2);
    original_travel_position(owner,entity,target,parameter);
}
static void trace_guest_route(const FPGuestContext*c,int parented,float x,float z,float current,float returned,unsigned count,float min_y,float max_y){
    if(!route_trace_active()||!isfinite(x)||!isfinite(z)||!TryAcquireSRWLockExclusive(&guest_trace_lock))return;
    FPGuestTraceTrack*t=NULL;
    for(unsigned i=0;i<guest_trace_track_count;i++)if(guest_trace_tracks[i].owner==c->owner&&guest_trace_tracks[i].row==c->row){t=&guest_trace_tracks[i];break;}
    if(!t&&count>1&&max_y-min_y>.5f&&guest_trace_track_count<16){
        t=&guest_trace_tracks[guest_trace_track_count++];*t=(FPGuestTraceTrack){.owner=c->owner,.row=c->row};
    }
    if(t&&t->count<12&&guest_movement_trace_count<192){
        float dx=x-t->x,dz=z-t->z;
        if(!t->count||dx*dx+dz*dz>=1.f){
            FPGuestMovementTrace*v=&guest_movement_trace[guest_movement_trace_count++];memset(v,0,sizeof(*v));
            v->tick=GetTickCount64();v->owner=c->owner;v->row=c->row;
            v->world=atomic_load(&guest_graph_world);v->parented=(unsigned)parented;v->count=count;
            v->x=x;v->z=z;v->current=current;v->returned=returned;v->min_y=min_y;v->max_y=max_y;
            memcpy(v->local,c->local,16);memcpy(v->parent,c->parent,16);memcpy(v->rotation,c->rotation,16);
            t->count++;t->x=x;t->z=z;
        }
    }
    unsigned complete=0;for(unsigned i=0;i<guest_trace_track_count;i++)if(guest_trace_tracks[i].count==12)complete++;
    if(guest_movement_trace_count==192||complete==16)atomic_store(&guest_trace_active,0);
    ReleaseSRWLockExclusive(&guest_trace_lock);
}
