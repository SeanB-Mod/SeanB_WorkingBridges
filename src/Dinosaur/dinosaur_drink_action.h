/* Run-MotionGraph-Action has four lifecycle methods. A blocked drink never
   enters the stock run, so later callbacks must also bypass the stock state. */
typedef void (*FPDinosaurRunStart)(void *,const void *,const void *);
typedef void (*FPDinosaurRunFinish)(void *,const void *,const void *);

static FPDinosaurRunStart stock_dinosaur_run_start;
static FPDinosaurAction stock_dinosaur_run_tick,stock_dinosaur_run_abort;
static FPDinosaurRunFinish stock_dinosaur_run_finish;

typedef struct FPBlockedDrink {
    const void *node,*state;
    struct FPBlockedDrink *next;
} FPBlockedDrink;

static SRWLOCK blocked_drinks_lock=SRWLOCK_INIT;
static FPBlockedDrink *blocked_drinks;
static atomic_uint blocked_drink_count;

static const void *dinosaur_run_state(const void *node,const void *frame){
    return *(const char *const *)frame+*(const unsigned *)((const char *)node+0x10);
}

static int dinosaur_run_blocked(const void *node,const void *frame,int remove){
    if(!atomic_load(&blocked_drink_count))return 0;
    const void *state=dinosaur_run_state(node,frame);
    AcquireSRWLockExclusive(&blocked_drinks_lock);
    FPBlockedDrink **entry=&blocked_drinks;
    while(*entry&&((*entry)->node!=node||(*entry)->state!=state))entry=&(*entry)->next;
    FPBlockedDrink *match=*entry;
    int blocked=match!=NULL;
    if(match&&remove){
        *entry=match->next;
        atomic_fetch_sub(&blocked_drink_count,1);
        HeapFree(GetProcessHeap(),0,match);
    }
    ReleaseSRWLockExclusive(&blocked_drinks_lock);
    return blocked;
}

static void dinosaur_drink_reset(void){
    AcquireSRWLockExclusive(&blocked_drinks_lock);
    while(blocked_drinks){
        FPBlockedDrink *entry=blocked_drinks;
        blocked_drinks=entry->next;
        HeapFree(GetProcessHeap(),0,entry);
    }
    atomic_store(&blocked_drink_count,0);
    ReleaseSRWLockExclusive(&blocked_drinks_lock);
}

static uint64_t dinosaur_run_drink_actor(const char *node,const void *frame,const char *context){
    const char *data=*(const char *const *)frame;
    const unsigned char *action=*(const void *const *)(node+0x28)?
        (const unsigned char *)(data+*(const unsigned *)(node+0x30)):
        *(const unsigned char *const *)(node+0x18);
    if(!action||*action!=5)return 0;
    if(*(const void *const *)(node+0x128))
        return *(const uint64_t *)(data+*(const unsigned *)(node+0x130));
    if(*(const void *const *)(node+0x120))
        return **(const uint64_t *const *)(node+0x118);
    return *(const uint64_t *)(context+0x40);
}

static void dinosaur_run_start(void *node,const void *frame,const void *context){
    dinosaur_run_blocked(node,frame,1);
    uint64_t actor=dinosaur_run_drink_actor(node,frame,context);
    if(dinosaur_water_decks(actor)){
        FPBlockedDrink *entry=HeapAlloc(GetProcessHeap(),0,sizeof(*entry));
        if(entry){
            entry->node=node;
            entry->state=dinosaur_run_state(node,frame);
            AcquireSRWLockExclusive(&blocked_drinks_lock);
            entry->next=blocked_drinks;
            blocked_drinks=entry;
            atomic_fetch_add(&blocked_drink_count,1);
            ReleaseSRWLockExclusive(&blocked_drinks_lock);
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
            dino_trace_stage(256,"direct-drink-denied",actor,0);
#endif
            return;
        }
    }
    stock_dinosaur_run_start(node,frame,context);
}

static _Thread_local unsigned dinosaur_drink_aborting;

static unsigned char dinosaur_run_tick(void *node,const void *frame,const void *context){
    if(dinosaur_run_blocked(node,frame,0))return 2;
    /* The native abort marks the action, then re-enters Tick through its
       vtable. Let that invocation run the stock cancellation path. */
    if(!dinosaur_drink_aborting&&dinosaur_water_decks(dinosaur_run_drink_actor(node,frame,context))){
        dinosaur_drink_aborting=1;
        unsigned char status=stock_dinosaur_run_abort(node,frame,context);
        dinosaur_drink_aborting=0;
        return status;
    }
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    if(!dinosaur_drink_aborting&&readable(node,0x130)&&readable(context,0x48)&&
       !read_pointer(node,0x120)&&!read_pointer(node,0x128)){
        const float delta=read_float(context,0x3c);
        if(isfinite(delta)&&delta>0.f)
            dino_extend_crossing_timeout(read_pointer(context,0x40),node,frame,delta,1);
    }
#endif
    return stock_dinosaur_run_tick(node,frame,context);
}

static unsigned char dinosaur_run_abort(void *node,const void *frame,const void *context){
    if(dinosaur_run_blocked(node,frame,0))return 2;
    unsigned previous=dinosaur_drink_aborting;
    dinosaur_drink_aborting=1;
    unsigned char status=stock_dinosaur_run_abort(node,frame,context);
    dinosaur_drink_aborting=previous;
    return status;
}

static void dinosaur_run_finish(void *node,const void *frame,const void *context){
    if(!dinosaur_run_blocked(node,frame,1))stock_dinosaur_run_finish(node,frame,context);
}

static int dinosaur_run_layout(uintptr_t base){
    const uintptr_t *table=(const uintptr_t *)(base+wb_refs[360]);
    return table[0]==base+wb_refs[76]&&table[1]==base+wb_refs[77]&&table[2]==base+wb_refs[78]&&
           table[3]==base+wb_refs[79]&&table[4]==base+wb_refs[80];
}

static void dinosaur_run_bind(uintptr_t base){
    stock_dinosaur_run_start=(FPDinosaurRunStart)(base+wb_refs[77]);
    stock_dinosaur_run_tick=(FPDinosaurAction)(base+wb_refs[78]);
    stock_dinosaur_run_abort=(FPDinosaurAction)(base+wb_refs[79]);
    stock_dinosaur_run_finish=(FPDinosaurRunFinish)(base+wb_refs[80]);
}
