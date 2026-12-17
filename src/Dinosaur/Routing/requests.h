/* Record the original reachability request before native destination replacement. */
/* Capture the stock request before the crossing gates. Cap each outcome so
   a quiet park and a crowded park produce equally small captures. */
enum { FP_DINO_CROSSING_OBSERVATIONS=10 };
static atomic_uint dino_crossing_observations[FP_DINO_CROSSING_OBSERVATIONS];
static void dino_crossing_observe(unsigned outcome,uint64_t actor,FPDinosaurBankExit from,
                                 FPDinosaurBankExit goal,unsigned revision,size_t waypoints){
    const FPSpanSnapshot *snapshot=cached_spans();
    if(atomic_load(&dino_crossing_observations[outcome])>=3||
       !isfinite(from.x)||!isfinite(from.z))return;
    for(unsigned i=0;i<snapshot->count;i++){
        const FPSpan *span=&snapshot->spans[i];
        float distance_a=hypotf(from.x-span->ax,from.z-span->az);
        float distance_b=hypotf(from.x-span->bx,from.z-span->bz);
        if(fminf(distance_a,distance_b)>span->half_width+18.f)continue;
        if(atomic_fetch_add(&dino_crossing_observations[outcome],1)>=3)return;
        static const char *const names[]={"request","world","move","publisher",
                                        "pose","endpoints","busy","stock","publisher-owner","publisher-grid"};
        char line[300];
        snprintf(line,sizeof(line),"DINOSAUR CROSSING CHECK %s actor=%llx span=%u end=%c "
                 "from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f waypoints=%zu move_revision=%u span_revision=%u\r\n",
                 names[outcome],(unsigned long long)actor,i,distance_a<=distance_b?'A':'B',
                 from.x,from.y,from.z,goal.x,goal.y,goal.z,waypoints,revision,snapshot->generation);
        startup_log_line(line);
        return;
    }
}

static FPDinoActionTick stock_dino_reach_tick;
static _Thread_local uint64_t dino_reach_actor;
static uintptr_t dino_reach_profile_lookup;
typedef struct {
    uint64_t actor;
    uintptr_t grid;
    unsigned world,profile,mode,option,queued;
} FPDinoReachProfile;
static SRWLOCK dino_reach_profile_lock=SRWLOCK_INIT;
static FPDinoReachProfile dino_reach_profiles[256];
static void (*stock_dino_reach_start)(void *,const void *,const void *);

static void dino_clear_reach_wait(uint64_t actor,const void *node);

static void dino_observe_reach_start(void *node,const void *frame,const void *context){
    uint64_t previous_actor=dino_reach_actor;
    dino_reach_actor=readable(context,0x48)?read_pointer(context,0x40):0;
    dino_clear_reach_wait(dino_reach_actor,node);
    stock_dino_reach_start(node,frame,context);
    dino_reach_actor=previous_actor;
}

static uint32_t *dino_observe_reach_submit(void *profiles,uint32_t *index,const void *entity){
    typedef uint32_t *(*ProfileIndex)(void *,uint32_t *,const void *);
    ProfileIndex lookup=(ProfileIndex)dino_reach_profile_lookup;
    uint32_t *result=lookup(profiles,index,entity);
    uintptr_t navigation=(uintptr_t)profiles-0x2f0;
    if(dino_reach_actor&&atomic_load(&water_world_active)&&readable(index,sizeof(*index))){
        uint32_t slot=read_u32(index,0);
        uintptr_t table=read_pointer((void *)navigation,0x440);
        uintptr_t grid=read_pointer((void *)navigation,0x2c8);
        if(slot!=UINT32_MAX&&table&&slot<=UINTPTR_MAX-table&&readable((void *)(table+slot),1)){
            uint64_t actor=dino_reach_actor;
            AcquireSRWLockExclusive(&dino_reach_profile_lock);
            dino_reach_profiles[(actor^(actor>>32))&255]=(FPDinoReachProfile){
                actor,grid,atomic_load(&dino_route_stop_world),*(const unsigned char *)(table+slot)};
            ReleaseSRWLockExclusive(&dino_reach_profile_lock);
        }
    }
    return result;
}

static uintptr_t stock_dino_reach_queue_lock;

static void dino_record_final_request(const FPGNativeRequest *request,void *grid,unsigned queued){
    uint64_t actor=dino_reach_actor;
    if(!actor||!atomic_load(&water_world_active)||!readable(request,sizeof(*request)))return;
    unsigned world=atomic_load(&dino_route_stop_world);
    AcquireSRWLockExclusive(&dino_reach_profile_lock);
    FPDinoReachProfile *profile=&dino_reach_profiles[(actor^(actor>>32))&255];
    if(!grid&&profile->actor==actor&&profile->world==world)grid=(void *)profile->grid;
    *profile=(FPDinoReachProfile){
        actor,(uintptr_t)grid,world,request->profile,request->mode,request->option,queued};
    ReleaseSRWLockExclusive(&dino_reach_profile_lock);
}

static void dino_observe_inline_request(void *lock,unsigned char mode,void *owner,
                                        const FPGNativeRequest *request){
    dino_record_final_request(request,NULL,1);
    ((void (*)(void *,unsigned char,void *))stock_dino_reach_queue_lock)(lock,mode,owner);
}

static uint64_t *dino_observe_direct_request(void *grid,uint64_t *handle,const FPGNativeRequest *request){
    dino_record_final_request(request,grid,2);
    return stock_dino_full_query(grid,handle,request);
}
