/* FP30 read-only source survey, from the existing post-cost callback only.
   Reference bounds never enter the guest-span, slope or cost-mask arrays. */
#define FP_SURVEY_MAX_CELLS 65536u
#define FP_SURVEY_MAX_SHOTS 12u
static SRWLOCK survey_lock=SRWLOCK_INIT;
static volatile LONG survey_enabled;
static unsigned survey_shots,survey_series,survey_remaining;
static unsigned survey_attempts;
static _Atomic unsigned survey_quiet_generation;
static DWORD survey_due;
static _Atomic DWORD survey_observer_until;
static float survey_bounds[4];
static unsigned survey_active_generation;
typedef struct {unsigned nx,nz;float step,ox,oz;uintptr_t flags;} FPSurveyGrid;
typedef struct {unsigned x,z,w,h;} FPSurveyWindow;
static int survey_grid(void *grid,FPSurveyGrid *out){
    if(!readable(grid,0x4a8))return 0;
    FPSurveyGrid g={read_u32(grid,0x2fc),read_u32(grid,0x300),read_float(grid,0x2ec),read_float(grid,0x3f0),read_float(grid,0x3f8),read_pointer(grid,0x4a0)};
    if(!g.nx||!g.nz||g.nx>4096||g.nz>4096||!isfinite(g.step)||g.step<0.1f||g.step>16||!isfinite(g.ox)||!isfinite(g.oz)||!g.flags)return 0;
    *out=g;return 1;
}
static int survey_window(const FPSurveyGrid *g,const float b[4],FPSurveyWindow *out){
    double x0=floor(((double)b[0]-g->ox)/g->step),x1=ceil(((double)b[1]-g->ox)/g->step);
    double z0=floor(((double)b[2]-g->oz)/g->step),z1=ceil(((double)b[3]-g->oz)/g->step);
    /* Reject clipped/outside windows rather than pretend they cover a route. */
    if(x0<0||z0<0||x1>g->nx*16.0||z1>g->nz*16.0||x1<=x0||z1<=z0)return 0;
    uint64_t w=(uint64_t)(x1-x0),h=(uint64_t)(z1-z0);
    if(w>FP_SURVEY_MAX_CELLS||h>FP_SURVEY_MAX_CELLS||w*h>FP_SURVEY_MAX_CELLS)return 0;
    *out=(FPSurveyWindow){(unsigned)x0,(unsigned)z0,(unsigned)w,(unsigned)h};return 1;
}
static int survey_copy(const FPSurveyGrid *g,const FPSurveyWindow *w,uint32_t *out){
    unsigned xmax=w->x+w->w,zmax=w->z+w->h;
    for(unsigned tz=w->z/16;tz<=(zmax-1)/16;tz++)for(unsigned tx=w->x/16;tx<=(xmax-1)/16;tx++){
        size_t index=((size_t)tz*g->nx+tx)*256;
        if(index>(UINTPTR_MAX-g->flags)/4)return 0;
        const void *p=(const void*)(g->flags+index*4);
        if(!readable(p,1024))return 0;
        uint32_t tile[256];memcpy(tile,p,sizeof(tile));
        unsigned xa=w->x>tx*16?w->x:tx*16,xb=xmax<(tx+1)*16?xmax:(tx+1)*16;
        unsigned za=w->z>tz*16?w->z:tz*16,zb=zmax<(tz+1)*16?zmax:(tz+1)*16;
        for(unsigned z=za;z<zb;z++)for(unsigned x=xa;x<xb;x++)
            out[(z-w->z)*w->w+x-w->x]=tile[(z&15)*16+(x&15)];
    }
    return 1;
}
static int survey_arm(const char *text){
    if(!text)return 0;size_t n=0;while(n<256&&text[n])n++;if(n==256)return 0;
    float b[4];int used=0;
    if(sscanf(text,"FP30 %f %f %f %f %n",b,b+1,b+2,b+3,&used)!=4)return 0;
    if(text[used])return 0;
    for(unsigned i=0;i<4;i++)if(!isfinite(b[i])||fabsf(b[i])>1000000)return 0;
    if(b[1]<=b[0]||b[3]<=b[2]||b[1]-b[0]>512||b[3]-b[2]>512)return 0;
    AcquireSRWLockExclusive(&survey_lock);
    memcpy(survey_bounds,b,sizeof(b));survey_series++;survey_remaining=3;survey_due=GetTickCount();
    atomic_store(&survey_observer_until,survey_due+15000);
    survey_active_generation=atomic_load_explicit(&span_generation,memory_order_acquire);
    atomic_store(&survey_quiet_generation,0);
    InterlockedExchange(&survey_enabled,survey_attempts<FP_SURVEY_MAX_SHOTS);
    ReleaseSRWLockExclusive(&survey_lock);
    log_line("FP30: source survey armed; diagnostic coordinates do not restore runtime spans\r\n");return 1;
}
static uint64_t survey_hash(const uint32_t *cells,size_t count){
    uint64_t h=1469598103934665603ull;
    for(size_t i=0;i<count;i++){h^=cells[i];h*=1099511628211ull;}return h;
}
static void observe_source_survey(void *views,void *owner){
    if(!survey_enabled)return;
    if(atomic_load(&survey_quiet_generation)==atomic_load_explicit(&span_generation,memory_order_acquire))return;
    if(!readable(owner,0xb8)||!readable((char*)views-8,0xa0))return;
    if((read_pointer((char*)views-8,0)>>32)!=14)return;
    if(!TryAcquireSRWLockExclusive(&survey_lock))return;
    DWORD now=GetTickCount();unsigned generation=atomic_load_explicit(&span_generation,memory_order_acquire);
    if(generation!=survey_active_generation&&survey_attempts<FP_SURVEY_MAX_SHOTS){
        survey_active_generation=generation;survey_series++;survey_remaining=3;survey_due=now+1500;
    }
    if(survey_attempts>=FP_SURVEY_MAX_SHOTS){InterlockedExchange(&survey_enabled,0);ReleaseSRWLockExclusive(&survey_lock);return;}
    if(!survey_remaining){atomic_store(&survey_quiet_generation,generation);ReleaseSRWLockExclusive(&survey_lock);return;}
    if((LONG)(now-survey_due)<0){ReleaseSRWLockExclusive(&survey_lock);return;}
    void *grid=(void*)read_pointer(owner,0xb0);FPSurveyGrid g;FPSurveyWindow w;
    if(!survey_grid(grid,&g)||!survey_window(&g,survey_bounds,&w)){
        log_line("FP30: source survey rejected grid/window; no coverage claim\r\n");
        InterlockedExchange(&survey_enabled,0);ReleaseSRWLockExclusive(&survey_lock);return;
    }
    size_t count=(size_t)w.w*w.h;
    survey_attempts++;
    uint32_t *data=HeapAlloc(GetProcessHeap(),0,count*8);
    size_t capacity=count*8+(size_t)w.h*48+WB_MAX_SPANS*240+2048;
    char *output=HeapAlloc(GetProcessHeap(),0,capacity);
    if(!data||!output){if(data)HeapFree(GetProcessHeap(),0,data);if(output)HeapFree(GetProcessHeap(),0,output);InterlockedExchange(&survey_enabled,0);ReleaseSRWLockExclusive(&survey_lock);return;}
    int valid=survey_copy(&g,&w,data)&&survey_copy(&g,&w,data+count);
    FPSurveyGrid after;
    if(!survey_grid(grid,&after)||after.flags!=g.flags||after.nx!=g.nx||after.nz!=g.nz||after.step!=g.step||after.ox!=g.ox||after.oz!=g.oz||generation!=atomic_load_explicit(&span_generation,memory_order_acquire))valid=0;
    unsigned active=0;FPSpan active_geometry[WB_MAX_SPANS];
    if(valid){
        AcquireSRWLockShared(&span_lock);active=span_count;
        if(active>WB_MAX_SPANS)valid=0;else memcpy(active_geometry,spans,active*sizeof(FPSpan));
        if(generation!=atomic_load_explicit(&span_generation,memory_order_acquire))valid=0;
        ReleaseSRWLockShared(&span_lock);
    }
    if(valid){
        DWORD end=GetTickCount();unsigned shot=++survey_shots;
        int used=snprintf(output,capacity,"FP30 SOURCE BEGIN seq=%u series=%u tick=%lu end=%lu grid=%p active_spans=%u generation=%u x=%u z=%u w=%u h=%u ox=%.6f oz=%.6f step=%.6f double_read_equal=%u\r\n",
            shot,survey_series,(unsigned long)now,(unsigned long)end,grid,active,generation,w.x,w.z,w.w,w.h,g.ox,g.oz,g.step,memcmp(data,data+count,count*4)==0);
        for(unsigned i=0;i<active;i++){
            const FPSpan *s=&active_geometry[i];
            used+=snprintf(output+used,capacity-(size_t)used,"FP30 ACTIVE %u %.6f %.6f %.6f %.6f %.6f %.6f %.6f\r\n",i,s->ax,s->ay,s->az,s->bx,s->by,s->bz,s->half_width);
        }
        static const char hex[]="0123456789abcdef";
        for(unsigned z=0;z<w.h;z++){
            used+=snprintf(output+used,capacity-(size_t)used,"FP30 ROW %u ",z);
            for(unsigned x=0;x<w.w;x++){
                uint32_t f=data[(size_t)z*w.w+x];
                for(int shift=28;shift>=0;shift-=4)output[used++]=hex[(f>>shift)&15];
            }
            output[used++]='\r';output[used++]='\n';
        }
        snprintf(output+used,capacity-(size_t)used,"FP30 SOURCE END seq=%u hash=%016llx\r\n",shot,(unsigned long long)survey_hash(data,count));
        log_line(output);survey_remaining--;survey_due=end+10000; /* FP44: include the completed water brush, not only its first four seconds. */
    }else{
        log_line("FP30: source survey changed/unreadable during capture; skipped\r\n");survey_due=GetTickCount()+2000;
        survey_remaining--; /* Failed attempts are bounded too. */
    }
    HeapFree(GetProcessHeap(),0,output);HeapFree(GetProcessHeap(),0,data);
    ReleaseSRWLockExclusive(&survey_lock);
}
