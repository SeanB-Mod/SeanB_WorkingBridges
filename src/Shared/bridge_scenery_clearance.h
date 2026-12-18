/* FP51: suppression of individual scenery contributions inside recorded bridge paths.
   User requests scenery at walking height to be ignored as well as below deck.
   All pointers are current inputs owned by the guarded native object loop.
   Cached bounds are WORLD bounds; object collision/flags are never changed. */
typedef struct {const void *frame;uintptr_t index;unsigned generation,epoch,permit;} FPSceneryDecision;
static _Thread_local FPSceneryDecision scenery_decision;
static _Thread_local unsigned vehicle_scenery_pending;
static _Thread_local unsigned char vehicle_scenery_prior;
static volatile LONG scenery_first_eligible,scenery_first_source,scenery_first_deck;
static unsigned prepare_scenery_block(const void *frame,const void *list,uintptr_t index,uint64_t flags,unsigned predicate){
    scenery_decision=(FPSceneryDecision){0};vehicle_scenery_pending=0;
    if(!atomic_load(&water_world_active)||!frame||(uintptr_t)frame<65536)return 0;
    const FPSpanSnapshot *snapshot=cached_spans();if(!snapshot->count)return 0;
    float x=read_float(frame,0x70),z=read_float(frame,0x74),deck=-1000000;int inside=0;
    if(!isfinite(x)||!isfinite(z))return 0;
    inside=cached_max_deck(snapshot,x,z,&deck);
    if(!inside)return 0;
    /* This guest branch is reached only for native scenery bit1. Never turn
       a path/foundation support shape into a non-obstructing scenery item. */
    if(!(flags&2)||(flags&1)||!list||(uintptr_t)list<65536)return 0;
    uintptr_t count=read_pointer(list,0),entries=read_pointer(list,8);
    if(!count||count>4096||index>=count||entries<65536||index>(UINTPTR_MAX-entries)/32)return 0;
    const void *entry=(void*)(entries+index*32);
    if(read_pointer(entry,0x18)!=flags)return 0;
    uintptr_t wrapper=read_pointer(entry,8);if(wrapper<65536)return 0;
    unsigned char ready;memcpy(&ready,(void*)wrapper,1);if(ready!=1)return 0;
    float bounds[8];memcpy(bounds,(void*)(wrapper+0x10),sizeof(bounds));
    for(unsigned i=0;i<3;i++)if(!isfinite(bounds[i])||!isfinite(bounds[i+4])||bounds[i]>bounds[i+4])return 0;
    unsigned generation=snapshot->generation,epoch=atomic_load(&nature_world_epoch);
    if(!atomic_load(&water_world_active)||generation!=atomic_load(&span_generation))return 0;
    scenery_decision=(FPSceneryDecision){frame,index,generation,epoch,1};
    if(!FP_HYBRID_STOCK_GROUND&&vehicle_scenery_clear(x,z,bounds)){
        vehicle_scenery_pending=1;vehicle_scenery_prior=*((const unsigned char*)frame-0xa8);
    }
    if(FP_PLACEMENT_DIAGNOSTICS&&InterlockedCompareExchange(&scenery_first_eligible,1,0)==0){
        unsigned char prior;memcpy(&prior,(const char*)frame+0x698,1);char line[384];
        unsigned hits=nature_raw_hits(frame,(void*)read_pointer(frame,0x630));
        snprintf(line,sizeof(line),"FP51 SCENERY bridge eligible x=%.3f z=%.3f top=%.3f deck=%.3f flags=%016llx generic-predicate=%u prior-generic=%u bitmap-hits=%08x; object collision unchanged\r\n",x,z,bounds[5],deck,(unsigned long long)flags,predicate&255,prior,hits);log_line(line);
    }
    if(FP_PLACEMENT_DIAGNOSTICS&&bounds[5]>=deck&&InterlockedCompareExchange(&scenery_first_deck,1,0)==0){
        char line[256];snprintf(line,sizeof(line),"FP51 SCENERY deck-reaching eligible x=%.3f z=%.3f top=%.3f deck=%.3f flags=%016llx; bridge scenery height restriction removed\r\n",x,z,bounds[5],deck,(unsigned long long)flags);log_line(line);
    }
    return 1;
}
static unsigned consume_scenery_block(const void *frame,uintptr_t index,unsigned predicate){
    FPSceneryDecision d=scenery_decision;scenery_decision.permit=0;
    unsigned permit=d.permit&&d.frame==frame&&d.index==index&&d.generation==atomic_load(&span_generation)&&d.epoch==atomic_load(&nature_world_epoch)&&atomic_load(&water_world_active);
    if(FP_PLACEMENT_DIAGNOSTICS&&permit&&(predicate&255)&&InterlockedCompareExchange(&scenery_first_source,1,0)==0)
        log_line("FP51 SCENERY source contribution excluded inside recorded bridge; other guest blocks retained\r\n");
    unsigned vehicle=vehicle_scenery_pending;vehicle_scenery_pending=0;
    /* BC7F precedes BC9A's vehicle OR; BCA6 follows it with no intervening
       vehicle write. Restore only this object's contribution, retaining prior
       blockers. Paired frame/index/generation/epoch guards are shared. */
    if(permit&&vehicle)*((unsigned char*)frame-0xa8)=vehicle_scenery_prior;
    return permit;
}
static PRUNTIME_FUNCTION scenery_function_table;
static size_t emit_scenery_relay(unsigned char *out,uintptr_t fn,unsigned kind,unsigned *end){
    size_t n=0;
#define SEMIT(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define SDWORD(v) do{uint32_t w=(v);memcpy(out+n,&w,4);n+=4;}while(0)
    SEMIT(0x48,0x81,0xec,0xc8,0,0,0);
    SEMIT(0x48,0x89,0x44,0x24,0x28,0x48,0x89,0x4c,0x24,0x30,0x48,0x89,0x54,0x24,0x38);
    SEMIT(0x4c,0x89,0x44,0x24,0x40,0x4c,0x89,0x4c,0x24,0x48,0x4c,0x89,0x54,0x24,0x50,0x4c,0x89,0x5c,0x24,0x58);
    for(unsigned i=0;i<6;i++){SEMIT(0x0f,0x11,(unsigned char)(0x84+i*8),0x24);SDWORD(0x60+i*16);}
    SEMIT(0x48,0x89,0xe9);
    if(!kind){
        SEMIT(0x4c,0x89,0xe2,0x4d,0x89,0xf0,0x49,0x89,0xd9);
        SEMIT(0x0f,0xb6,0x44,0x24,0x28,0x48,0x89,0x44,0x24,0x20);
     }else {
        /* Hook starts at AND AL,1, before the OR. MOV at B50C remains native. */
        SEMIT(0x4c,0x89,0xf2,0x44,0x0f,0xb6,0x44,0x24,0x28,0x41,0x83,0xe0,0x01);
    }
    SEMIT(0x48,0xb8);memcpy(out+n,&fn,8);n+=8;SEMIT(0xff,0xd0,0x85,0xc0,0x75,0);size_t skip=n-1;
    SEMIT(0x8a,0x44,0x24,0x28);
    if(!kind)SEMIT(0x08,0x85,0x98,0x06,0,0);
    else SEMIT(0x24,0x01,0x08,0x84,0x24,0x16,0x01,0,0);
    out[skip]=(unsigned char)(n-skip-1);
    for(unsigned i=0;i<6;i++){SEMIT(0x0f,0x10,(unsigned char)(0x84+i*8),0x24);SDWORD(0x60+i*16);}
    SEMIT(0x48,0x8b,0x44,0x24,0x28,0x48,0x8b,0x4c,0x24,0x30,0x48,0x8b,0x54,0x24,0x38);
    SEMIT(0x4c,0x8b,0x44,0x24,0x40,0x4c,0x8b,0x4c,0x24,0x48,0x4c,0x8b,0x54,0x24,0x50,0x4c,0x8b,0x5c,0x24,0x58);
    SEMIT(0x48,0x81,0xc4,0xc8,0,0,0);*end=(unsigned)n;
    if(kind)SEMIT(0x24,0x01); /* Restore original AND AL,1 result. Native MOV follows. */
    SEMIT(0xc3);
#undef SEMIT
#undef SDWORD
    return n;
}
static int register_scenery_unwind(unsigned char *page,unsigned ae,unsigned be){
    PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+5120);
    t[0]=(RUNTIME_FUNCTION){4096,4096+ae,5152};t[1]=(RUNTIME_FUNCTION){4608,4608+be,5152};
    const unsigned char info[]={1,7,2,0,7,1,25,0};memcpy(page+5152,info,sizeof(info));
    if(!RtlAddFunctionTable(t,2,(DWORD64)(uintptr_t)page))return 0;scenery_function_table=t;return 1;
}
