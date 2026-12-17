#ifndef FP_WIDE_TRACE_ENABLED
#define FP_WIDE_TRACE_ENABLED 0
#endif

/* Allocate the two capture rings only for a diagnostic build. The optional
   legacy layout is used by offline binary comparisons with capture disabled. */
#ifndef FP_KEEP_WIDE_LAYOUT
#define FP_KEEP_WIDE_LAYOUT 0
#endif
enum FPWideStage {
    FP_WIDE_WALK, FP_WIDE_WRITE, FP_WIDE_ANIMATION, FP_WIDE_PHYSICS,
    FP_WIDE_DETACH, FP_WIDE_REACTION, FP_WIDE_COLLISION, FP_WIDE_VEHICLE,
    FP_WIDE_VEHICLE_TERRAIN, FP_WIDE_CLIP, FP_WIDE_TRANSFER_WRITE, FP_WIDE_BODY_WRITE,
    FP_WIDE_STAGE_COUNT
};
#define FP_WIDE_CAPACITY 262144u
#define FP_WIDE_RARE_CAPACITY 16384u
typedef struct {
    uint64_t sequence,tick,owner,actor,entity;
    uint32_t stage,world;
    float x,y,z,first,second;
    uint32_t detail;
} FPWideRecord;
_Static_assert(sizeof(FPWideRecord)==72,"capture reader layout");
#if FP_WIDE_TRACE_ENABLED || FP_KEEP_WIDE_LAYOUT
__declspec(dllexport) FPWideRecord fp_wide_records[FP_WIDE_CAPACITY];
__declspec(dllexport) uint64_t fp_wide_written;
__declspec(dllexport) _Atomic uint64_t fp_wide_seen[FP_WIDE_STAGE_COUNT];
__declspec(dllexport) _Atomic uint64_t fp_wide_contention[FP_WIDE_STAGE_COUNT];
__declspec(dllexport) FPWideRecord fp_wide_rare_records[FP_WIDE_RARE_CAPACITY];
__declspec(dllexport) uint64_t fp_wide_rare_written;
static SRWLOCK fp_wide_lock=SRWLOCK_INIT;
static SRWLOCK fp_wide_rare_lock=SRWLOCK_INIT;

static void fp_wide_record_entity(unsigned stage,uintptr_t owner,uint64_t actor,uint64_t entity,
                           float x,float y,float z,float first,float second,unsigned detail){
    if(!FP_WIDE_TRACE_ENABLED||!atomic_load(&water_world_active))return;
    atomic_fetch_add_explicit(&fp_wide_seen[stage],1,memory_order_relaxed);
    if(!isfinite(x)||!isfinite(z))return;
    const FPSpanSnapshot*sp=cached_spans();
    unsigned i=0;
    for(;i<sp->count;i++){
        const FPSpanBounds*b=&sp->bounds[i];
        if(x>=b->minx-16.f&&x<=b->maxx+16.f&&z>=b->minz-16.f&&z<=b->maxz+16.f)break;
    }
    if(i==sp->count)return;
    int rare=stage==FP_WIDE_TRANSFER_WRITE||stage==FP_WIDE_BODY_WRITE;
    SRWLOCK *lock=rare?&fp_wide_rare_lock:&fp_wide_lock;
    uint64_t *written=rare?&fp_wide_rare_written:&fp_wide_written;
    FPWideRecord *records=rare?fp_wide_rare_records:fp_wide_records;
    unsigned capacity=rare?FP_WIDE_RARE_CAPACITY:FP_WIDE_CAPACITY;
    if(!TryAcquireSRWLockExclusive(lock)){
        atomic_fetch_add_explicit(&fp_wide_contention[stage],1,memory_order_relaxed);
        return;
    }
    uint64_t seq=*written+1;
    records[(seq-1)%capacity]=(FPWideRecord){
        seq,GetTickCount64(),owner,actor,entity,stage,atomic_load(&guest_graph_world),
        x,y,z,first,second,detail
    };
    *written=seq;
    ReleaseSRWLockExclusive(lock);
}

#else
/* Preserve argument evaluation and type checking at the existing call sites. */
static inline void fp_wide_record_entity(unsigned stage,uintptr_t owner,uint64_t actor,uint64_t entity,
                           float x,float y,float z,float first,float second,unsigned detail){
    (void)stage; (void)owner; (void)actor; (void)entity;
    (void)x; (void)y; (void)z; (void)first; (void)second; (void)detail;
}
#endif

static void fp_wide_record(unsigned stage,uintptr_t owner,uint64_t actor,
                           float x,float y,float z,float first,float second,unsigned detail){
    fp_wide_record_entity(stage,owner,actor,0,x,y,z,first,second,detail);
}
