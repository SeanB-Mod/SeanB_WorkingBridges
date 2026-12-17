/* Associate native goal providers with accepted movement for the same actor. */
typedef const float *(*FPDinoPositionProvider)(void *,const void *,const void *,const void *);
static const float *dino_observe_goal_provider(void *node,const void *frame,
                                               const void *context,const void *argument){
    uintptr_t table=read_pointer(node,0);
    uintptr_t provider=read_pointer((const void *)table,0x28);
    const float *position=((FPDinoPositionProvider)provider)(node,frame,context,argument);
    static atomic_uint samples,entered;
    static _Atomic uintptr_t reported[64];
    if(!atomic_exchange(&entered,1)){
        char line[150];
        snprintf(line,sizeof(line),"DINOSAUR POSITION PROVIDER entered method=%llx table=%llx\r\n",
                 (unsigned long long)(provider-guest_context_base),
                 (unsigned long long)(table-guest_context_base));
        startup_log_line(line);
    }
    if(!position||!atomic_load(&water_world_active)||atomic_load(&samples)>=24||
       !isfinite(position[0])||!isfinite(position[2]))return position;
    unsigned slot=(unsigned)((provider^(provider>>7)^(provider>>14))&63);
    if(!atomic_load(&reported[slot])){
        const FPSpanSnapshot *snapshot=cached_spans();
        for(unsigned i=0;i<snapshot->count;i++){
            const FPSpan *span=&snapshot->spans[i];
            if(fminf(hypotf(position[0]-span->ax,position[2]-span->az),
                     hypotf(position[0]-span->bx,position[2]-span->bz))>40.f)continue;
            uintptr_t empty=0;
            if(atomic_compare_exchange_strong(&reported[slot],&empty,provider)&&
               atomic_fetch_add(&samples,1)<24){
                char line[210];
                snprintf(line,sizeof(line),"DINOSAUR GOAL PROVIDER method=%llx table=%llx span=%u "
                         "value=%.2f,%.2f,%.2f\r\n",
                         (unsigned long long)(provider-guest_context_base),
                         (unsigned long long)(table-guest_context_base),i,
                         position[0],position[1],position[2]);
                startup_log_line(line);
            }
            break;
        }
    }
    return position;
}

typedef struct {
    uint64_t actor;
    unsigned world,generation;
    DWORD tick;
    FPDinosaurBankExit goal,bank;
    unsigned span,entry;
} FPDinoAcceptedGoal;
static FPDinoAcceptedGoal dino_accepted_goals[256];
static SRWLOCK dino_accepted_goal_lock=SRWLOCK_INIT;
static FPDinoAcceptedGoal dino_bridge_approved_goals[256];
static unsigned dino_bridge_approval_reports[256];

static _Thread_local unsigned dino_dispatch_gate_result;
static unsigned char (*stock_dino_dispatch_gate)(void *,uint64_t);

static unsigned char dino_observe_dispatch_gate(void *dispatcher,uint64_t actor){
    unsigned char result=stock_dino_dispatch_gate(dispatcher,actor);
    dino_dispatch_gate_result=(unsigned)result+1;
    return result;
}

enum {FP_DINO_APPROVAL_QUEUED,FP_DINO_APPROVAL_CONSUMED,FP_DINO_APPROVAL_WORKER};
static void dino_observe_approved_movement(uint64_t actor,FPDinosaurBankExit goal,unsigned stage){
    if(!actor||!atomic_load(&water_world_active)||!isfinite(goal.x)||!isfinite(goal.y)||!isfinite(goal.z))return;
    const unsigned slot=(actor^(actor>>32))&255;
    FPDinoAcceptedGoal approved={0};
    int match=0;
    AcquireSRWLockExclusive(&dino_accepted_goal_lock);
    FPDinoAcceptedGoal entry=dino_bridge_approved_goals[slot];
    if(entry.actor==actor&&entry.world==atomic_load(&dino_route_stop_world)&&
       entry.generation==atomic_load(&span_generation)&&GetTickCount()-entry.tick<=15000){
        match=dinosaur_same_position(goal,entry.goal,.5f);
        unsigned bit=1u<<(stage*2+(unsigned)match);
        if(!(dino_bridge_approval_reports[slot]&bit)){
            dino_bridge_approval_reports[slot]|=bit;
            approved=entry;
        }
    }
    ReleaseSRWLockExclusive(&dino_accepted_goal_lock);
    if(!approved.actor)return;
    const char *stages[]={"queued","consumed","worker"};
    char line[240];
    snprintf(line,sizeof(line),"DINOSAUR BRIDGE HANDOFF actor=%llx stage=%s match=%u goal=%.2f,%.2f,%.2f approved=%.2f,%.2f,%.2f\r\n",
             (unsigned long long)actor,stages[stage],(unsigned)match,goal.x,goal.y,goal.z,
             approved.goal.x,approved.goal.y,approved.goal.z);
    startup_log_line(line);
}

static void dino_match_accepted_goal(uint64_t actor,FPDinosaurBankExit goal,const char *stage){
    static atomic_uint samples;
    if(!actor||atomic_load(&samples)>=24)return;
    AcquireSRWLockShared(&dino_accepted_goal_lock);
    FPDinoAcceptedGoal accepted=dino_accepted_goals[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dino_accepted_goal_lock);
    if(accepted.actor!=actor||accepted.world!=atomic_load(&dino_route_stop_world)||
       accepted.generation!=atomic_load(&span_generation)||GetTickCount()-accepted.tick>5000||
       !dinosaur_same_position(goal,accepted.goal,.5f))return;
    if(atomic_fetch_add(&samples,1)>=24)return;
    char line[185];
    snprintf(line,sizeof(line),"DINOSAUR ACCEPTED GOAL %s actor=%llx goal=%.2f,%.2f,%.2f\r\n",
             stage,(unsigned long long)actor,goal.x,goal.y,goal.z);
    startup_log_line(line);
}

static atomic_uint_fast64_t dino_crossing_actor;
static atomic_uint_fast64_t dino_preparing_crossing_actor;

static _Thread_local const void *dino_transform_action;
static _Thread_local const void *dino_transform_frame;

static uintptr_t dino_observe_transform_action(void *node,const void *frame,const void *context){
    typedef uintptr_t (*TransformAction)(void *,const void *,const void *);
    const void *old_node=dino_transform_action,*old_frame=dino_transform_frame;
    dino_transform_action=node;
    dino_transform_frame=frame;
    uintptr_t result=((TransformAction)(guest_context_base+wb_refs[99]))(node,frame,context);
    dino_transform_action=old_node;
    dino_transform_frame=old_frame;
    return result;
}
