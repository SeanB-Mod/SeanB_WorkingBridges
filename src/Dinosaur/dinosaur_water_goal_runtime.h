#include "dinosaur_water_goals.h"
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
static int dinosaur_goal_position(void *manager,uint64_t id,float position[3]);
#include "dinosaur_navigation_runtime.h"
#endif

typedef unsigned char (*FPDinosaurAction)(void *,const void *,const void *);
typedef unsigned *(*FPDinosaurGoalLookup)(void *,unsigned *,uint64_t);
typedef void (*FPDinosaurGoalLock)(void *);
typedef unsigned char (*FPDinosaurGoalType)(void *,uint64_t);

static FPDinosaurAction original_dinosaur_get_goals,original_dinosaur_water_check;
static FPDinosaurGoalLookup dinosaur_goal_lookup;
static FPDinosaurGoalLock dinosaur_goal_lock,dinosaur_goal_unlock;
static FPDinosaurAction original_dinosaur_goal_near;
static FPDinosaurGoalType dinosaur_goal_type;

static const FPSpanSnapshot *dinosaur_water_decks(uint64_t id){
    if(!id||!atomic_load(&water_world_active))return NULL;
    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact contact=dinosaur_contacts[(id^(id>>32))&255];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    if(contact.id!=id||GetTickCount()-contact.tick>400)return NULL;
    const FPSpanSnapshot *snapshot=cached_spans();
    if(contact.generation!=snapshot->generation||contact.span>=snapshot->count)return NULL;
    return snapshot;
}

#include "dinosaur_drink_action.h"

static int dinosaur_goal_position(void *manager,uint64_t id,float position[3]){
    char *owner=manager;
    unsigned row=UINT32_MAX;
    dinosaur_goal_lookup(owner+0x2c0,&row,id);
    if(row==UINT32_MAX)return 0;

    /* Get-Nearby-Goals reads the same cached goal-point transform under this lock. */
    dinosaur_goal_lock(owner+0x4d0);
    const float *transforms=*(const float *const *)(owner+0x428);
    if(transforms)memcpy(position,transforms+(size_t)row*8+4,3*sizeof(float));
    dinosaur_goal_unlock(owner+0x4d0);
    return transforms!=NULL;
}

static unsigned char dinosaur_get_nearby_goals(void *node,const void *frame,const void *context){
    unsigned char status=original_dinosaur_get_goals(node,frame,context);
    if(status!=1)return status;
    uint64_t id=*(const uint64_t *)((const char *)context+0x40);
    const FPSpanSnapshot *snapshot=dinosaur_water_decks(id);
    void *manager=*(void *const *)((const char *)node+0x108);
    if(!snapshot||!manager)return status;
    size_t removed;
    status=dinosaur_filter_water_query(snapshot->spans,snapshot->count,node,frame,status,
                                      dinosaur_goal_position,manager,&removed);
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    dino_trace_water_query(node,frame,status,id);
#endif
    static atomic_uint reports;
    if(removed&&atomic_load(&reports)<8&&atomic_fetch_add(&reports,1)<8){
        char line[120];
        snprintf(line,sizeof(line),"DINOSAUR WATER GOALS id=%llx removed=%zu result=%u\r\n",
                 (unsigned long long)id,removed,(unsigned)status);
        startup_log_line(line);
    }
    return status;
}

static unsigned char dinosaur_in_water_for_drinking(void *node,const void *frame,const void *context){
    const char *action=node;
    const unsigned char *use_drink_offset=*(const unsigned char *const *)(action+0x10);
    if(*(const void *const *)(action+0x20)){
        const unsigned char *data=*(const unsigned char *const *)frame;
        use_drink_offset=data+*(const unsigned *)(action+0x28);
    }
    if(use_drink_offset&&*use_drink_offset){
        uint64_t id=*(const uint64_t *)((const char *)context+0x40);
        if(dinosaur_water_decks(id)){
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
            dino_trace_stage(32,"drink-in-place-denied",id,2);
#endif
            return 2;
        }
    }
    return original_dinosaur_water_check(node,frame,context);
}

static unsigned char dinosaur_goal_near(void *node,const void *frame,const void *context){
    unsigned char status=original_dinosaur_goal_near(node,frame,context);
    if(status!=1)return status;
    uint64_t actor=*(const uint64_t *)((const char *)context+0x40);
    if(!dinosaur_water_decks(actor))return status;
    const char *action=node;
    const char *data=*(const char *const *)frame;
    if(!data)return status;
    const uint64_t *point=*(const void *const *)(action+0x28)?
        (const uint64_t *)(data+*(const unsigned *)(action+0x30)):
        *(const uint64_t *const *)(action+0x18);
    if(!point||!*point)return status;

    char *manager=*(char *const *)(action+0x10);
    if(!manager)return status;
    unsigned row=UINT32_MAX;
    dinosaur_goal_lookup(manager+0x2c0,&row,*point);
    if(row==UINT32_MAX)return status;
    dinosaur_goal_lock(manager+0x4d0);
    const uint64_t *owners=*(const uint64_t *const *)(manager+0x418);
    uint64_t owner=owners?owners[row]:0;
    void *types=*(void *const *)(manager+0x538);
    dinosaur_goal_unlock(manager+0x4d0);
    if(!owner||!types)return status;
    unsigned char type=dinosaur_goal_type(types,owner);
    /* Water and WaterShallow. Failed proximity leaves stock locomotion running. */
    if(type==9||type==10){
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
        dino_trace_stage(128,"water-arrival-denied",actor,*point);
#endif
        return 2;
    }
    return status;
}

static int dinosaur_water_goal_layout(const unsigned char *base){
    const unsigned goal_methods[]={wb_refs[88],wb_refs[31],wb_refs[89],wb_refs[1],wb_refs[0]};
    const unsigned water_methods[]={wb_refs[72],wb_refs[0],wb_refs[75],wb_refs[1],wb_refs[0]};
    const uintptr_t *goal_table=(const uintptr_t *)(base+wb_refs[367]);
    const uintptr_t *water_table=(const uintptr_t *)(base+wb_refs[372]);
    const uintptr_t *near_table=(const uintptr_t *)(base+wb_refs[378]);
    if(near_table[0]!=(uintptr_t)base+wb_refs[73]||
       near_table[1]!=(uintptr_t)base+wb_refs[0]||
       near_table[2]!=(uintptr_t)base+wb_refs[87])return 0;
    if(!dinosaur_run_layout((uintptr_t)base))return 0;
    for(unsigned i=0;i<sizeof(goal_methods)/sizeof(goal_methods[0]);i++){
        if(goal_table[i]!=(uintptr_t)base+goal_methods[i]||
           water_table[i]!=(uintptr_t)base+water_methods[i])return 0;
    }
    static const unsigned char wb_goal_lookup_bytes[3][30]={{77,139,165,8,1,0,0,72,141,149,0,1,0,0,76,139,7,73,141,140,36,192,2,0,0,232,18,231,137,255},{77,139,165,8,1,0,0,72,141,149,0,1,0,0,76,139,7,73,141,140,36,192,2,0,0,232,242,227,137,255},{77,139,165,8,1,0,0,72,141,149,0,1,0,0,76,139,7,73,141,140,36,192,2,0,0,232,98,233,137,255}};
#define goal_lookup_bytes (wb_goal_lookup_bytes[wb_version])

    static const unsigned char wb_goal_pose_bytes[3][55]={{73,141,140,36,208,4,0,0,232,72,81,151,255,73,139,132,36,40,4,0,0,73,141,140,36,208,4,0,0,65,139,214,72,193,226,5,15,16,4,2,15,16,116,2,16,15,41,68,36,112,232,238,81,151,255},{73,141,140,36,208,4,0,0,232,232,79,151,255,73,139,132,36,40,4,0,0,73,141,140,36,208,4,0,0,65,139,214,72,193,226,5,15,16,4,2,15,16,116,2,16,15,41,68,36,112,232,142,80,151,255},{73,141,140,36,208,4,0,0,232,152,83,151,255,73,139,132,36,40,4,0,0,73,141,140,36,208,4,0,0,65,139,214,72,193,226,5,15,16,4,2,15,16,116,2,16,15,41,68,36,112,232,62,84,151,255}};
#define goal_pose_bytes (wb_goal_pose_bytes[wb_version])

    return !memcmp(base+wb_refs[90],goal_lookup_bytes,sizeof(goal_lookup_bytes))&&
           !memcmp(base+wb_refs[91],goal_pose_bytes,sizeof(goal_pose_bytes));
}

static void dinosaur_water_goal_bind(uintptr_t base){
    original_dinosaur_get_goals=(FPDinosaurAction)(base+wb_refs[89]);
    original_dinosaur_water_check=(FPDinosaurAction)(base+wb_refs[75]);
    original_dinosaur_goal_near=(FPDinosaurAction)(base+wb_refs[87]);
    dinosaur_goal_type=(FPDinosaurGoalType)(base+wb_refs[173]);
    dinosaur_goal_lookup=(FPDinosaurGoalLookup)(base+wb_refs[30]);
    dinosaur_goal_lock=(FPDinosaurGoalLock)(base+wb_refs[33]);
    dinosaur_goal_unlock=(FPDinosaurGoalLock)(base+wb_refs[34]);
    dinosaur_run_bind(base);
}
