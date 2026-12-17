/* FP44: shared guest high-bit gate, scoped to recorded bridge cells only.
   World-grid/source flags and all other channel predicates remain untouched. */
static _Atomic uintptr_t bridge_water_grid;
static PRUNTIME_FUNCTION water_edge_function_table;
/* The cached geometry is copied under a nonblocking lock. Edge callbacks never
   dereference a saved WorldGrid pointer. Validation only occurs in a live slope
   callback, within a recorded span, at most once/second across all workers. */
static SRWLOCK water_grid_lock=SRWLOCK_INIT;
static _Atomic DWORD water_grid_due;
static _Atomic unsigned water_world_active;
static unsigned water_grid_validations,water_world_epoch;
static FPSurveyGrid water_grid_geometry;
static uintptr_t water_grid_staging,water_grid_records;
#ifdef FP_DINO_REGION_DECK
#include "../Dinosaur/dino_region_deck.h"
static atomic_uint dino_deck_slopes,dino_deck_depths;
static void dino_live_region_counts(void *world,const FPSpanSnapshot *sp,unsigned revision,unsigned profile){
    static atomic_uint samples;
    FPSurveyGrid g;
    if(profile>5||!survey_grid(world,&g)||atomic_fetch_add(&samples,1)>=12)return;
    for(unsigned n=0;n<sp->count&&n<32;n++){
        const FPSpan *p=&sp->spans[n];
        float dx=p->bx-p->ax,dz=p->bz-p->az,length=hypotf(dx,dz);
        if(!isfinite(length)||length<1||length>2048)continue;
        unsigned missing[3]={0},wet[3]={0},total[3]={0},all=0;
        unsigned steps=(unsigned)ceilf(length/g.step);
        for(unsigned t=0;t<=steps;t++){
            float u=(float)t/steps;
            float fx=floorf((p->ax+u*dx-g.ox)/g.step),fz=floorf((p->az+u*dz-g.oz)/g.step);
            if(!(fx>=0&&fz>=0&&fx<g.nx*16&&fz<g.nz*16))continue;
            unsigned x=(unsigned)fx,z=(unsigned)fz,b=u<.2f?0:u>.8f?2:1;
            size_t cell=((size_t)(z>>4)*g.nx+(x>>4))*256+(z&15)*16+(x&15);
            if(cell>(UINTPTR_MAX-g.flags)/4||!readable((void*)(g.flags+4*cell),4))continue;
            unsigned flags=read_u32((void*)(g.flags+4*cell),0);
            total[b]++;missing[b]+=!(flags&(0x20u<<(profile%3)));
            wet[b]+=!(flags&0x10000000u);
            all+=((flags&0x100000e0u)!=0x100000e0u);
        }
        if(revision!=read_u32(world,0x824))return;
        char line[360];
        snprintf(line,sizeof(line),"DINOSAUR LIVE REGION grid=%llx revision=%u generation=%u profile=%u span=%u centreSamples/sizeMissing/depthMissing A=%u/%u/%u mid=%u/%u/%u B=%u/%u/%u anyMissing=%u slopeChanges=%u depthChanges=%u\r\n",
            (unsigned long long)(uintptr_t)world,revision,sp->generation,profile,n,
            total[0],missing[0],wet[0],total[1],missing[1],wet[1],total[2],missing[2],wet[2],
            all,atomic_load(&dino_deck_slopes),atomic_load(&dino_deck_depths));
        startup_log_line(line);
    }
}
#endif
#define FP_WATER_TILE_CAP 512
typedef struct {uintptr_t handle;unsigned tile;} WaterTile;
static WaterTile water_tiles[FP_WATER_TILE_CAP];static unsigned water_tile_count;
static uintptr_t water_grid_owner;static unsigned water_record_count;
typedef struct {unsigned valid,tile,epoch;uintptr_t owner,records,raw3,raw5;unsigned audit_reason;} RegionalContext;
static _Thread_local RegionalContext regional_context;
static volatile LONG vehicle_seam_builds;
static int vehicle_seam_target(unsigned tile);
static _Thread_local unsigned region_build_count;
typedef struct {DWORD tick;unsigned profile,record_state,tile_state,slots;uint64_t occupied,bytes;uintptr_t owner;} WaterAudit;
static WaterAudit water_audit;
static volatile LONG audit_reasons,audit_status_seen,audit_status_count;
static void water_context_diagnostic(unsigned reason,uint32_t flags,unsigned a,unsigned b,void *record){
    if(!FP_PLACEMENT_DIAGNOSTICS)return;
    if(!TryAcquireSRWLockShared(&water_grid_lock))return;
    WaterAudit v=water_audit;unsigned count=water_tile_count,slots=water_record_count,epoch=water_world_epoch;
    uintptr_t owner=water_grid_owner,records=water_grid_records;
    WaterTile pairs[16];unsigned keep=count<16?count:16;memcpy(pairs,water_tiles,keep*sizeof(WaterTile));
    ReleaseSRWLockShared(&water_grid_lock);
    LONG bit=(LONG)(1u<<reason);if(InterlockedOr(&audit_reasons,bit)&bit)return;
    char line[700];
    snprintf(line,sizeof(line),"FP44 audit reason=%u flags=%08x local=%u,%u record=%llx caller-valid=%u caller-tile=%u caller-owner=%llx arg3=%llx arg5=%llx context-reason=%u thread-builds=%u caller-epoch=%u cache-epoch=%u cache-owner=%llx cache-records=%llx cache-slots=%u cache-tiles=%u validation-age=%lu profile=%u record-state=%u tile-state=%u dense=%u occupied=%llu bytes=%llu\r\n",
        reason,flags,a,b,(unsigned long long)(uintptr_t)record,regional_context.valid,regional_context.tile,(unsigned long long)regional_context.owner,(unsigned long long)regional_context.raw3,(unsigned long long)regional_context.raw5,regional_context.audit_reason,region_build_count,regional_context.epoch,epoch,(unsigned long long)owner,(unsigned long long)records,slots,count,(unsigned long)(GetTickCount()-v.tick),v.profile,v.record_state,v.tile_state,v.slots,(unsigned long long)v.occupied,(unsigned long long)v.bytes);log_line(line);
    if(reason==2)for(unsigned i=0;i<keep;i++){snprintf(line,sizeof(line),"FP44 audit cached-pair tile=%u handle=%llx\r\n",pairs[i].tile,(unsigned long long)pairs[i].handle);log_line(line);}
}

typedef uintptr_t (*RegionBuildFn)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static RegionBuildFn original_region_build;
static int cache_bridge_tiles(void *grid,const FPSurveyGrid *g,const FPSpanSnapshot *sp){
    water_tile_count=0;uintptr_t handles=read_pointer(grid,0x4e8);
    if((read_u32(grid,0x2f0)>>4)!=g->nx||(read_u32(grid,0x2f4)>>4)!=g->nz){water_audit.tile_state=1;return 0;}
    uint64_t total=(uint64_t)g->nx*g->nz;
    if(!handles||total>262144||!readable((void*)handles,(size_t)total*8)){water_audit.tile_state=2;return 0;}
    for(unsigned i=0;i<sp->count;i++){
        const FPSpan *p=&sp->spans[i];float r=p->half_width+FP_GUEST_EDGE_ALLOWANCE+g->step;
        int x0=(int)floorf((fminf(p->ax,p->bx)-r-g->ox)/(g->step*16));
        int x1=(int)floorf((fmaxf(p->ax,p->bx)+r-g->ox)/(g->step*16));
        int z0=(int)floorf((fminf(p->az,p->bz)-r-g->oz)/(g->step*16));
        int z1=(int)floorf((fmaxf(p->az,p->bz)+r-g->oz)/(g->step*16));
        if(x0<0)x0=0;if(z0<0)z0=0;if(x1>=(int)g->nx)x1=(int)g->nx-1;if(z1>=(int)g->nz)z1=(int)g->nz-1;
        for(int z=z0;z<=z1;z++)for(int x=x0;x<=x1;x++){
            unsigned tile=(unsigned)z*g->nx+(unsigned)x,exists=0;
            for(unsigned j=0;j<water_tile_count;j++)if(water_tiles[j].tile==tile){exists=1;break;}
            if(exists)continue;
            if(water_tile_count==FP_WATER_TILE_CAP){water_tile_count=0;water_audit.tile_state=3;return 0;}
            uintptr_t handle=read_pointer((void*)handles,(size_t)tile*8);
            if(handle)water_tiles[water_tile_count++]=(WaterTile){handle,tile};
        }
    }
    if(!water_tile_count)water_audit.tile_state=4;
    return water_tile_count!=0;
}
#ifdef FP_DINO_REGION_SOURCE_TRACE
/* The region builder folds the three size bits, with and without the
   common eligibility bit, into separate boundary masks. */
static void dino_trace_region_source(const RegionalContext *context,uintptr_t view,unsigned base_cell,unsigned mode){
    if(mode||!readable((void*)view,16))return;
    if(!context->valid||!TryAcquireSRWLockShared(&water_grid_lock))return;
    FPSurveyGrid grid=water_grid_geometry;
    uintptr_t world=atomic_load(&bridge_water_grid);
    int current=atomic_load(&water_world_active)&&context->epoch==water_world_epoch&&
        context->owner==water_grid_owner&&context->records==water_grid_records;
    ReleaseSRWLockShared(&water_grid_lock);
    if(!current||!world||!grid.nx||context->tile>=(uint64_t)grid.nx*grid.nz||
       !readable((const void *)world,0x828))return;
    const unsigned revision=read_u32((const void *)world,0x824);
    const FPSpanSnapshot *snapshot=cached_spans();
    static const uint32_t size_bits[]={0x20u,0x40u,0x80u};
    static SRWLOCK trace_lock=SRWLOCK_INIT;
    static struct {unsigned epoch,revision,tile;} observations[256];
    static unsigned count;
    if(!TryAcquireSRWLockExclusive(&trace_lock))return;
    unsigned pos=0;
    while(pos<count&&(observations[pos].epoch!=context->epoch||
          observations[pos].revision!=revision||observations[pos].tile!=context->tile))pos++;
    int fresh=pos==count&&count<sizeof(observations)/sizeof(observations[0]);
    if(fresh){
        observations[pos].epoch=context->epoch;
        observations[pos].revision=revision;
        observations[pos].tile=context->tile;
        count++;
    }
    ReleaseSRWLockExclusive(&trace_lock);
    if(!fresh)return;
    unsigned tx=context->tile%grid.nx,tz=context->tile/grid.nx;
    /* Builder uses a rebuild-local tile index and borrowed input view. */
    size_t cell=base_cell;
    grid.flags=read_pointer((void*)view,8);
    if(cell%256||cell+256>(uint64_t)grid.nx*grid.nz*256)return;
    if(!grid.flags||cell>(UINTPTR_MAX-grid.flags)/sizeof(uint32_t))return;
    const uint32_t *flags=(const uint32_t *)(grid.flags+cell*sizeof(uint32_t));
    if(!readable(flags,256*sizeof(*flags)))return;
    for(unsigned span=0;span<snapshot->count;span++){
        unsigned cells[3]={0},missing[3][3]={{0}},blocked[3][3]={{0}};
        const FPSpan *deck=&snapshot->spans[span];
        float dx=deck->bx-deck->ax,dz=deck->bz-deck->az,length2=dx*dx+dz*dz;
        if(length2<=0.f)continue;
        for(unsigned row=0;row<16;row++)for(unsigned col=0;col<16;col++){
            float x=grid.ox+(tx*16+col+.5f)*grid.step,z=grid.oz+(tz*16+row+.5f)*grid.step,h;
            if(!fp_span_height_with_padding(deck,x,z,-1000000.f,-.5f,&h))continue;
            const float along=((x-deck->ax)*dx+(z-deck->az)*dz)/length2;
            const unsigned band=along<=.2f?0:along>=.8f?2:1;
            const uint32_t value=flags[row*16+col];
            cells[band]++;
            for(unsigned p=0;p<3;p++){
                missing[p][band]+=(value&size_bits[p])==0;
                blocked[p][band]+=(value&(size_bits[p]|0x10000000u))!=(size_bits[p]|0x10000000u);
            }
        }
        if(!(cells[0]+cells[1]+cells[2]))continue;
        for(unsigned p=0;p<3;p++){
            char line[300];
            snprintf(line,sizeof(line),"DINOSAUR REGION INPUT span=%u tile=%u sizeBit=%x grid=%llx revision=%u "
                "generation=%u bankA=%u/%u/%u mid=%u/%u/%u bankB=%u/%u/%u\r\n",
                span,context->tile,size_bits[p],(unsigned long long)world,revision,snapshot->generation,
                cells[0],missing[p][0],blocked[p][0],cells[1],missing[p][1],blocked[p][1],
                cells[2],missing[p][2],blocked[p][2]);
            startup_log_line(line);
        }
    }
}
#endif
static uintptr_t regional_build(uintptr_t a,uintptr_t b,uintptr_t handle,uintptr_t d,uintptr_t e,uintptr_t f,uintptr_t g,uintptr_t h,uintptr_t i,uintptr_t j,uintptr_t k,uintptr_t l){
    RegionalContext prior=regional_context;regional_context=(RegionalContext){0};if(FP_PLACEMENT_DIAGNOSTICS)region_build_count++;
    regional_context.owner=a;regional_context.raw3=handle;regional_context.raw5=e;regional_context.audit_reason=atomic_load(&water_world_active)?5:1;
    if(atomic_load(&water_world_active)&&TryAcquireSRWLockShared(&water_grid_lock)){
        regional_context.epoch=water_world_epoch;regional_context.audit_reason=2;
        if(atomic_load(&water_world_active)&&a==water_grid_owner&&water_grid_records){regional_context.audit_reason=3;
            for(unsigned n=0;n<water_tile_count;n++)if(water_tiles[n].handle==e){
                if(regional_context.valid){regional_context.valid=0;regional_context.tile=0;regional_context.audit_reason=4;break;}
                regional_context=(RegionalContext){1,water_tiles[n].tile,water_world_epoch,a,water_grid_records,handle,e,0};}}
        ReleaseSRWLockShared(&water_grid_lock);
    }
    static volatile LONG mapped;
    if(FP_PLACEMENT_DIAGNOSTICS&&regional_context.valid&&InterlockedCompareExchange(&mapped,1,0)==0){char line[150];
        snprintf(line,sizeof(line),"FP44: caller tile handle mapped to global tile=%u; record-slot order ignored\r\n",regional_context.tile);log_line(line);}
#ifdef FP_DINO_REGION_SOURCE_TRACE
    dino_trace_region_source(&regional_context,h,(unsigned)i,(unsigned)l);
#endif
    int seam_active=regional_context.valid&&vehicle_seam_target(regional_context.tile);
    if(seam_active)InterlockedIncrement(&vehicle_seam_builds);
    uintptr_t result=original_region_build(a,b,handle,d,e,f,g,h,i,j,k,l);
    if(seam_active)InterlockedDecrement(&vehicle_seam_builds);
    regional_context=prior;return result;
}

static void reset_bridge_water_world(int active){
    atomic_store(&vehicle_water_promotions,0);atomic_store(&water_depth_sample_ready,0);
    for(unsigned i=0;i<8;i++){atomic_store(&vehicle_water_reasons[i],0);atomic_store(&vehicle_water_stage[i],0);atomic_store(&vehicle_water_published[i],0);}

    AcquireSRWLockExclusive(&water_grid_lock);
    atomic_store(&water_world_active,(unsigned)active);
    atomic_store(&bridge_water_grid,0);
    atomic_store(&water_grid_due,0);
    memset(&water_grid_geometry,0,sizeof(water_grid_geometry));water_grid_staging=0;water_grid_records=0;
    water_tile_count=0;water_grid_owner=0;water_record_count=0;water_world_epoch++;water_audit=(WaterAudit){0};
    ReleaseSRWLockExclusive(&water_grid_lock);
}
static void observe_bridge_water_grid(void *grid,const float *xz,DWORD now){
    if(!atomic_load_explicit(&water_world_active,memory_order_acquire)||!xz)return;
    DWORD due=atomic_load_explicit(&water_grid_due,memory_order_acquire);
    if(due&&(LONG)(now-due)<0)return;
    const FPSpanSnapshot *sp=cached_spans();int inside=0;
    for(unsigned i=0;i<sp->count;i++){float h;if(cached_span_height(sp,i,xz[0],xz[1],-1000000,&h)){inside=1;break;}}
    if(!inside||!TryAcquireSRWLockExclusive(&water_grid_lock))return;
    due=atomic_load_explicit(&water_grid_due,memory_order_relaxed);
    if(!atomic_load(&water_world_active)||(due&&(LONG)(now-due)<0)){ReleaseSRWLockExclusive(&water_grid_lock);return;}
    atomic_store_explicit(&water_grid_due,now+1000,memory_order_release);
    water_grid_validations++;
    water_audit=(WaterAudit){0};water_audit.tick=now;
    FPSurveyGrid g;
    int valid=readable(grid,0x820)&&survey_grid(grid,&g)&&isfinite(read_float(grid,0x818))&&fabsf(read_float(grid,0x818)-0.70020753f)<=0.0001f;
    water_audit.profile=(unsigned)valid;water_audit.record_state=valid?1:0;
    water_grid_records=0;water_record_count=0;
    if(valid){uintptr_t owner=read_pointer(grid,0x468);water_audit.owner=owner;
        if(owner&&readable((void*)owner,0x450)){
            uintptr_t records=read_pointer((void*)owner,0x440),next=read_pointer((void*)owner,0x448);
            unsigned count=read_u32((void*)owner,0x2f4);uint64_t entries=read_pointer((void*)owner,0x388);
            water_audit.slots=count;water_audit.occupied=entries;water_audit.bytes=next>=records?next-records:UINT64_MAX;
            /* Audited live layout: dense count and hash occupancy agree; the
               next parallel array follows exactly count*0x88 record bytes.
               A global nx*nz limit is WRONG for temporary rebuild records. */
            if(count&&count<=262144&&entries==count&&records&&count<=(UINTPTR_MAX-records)/0x88&&
               next==records+(uintptr_t)count*0x88&&readable((void*)records,(size_t)count*0x88)){
                water_grid_records=records;water_grid_owner=owner;water_record_count=count;water_audit.record_state=0;
            }else if(!count||count>262144)water_audit.record_state=2;
            else if(entries!=count)water_audit.record_state=3;
            else if(!records||count>(UINTPTR_MAX-records)/0x88||next!=records+(uintptr_t)count*0x88)water_audit.record_state=4;
            else water_audit.record_state=5;
        }
    }
    if(valid&&!cache_bridge_tiles(grid,&g,sp)){water_grid_records=0;water_tile_count=0;}
    if(valid){water_grid_geometry=g;water_grid_staging=read_pointer(grid,0x528);}
    else{memset(&water_grid_geometry,0,sizeof(water_grid_geometry));water_grid_staging=0;}
    atomic_store_explicit(&bridge_water_grid,valid?(uintptr_t)grid:0,memory_order_release);
    WaterAudit audit=water_audit;unsigned tiles=water_tile_count;
    ReleaseSRWLockExclusive(&water_grid_lock);
    if(valid)ranger_grid_update(grid);
    LONG signature=(LONG)(1u+audit.profile+(audit.record_state<<4)+(audit.tile_state<<8));
    if(FP_PLACEMENT_DIAGNOSTICS&&InterlockedExchange(&audit_status_seen,signature)!=signature&&InterlockedIncrement(&audit_status_count)<=16){char line[300];
        snprintf(line,sizeof(line),"FP44 audit validation profile=%u record-state=%u tile-state=%u dense=%u occupied=%llu bytes=%llu tiles=%u\r\n",audit.profile,audit.record_state,audit.tile_state,audit.slots,(unsigned long long)audit.occupied,(unsigned long long)audit.bytes,tiles);log_line(line);}
}
static int bridge_water_context(FPSurveyGrid *g,uintptr_t *staging){
    if(!atomic_load(&water_world_active)||!TryAcquireSRWLockShared(&water_grid_lock))return 0;
    int valid=atomic_load(&water_world_active)&&atomic_load(&bridge_water_grid)!=0;
    if(valid){*g=water_grid_geometry;*staging=water_grid_records;}
    ReleaseSRWLockShared(&water_grid_lock);return valid;
}
static int bridge_water_candidate(uint32_t flags){
    return (flags&0x20000420u)==0x20000420u && !(flags&0x6000u);
}
/* Regional source buffers are indexed in LOCAL tiled coordinates. The live
   R14 record belongs to the full-grid 0x88-byte tile table at grid->468->440.
   Verify record ownership, derive the global tile from the caller handle (record slots may be reordered), then use only the local cell's low
   eight index bits. Never interpret a regional index as a global tile index. */
#include "../Vehicle/vehicle_seam_probe.h"
static uint32_t regional_guest_gate(uint32_t flags,void *view,unsigned a,unsigned b,void *record,int vertical){
    observe_vehicle_seam(flags,view,a,b,vertical);
    uint32_t original=flags&0x30000000u;
    static volatile LONG reached;
    if(FP_PLACEMENT_DIAGNOSTICS&&InterlockedCompareExchange(&reached,1,0)==0){char line[200];
        snprintf(line,sizeof(line),"FP44: regional guest gate reached flags=%08x local=%u,%u caller-context=%u tile=%u\r\n",flags,a,b,regional_context.valid,regional_context.tile);log_line(line);}
    if((flags&0x30000000u)==0x30000000u||!bridge_water_candidate(flags))return original;
    const FPSpanSnapshot *sp=cached_spans();if(!sp->count){water_context_diagnostic(1,flags,a,b,record);return original;}
    FPSurveyGrid g;uintptr_t records;
    if(!bridge_water_context(&g,&records)||!records||!regional_context.valid){water_context_diagnostic(2,flags,a,b,record);return original;}
    if(!TryAcquireSRWLockShared(&water_grid_lock))return original;
    int same=atomic_load(&water_world_active)&&regional_context.epoch==water_world_epoch&&regional_context.owner==water_grid_owner&&regional_context.records==records;unsigned record_count=water_record_count;
    ReleaseSRWLockShared(&water_grid_lock);if(!same){water_context_diagnostic(3,flags,a,b,record);return original;}
    uintptr_t rp=(uintptr_t)record;
    if(rp<records||(rp-records)%0x88){water_context_diagnostic(4,flags,a,b,record);return original;}
    uintptr_t slot=(rp-records)/0x88,tile=regional_context.tile;
    if(slot>=record_count||tile>=(uint64_t)g.nx*g.nz){water_context_diagnostic(4,flags,a,b,record);return original;}
    unsigned tx=(unsigned)(tile%g.nx),tz=(unsigned)(tile/g.nx);
    unsigned ax=a&15,az=(a>>4)&15,bx=b&15,bz=(b>>4)&15;
    if(vertical){
        if(az!=0||bz!=15||ax!=bx||a/256!=b/256+1||tz+1>=g.nz){water_context_diagnostic(5,flags,a,b,record);return original;}
    }else if(ax!=0||bx!=15||az!=bz||a/256<=b/256||tx+1>=g.nx){water_context_diagnostic(5,flags,a,b,record);return original;}
    float x0=g.ox+((tx+(vertical?0:1))*16+ax+.5f)*g.step;
    float z0=g.oz+((tz+(vertical?1:0))*16+az+.5f)*g.step;
    float x1=g.ox+(tx*16+bx+.5f)*g.step,z1=g.oz+(tz*16+bz+.5f)*g.step;
    int inside=0;
    for(unsigned i=0;i<sp->count;i++){float h0,h1;
        if(cached_span_height(sp,i,x0,z0,-1000000,&h0)&&cached_span_height(sp,i,x1,z1,-1000000,&h1)){inside=1;break;}}
    if(!inside){water_context_diagnostic(6,flags,a,b,record);return original;}
    if(!readable(view,16)){water_context_diagnostic(7,flags,a,b,record);return original;}
    uintptr_t data=read_pointer(view,8);
    if(!data||a>(UINTPTR_MAX-data)/4||b>(UINTPTR_MAX-data)/4){water_context_diagnostic(7,flags,a,b,record);return original;}
    const void *pa=(void*)(data+(uintptr_t)a*4),*pb=(void*)(data+(uintptr_t)b*4);
    if(!readable(pa,4)||!readable(pb,4)||(read_u32(pa,0)&read_u32(pb,0))!=flags){water_context_diagnostic(7,flags,a,b,record);return original;}
    static volatile LONG allowed;
    if(FP_PLACEMENT_DIAGNOSTICS&&InterlockedCompareExchange(&allowed,1,0)==0){char line[260];
        snprintf(line,sizeof(line),"FP44: regional guest water gate allowed tile=%llu slot=%llu local=%u,%u A=%.3f,%.3f B=%.3f,%.3f flags=%08x; source unchanged\r\n",(unsigned long long)tile,(unsigned long long)slot,a,b,x0,z0,x1,z1,flags);log_line(line);}
    return 0x30000000u;
}
static uint32_t regional_gate_h(uint32_t f,void *v,unsigned a,unsigned b,void *r){return regional_guest_gate(f,v,a,b,r,1);}
static uint32_t regional_gate_v(uint32_t f,void *v,unsigned a,unsigned b,void *r){return regional_guest_gate(f,v,a,b,r,0);}

static size_t emit_regional_gate_relay(unsigned char *out,uintptr_t destination,int vertical,unsigned *slow){
    size_t n=0;unsigned jumps[6];
    /* EAX is the just-copied R11D at both guarded callers. Restore it after the probe-scope test. */
    uintptr_t active=(uintptr_t)&vehicle_seam_builds;
    out[n++]=0x48;out[n++]=0xb8;memcpy(out+n,&active,8);n+=8;
    const unsigned char check[]={0x83,0x38,0,0x44,0x89,0xd8,0x0f,0x8f};memcpy(out+n,check,sizeof(check));n+=sizeof(check);
    unsigned seam_jump=(unsigned)n;n+=4;
    const uint32_t tests[]={0x10000000u,0x400u,0x20000000u,0x20u,0x2000u,0x4000u};
    const unsigned char branches[]={0x75,0x74,0x74,0x74,0x75,0x75};
    for(unsigned i=0;i<6;i++){out[n++]=0xa9;memcpy(out+n,&tests[i],4);n+=4;out[n++]=branches[i];jumps[i]=(unsigned)n;out[n++]=0;}
    out[n++]=0xeb;out[n++]=6;
    unsigned leaf=(unsigned)n;const unsigned char code[]={0x25,0,0,0,0x30,0xc3};memcpy(out+n,code,6);n+=6;
    for(unsigned i=0;i<6;i++)out[jumps[i]]=(unsigned char)(leaf-jumps[i]-1);
    *slow=(unsigned)n;int32_t seam_delta=(int32_t)n-(int32_t)(seam_jump+4);memcpy(out+seam_jump,&seam_delta,4);
    const unsigned char alloc[]={0x48,0x81,0xec,0xc8,0,0,0};memcpy(out+n,alloc,sizeof(alloc));n+=sizeof(alloc);
    const unsigned char prefixes[6]={0x48,0x48,0x4c,0x4c,0x4c,0x4c};
    const unsigned char modrm[6]={0x8c,0x94,0x84,0x8c,0x94,0x9c};
    for(unsigned i=0;i<6;i++){out[n++]=prefixes[i];out[n++]=0x89;out[n++]=modrm[i];out[n++]=0x24;uint32_t d=0x28+i*8;memcpy(out+n,&d,4);n+=4;}
    for(unsigned i=0;i<6;i++){out[n++]=0xf3;out[n++]=0x0f;out[n++]=0x7f;out[n++]=(unsigned char)(0x84+i*8);out[n++]=0x24;uint32_t d=0x60+i*16;memcpy(out+n,&d,4);n+=4;}
    const unsigned char fifth[]={0x4c,0x89,0x74,0x24,0x20};memcpy(out+n,fifth,sizeof(fifth));n+=sizeof(fifth);
    const unsigned char args[]={0x89,0xc1,0x4c,0x89,0xea};memcpy(out+n,args,sizeof(args));n+=sizeof(args);
    if(vertical){const unsigned char v[]={0x41,0x89,0xf0,0x41,0x01,0xd8,0x41,0x89,0xd9};memcpy(out+n,v,sizeof(v));n+=sizeof(v);}
    else{const unsigned char h[]={0x4d,0x89,0xc1,0x49,0xc1,0xe9,2,0x41,0x89,0xf0,0x41,0x01,0xe8,0x41,0x01,0xd8};memcpy(out+n,h,sizeof(h));n+=sizeof(h);}
    out[n++]=0x48;out[n++]=0xb8;memcpy(out+n,&destination,8);n+=8;out[n++]=0xff;out[n++]=0xd0;
    for(unsigned i=0;i<6;i++){out[n++]=0xf3;out[n++]=0x0f;out[n++]=0x6f;out[n++]=(unsigned char)(0x84+i*8);out[n++]=0x24;uint32_t d=0x60+i*16;memcpy(out+n,&d,4);n+=4;}
    for(unsigned i=0;i<6;i++){out[n++]=prefixes[i];out[n++]=0x8b;out[n++]=modrm[i];out[n++]=0x24;uint32_t d=0x28+i*8;memcpy(out+n,&d,4);n+=4;}
    const unsigned char done[]={0x48,0x81,0xc4,0xc8,0,0,0,0xc3};memcpy(out+n,done,sizeof(done));n+=sizeof(done);return n;
}

static int register_regional_gate_unwind(unsigned char *page,unsigned hslow,size_t hsize,unsigned vslow,size_t vsize){
    PRUNTIME_FUNCTION table=(PRUNTIME_FUNCTION)(void*)(page+1536);
    table[0].BeginAddress=512+hslow;table[0].EndAddress=512+(DWORD)hsize-1;table[0].UnwindData=1600;
    table[1].BeginAddress=1024+vslow;table[1].EndAddress=1024+(DWORD)vsize-1;table[1].UnwindData=1616;
    const unsigned char info[]={1,7,2,0,7,1,25,0};
    memcpy(page+1600,info,sizeof(info));memcpy(page+1616,info,sizeof(info));
    if(!RtlAddFunctionTable(table,2,(DWORD64)(uintptr_t)page))return 0;
    water_edge_function_table=table;return 1;
}

