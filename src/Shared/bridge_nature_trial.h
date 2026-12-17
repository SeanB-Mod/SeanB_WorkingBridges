/* FP48: remove only the observed bitmap seed from guest/source accumulators.
   Current-call native inputs are owned by the audited classifier. No saved
   world/bitmap pointers, VirtualQuery, allocation or engine calls in this path.
   This is footprint-scoped, not a per-object vertical-clearance test. */
static const unsigned *nature_shift_address;
static _Atomic unsigned nature_world_epoch;
static volatile LONG nature_first_allowed;
typedef struct {const void *frame;unsigned generation,epoch,permit;} FPNatureDecision;
static _Thread_local FPNatureDecision nature_decision;
static _Thread_local unsigned vehicle_nature_seed_pending;
static void nature_reset_world(void){atomic_fetch_add(&nature_world_epoch,1);InterlockedExchange(&nature_first_allowed,0);}
static unsigned nature_raw_hits(const void *frame,const void *grid){
    if(!nature_shift_address||*nature_shift_address!=6||!grid||(uintptr_t)grid<65536)return UINT32_MAX;
    if(read_u32(grid,0x9f4)!=15)return UINT32_MAX;
    unsigned width=read_u32(grid,0x2f0),height=read_u32(grid,0x2f4);
    float step=read_float(grid,0x2ec),ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
    if(!width||!height||width>65536||height>65536||!isfinite(step)||fabsf(step-1)>.0001f||!isfinite(ox)||!isfinite(oz))return UINT32_MAX;
    float fx=floorf((read_float(frame,0x70)-ox)/step),fz=floorf((read_float(frame,0x74)-oz)/step);
    if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=width||fz>=height)return UINT32_MAX;
    unsigned x=(unsigned)fx,z=(unsigned)fz;uintptr_t vector=read_pointer(frame,0x668);
    if(vector<65536||read_pointer((void*)vector,0)!=4)return UINT32_MAX;
    uintptr_t entries=read_pointer((void*)vector,8);if(entries<65536||entries>UINTPTR_MAX-256)return UINT32_MAX;
    unsigned hits=0;
    for(unsigned i=0;i<4;i++){
        const void *d=(void*)(entries+i*64);unsigned stride=read_u32(d,0x1c);uintptr_t words=read_pointer(d,0x10);
        if(!stride||stride<(width+63u)/64u||stride>1048576||words<65536)return UINT32_MAX;
        size_t index=(size_t)z*stride+(x>>6);if(index>(UINTPTR_MAX-words)/8)return UINT32_MAX;
        if(read_pointer((void*)(words+index*8),0)&(1ull<<(x&63)))hits|=1u<<i;
    }
    return hits;
}
static unsigned prepare_nature_seed(const void *frame){
    nature_decision=(FPNatureDecision){0};vehicle_nature_seed_pending=0;
    if(!atomic_load(&water_world_active)||!frame||(uintptr_t)frame<65536)return 0;
    const FPSpanSnapshot *snapshot=cached_spans();if(!snapshot->count)return 0;
    float x=read_float(frame,0x70),z=read_float(frame,0x74),deck=0;int inside=0;
    if(!isfinite(x)||!isfinite(z))return 0;
    for(unsigned i=0;i<snapshot->count;i++)if(cached_span_height(snapshot,i,x,z,-1000000,&deck)){inside=1;break;}
    if(!inside)return 0;
    unsigned epoch=atomic_load(&nature_world_epoch),generation=snapshot->generation;
    const void *grid=(void*)read_pointer(frame,0x630);
    if(nature_raw_hits(frame,grid)!=4||!atomic_load(&water_world_active)||epoch!=atomic_load(&nature_world_epoch)||generation!=atomic_load(&span_generation))return 0;
    nature_decision=(FPNatureDecision){frame,generation,epoch,1};
    /* At the paired pre-object hook, RSP58 is the initial vehicle accumulator.
       Exclude ONLY the proven nature-layer seed, before any object contributes.
       Terrain datum must be at least3m below every supporting deck. */
    float floor,reference=read_float((const char*)frame-0x68,0);
    if(!FP_HYBRID_STOCK_GROUND&&vehicle_obstruction_floor(x,z,&floor)&&isfinite(reference)&&floor-reference>3.f)vehicle_nature_seed_pending=1;
    if(FP_PLACEMENT_DIAGNOSTICS&&InterlockedCompareExchange(&nature_first_allowed,1,0)==0){
        char line[256];snprintf(line,sizeof(line),"FP48 NATURE guest bitmap seed excluded x=%.3f z=%.3f deck=%.3f reference=%.3f hits=00000004; global bitmap unchanged; other initial class seeds retained\r\n",x,z,deck,read_float((char*)frame-0x68,0));log_line(line);
    }
    return 1;
}
static unsigned consume_nature_seed(const void *frame){
    FPNatureDecision d=nature_decision;nature_decision.permit=0;
    unsigned valid=d.permit&&d.frame==frame&&d.generation==atomic_load(&span_generation)&&d.epoch==atomic_load(&nature_world_epoch)&&atomic_load(&water_world_active);
    unsigned vehicle=vehicle_nature_seed_pending;vehicle_nature_seed_pending=0;
    if(valid&&vehicle){/* Native163B541 initialized this byte from the same bitmap BL. */
        unsigned char*seed=(unsigned char*)frame-0xa8;if(*seed==1)*seed=0;
    }
    return valid;
}
static PRUNTIME_FUNCTION nature_function_table;
static size_t emit_nature_relay_for_layout(unsigned char *out,uintptr_t fn,unsigned kind,int layout_162,unsigned *slow,unsigned *end){
    size_t n=0;
#define NEMIT(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define NDWORD(v) do{uint32_t w=(v);memcpy(out+n,&w,4);n+=4;}while(0)
    /* 1.6.2 places a short jump immediately after the second seed write.
       Adjust the native return to that jump's destination on either path. */
    if(layout_162&&kind)NEMIT(0x9c,0x48,0x83,0x44,0x24,0x08,0x0d,0x9d);
    NEMIT(0x84,0xdb,0x75,0);size_t branch=n-1;
    if(!kind&&layout_162)NEMIT(0x44,0x0f,0xb6,0xeb,0x49,0x39,0x14,0x24,0xc3);
    else if(!kind)NEMIT(0x0f,0xb6,0xf3,0x48,0x83,0x38,0,0xc3);
    else NEMIT(0x88,0x5c,0x24,0x4e,0xc3); /* Native RSP is relay-entry RSP+8. */
    *slow=(unsigned)n;out[branch]=(unsigned char)(n-branch-1);
    NEMIT(0x48,0x81,0xec,0xc8,0,0,0);
    NEMIT(0x48,0x89,0x44,0x24,0x20,0x48,0x89,0x4c,0x24,0x28,0x48,0x89,0x54,0x24,0x30);
    NEMIT(0x4c,0x89,0x44,0x24,0x38,0x4c,0x89,0x4c,0x24,0x40,0x4c,0x89,0x54,0x24,0x48,0x4c,0x89,0x5c,0x24,0x50);
    for(unsigned i=0;i<6;i++){NEMIT(0x0f,0x11,(unsigned char)(0x84+i*8),0x24);NDWORD(0x60+i*16);}
    NEMIT(0x48,0x89,0xe9,0x48,0xb8);memcpy(out+n,&fn,8);n+=8;NEMIT(0xff,0xd0);
    NEMIT(0x85,0xc0,0x74,0);size_t deny=n-1;
    if(!kind&&layout_162)NEMIT(0x45,0x31,0xed,0xc6,0x85,0x98,0x06,0,0,0);
    else if(!kind)NEMIT(0x31,0xf6,0xc6,0x85,0x98,0x06,0,0,0);
    else NEMIT(0xc6,0x84,0x24,0x16,0x01,0,0,0);
    NEMIT(0xeb,0);size_t done=n-1;out[deny]=(unsigned char)(n-deny-1);
    if(!kind&&layout_162)NEMIT(0x44,0x0f,0xb6,0xeb);
    else if(!kind)NEMIT(0x0f,0xb6,0xf3);
    else NEMIT(0x88,0x9c,0x24,0x16,0x01,0,0);
    out[done]=(unsigned char)(n-done-1);
    for(unsigned i=0;i<6;i++){NEMIT(0x0f,0x10,(unsigned char)(0x84+i*8),0x24);NDWORD(0x60+i*16);}
    NEMIT(0x48,0x8b,0x44,0x24,0x20,0x48,0x8b,0x4c,0x24,0x28,0x48,0x8b,0x54,0x24,0x30);
    NEMIT(0x4c,0x8b,0x44,0x24,0x38,0x4c,0x8b,0x4c,0x24,0x40,0x4c,0x8b,0x54,0x24,0x48,0x4c,0x8b,0x5c,0x24,0x50);
    NEMIT(0x48,0x81,0xc4,0xc8,0,0,0);*end=(unsigned)n;
    if(!kind&&layout_162)NEMIT(0x49,0x39,0x14,0x24);
    else if(!kind)NEMIT(0x48,0x83,0x38,0);
    NEMIT(0xc3);
#undef NEMIT
#undef NDWORD
    return n;
}
static int register_nature_unwind(unsigned char *page,unsigned a,unsigned ae,unsigned b,unsigned be){
    PRUNTIME_FUNCTION table=(PRUNTIME_FUNCTION)(void*)(page+3072);
    table[0]=(RUNTIME_FUNCTION){2048+a,2048+ae,3104};table[1]=(RUNTIME_FUNCTION){2560+b,2560+be,3104};
    const unsigned char info[]={1,7,2,0,7,1,25,0}; /* ALLOC_LARGE200, no nonvolatile saves. */
    memcpy(page+3104,info,sizeof(info));
    if(!RtlAddFunctionTable(table,2,(DWORD64)(uintptr_t)page))return 0;
    nature_function_table=table;return 1;
}
