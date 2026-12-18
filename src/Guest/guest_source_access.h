/* The native cell classifier may skip its slope sample inside an enclosure.
   The final cleanup call runs after the path and access bits are classified.
   At this point the native worker still owns the local staging word. */

typedef void (*FPGuestSourceCleanup)(void*);
static FPGuestSourceCleanup original_guest_source_cleanup;

static int guest_source_access_candidate(const FPSpanSnapshot *sp,float x,float z,uint32_t flags){
    if((flags&0x20000400u)!=0x400u)return 0;
    const FPRouteMap *routes=guest_routes_for(sp);
    for(unsigned i=0;i<sp->count;i++){
        const FPSpanBounds *b=&sp->bounds[i];
        if(x<b->minx||x>b->maxx||z<b->minz||z>b->maxz)continue;
        float height;
        if(routes->route[i]&&dino_region_inside(&sp->spans[i],x,z,&height))
            return 1;
    }
    return 0;
}

/* The frame's index is local to the current region rebuild. Use the same
   index and view that the native classifier just wrote, never a guessed
   absolute grid index. The classifier computed its world XZ at frame+0x70. */
static void restore_guest_source_access(const float *xz,void *grid,const void *frame){
    if(!xz||!frame||!atomic_load(&water_world_active)||
       !readable(frame,0x678)||read_pointer(frame,0x630)!=(uintptr_t)grid||
       !isfinite(xz[0])||!isfinite(xz[1]))return;
    const FPSpanSnapshot *sp=cached_spans();
    if(!sp->count)return;
    const unsigned revision=atomic_load(&guest_graph_revision);
    /* Most classifier calls are far from all bridges. Cache the outer
       bounds per thread so map loads avoid scanning every registered span. */
    static _Thread_local unsigned bounds_generation;
    static _Thread_local FPSpanBounds outer;
    if(bounds_generation!=sp->generation){
        outer=sp->bounds[0];
        for(unsigned i=1;i<sp->count;i++){
            const FPSpanBounds *b=&sp->bounds[i];
            outer.minx=fminf(outer.minx,b->minx);outer.maxx=fmaxf(outer.maxx,b->maxx);
            outer.minz=fminf(outer.minz,b->minz);outer.maxz=fmaxf(outer.maxz,b->maxz);
        }
        bounds_generation=sp->generation;
    }
    if(xz[0]<outer.minx||xz[0]>outer.maxx||xz[1]<outer.minz||xz[1]>outer.maxz)return;
    unsigned nearby=0;
    for(unsigned i=0;i<sp->count;i++){
        const FPSpanBounds *b=&sp->bounds[i];
        if(xz[0]>=b->minx&&xz[0]<=b->maxx&&xz[1]>=b->minz&&xz[1]<=b->maxz){nearby=1;break;}
    }
    if(!nearby)return;
    FPSurveyGrid g;
    if(!survey_grid(grid,&g))return;
    float fx=floorf((xz[0]-g.ox)/g.step),fz=floorf((xz[1]-g.oz)/g.step);
    if(!(fx>=0&&fz>=0&&fx<g.nx*16.f&&fz<g.nz*16.f))return;
    unsigned index=read_u32(frame,0x640);
    if(index>=(uint64_t)g.nx*g.nz*256)return;
    uintptr_t view=read_pointer(frame,0x670);
    if(!readable((const void*)view,16))return;
    uintptr_t words=read_pointer((const void*)view,8);
    if(!words||words%4||index>(UINTPTR_MAX-words)/4)return;
    uint32_t *cell=(uint32_t*)(words+index*4);
    if(!readable(cell,4))return;
    const uint32_t before=*cell;
    if(!guest_source_access_candidate(sp,xz[0],xz[1],before))return;
    if(sp->generation!=atomic_load(&span_generation)||
       revision!=atomic_load(&guest_graph_revision))return;
    *cell=before|0x20000000u;
    /* A single release log confirms that the native classifier accepted
       a bridge-local correction. Per-cell development logging is retired. */
    static atomic_uint reported;
    if(!atomic_load(&reported)&&!atomic_exchange(&reported,1)){
        char line[180];
        snprintf(line,sizeof(line),"Working Bridges: guest path access restored within deck xz=%.2f,%.2f\r\n",
                 xz[0],xz[1]);
        failure_log_line(line);
    }
}

static void guest_source_finalize(void *cleanup,const void *frame){
    /* Confirm the original cleanup object's location before reading the frame. */
    if(frame&&cleanup==(const unsigned char*)frame+0x2f0&&readable(frame,0x678)){
        void *grid=(void*)read_pointer(frame,0x630);
        restore_guest_source_access((const float*)((const unsigned char*)frame+0x70),grid,frame);
    }
    original_guest_source_cleanup(cleanup);
}
