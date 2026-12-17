/* FP44: read-only post-calculation edge-speed/cost diagnostics. */
#include <float.h>
typedef struct {
    unsigned edges,masked,unusable,zero_speed,bad_cost,speed_values,cost_values;
    float min_speed,max_speed,min_cost,max_cost;
} FPEdgeStats;
static float *edge_float_view(void *views,size_t offset){
    uintptr_t handle=read_pointer(views,offset),start=read_pointer(views,offset+8);
    /* These are 16-byte typed views: handle + element offset, no count. */
    if(!readable((void*)handle,8))return NULL;
    uintptr_t data=read_pointer((void*)handle,0);
    if(start>(SIZE_MAX-data)/sizeof(float)||!readable((void*)(data+start*sizeof(float)),306*sizeof(float)))return NULL;
    return (float*)(data+start*sizeof(float));
}
static int edge_in_spans(float x,float z,const FPSpan *local,unsigned count){
    float height;
    for(unsigned i=0;i<count;i++)if(fp_span_height(&local[i],x,z,-1000000,&height))return 1;
    return 0;
}
static FPEdgeStats collect_edge_stats(float x0,float z0,float step,const unsigned char *mask,
        const float *const speeds[4],const float *const costs[4],const FPSpan *local,unsigned count){
    FPEdgeStats s={0};s.min_speed=s.min_cost=FLT_MAX;s.max_speed=s.max_cost=-FLT_MAX;
    for(unsigned axis=0;axis<2;axis++){
        unsigned rows=axis?17:18,cols=axis?18:17;
        for(unsigned row=0;row<rows;row++)for(unsigned col=0;col<cols;col++){
            float x=x0+(col-(axis?0.5f:0))*step,z=z0+(row-(axis?0:0.5f))*step;
            if(!edge_in_spans(x,z,local,count))continue;
            s.edges+=2;unsigned a=row*18+col,b=a+(axis?18:1);
            if(mask[a]||mask[b]){s.masked+=2;continue;}
            /* X outputs are row-major; Z outputs are column-major. */
            unsigned index=axis?col*17+row:row*17+col;
            for(unsigned direction=0;direction<2;direction++){
                unsigned stream=axis*2+direction;
                float speed=speeds[stream][index],cost=costs[stream][index];
                int speed_bad=!isfinite(speed)||speed<=0.000001f;
                int cost_bad=!isfinite(cost)||cost<0||cost>=1e30f;
                s.zero_speed+=speed_bad;s.bad_cost+=cost_bad;s.unusable+=speed_bad||cost_bad;
                if(isfinite(speed)){s.speed_values++;s.min_speed=fminf(s.min_speed,speed);s.max_speed=fmaxf(s.max_speed,speed);}
                if(isfinite(cost)){s.cost_values++;s.min_cost=fminf(s.min_cost,cost);s.max_cost=fmaxf(s.max_cost,cost);}
            }
        }
    }
    if(!s.speed_values)s.min_speed=s.max_speed=0;
    if(!s.cost_values)s.min_cost=s.max_cost=0;
    return s;
}
typedef struct { unsigned cells,nonfinite;float min_value,max_value; } FPScalarStats;
static const float *cost_scalar_view(void *views,size_t offset){
    if(!readable(views,offset+16))return NULL;
    uintptr_t handle=read_pointer(views,offset),start=read_pointer(views,offset+8);
    if(!readable((void*)handle,8))return NULL;
    uintptr_t data=read_pointer((void*)handle,0);
    if(start>(UINTPTR_MAX-data)/sizeof(float)||!readable((void*)(data+start*sizeof(float)),324*sizeof(float)))return NULL;
    return (const float*)(data+start*sizeof(float));
}
static FPScalarStats collect_scalar_stats(const float *data,float x0,float z0,float step,const FPSpan *spans,unsigned count){
    FPScalarStats s={0,0,FLT_MAX,-FLT_MAX};
    for(unsigned row=0;row<18;row++)for(unsigned col=0;col<18;col++){
        if(!edge_in_spans(x0+(col-.5f)*step,z0+(row-.5f)*step,spans,count))continue;
        float value=data[row*18+col];
        if(!isfinite(value)){s.nonfinite++;continue;}
        s.cells++;s.min_value=fminf(s.min_value,value);s.max_value=fmaxf(s.max_value,value);
    }
    if(!s.cells)s.min_value=s.max_value=0;
    return s;
}
static void observe_cost_inputs(void *inputs,void *parameters,float x0,float z0,float step,const FPSpan *spans,unsigned count,DWORD now,unsigned tile,unsigned channel){
    /* Native 0x140fb175d..0x140fb17d0 reads the scalar typed views at10/20.
       Their semantic meanings are deliberately not inferred from the values. */
    const float *a=cost_scalar_view(inputs,0x10),*b=cost_scalar_view(inputs,0x20);
    if(!a||!b||!readable(parameters,0x90)){
        log_line("FP44: cost input/parameter readability rejected; scalar diagnostic unavailable\r\n");return;
    }
    FPScalarStats sa=collect_scalar_stats(a,x0,z0,step,spans,count),sb=collect_scalar_stats(b,x0,z0,step,spans,count);
    char line[700];
    snprintf(line,sizeof(line),"FP44: cost inputs tick %lu tile %u channel %u scalar10 cells %u nonfinite %u range %.6g..%.6g scalar20 cells %u nonfinite %u range %.6g..%.6g params00 %.6g params10 %.6g params20 %.6g params30 %.6g params40 %.6g params50 %.6g params60 %.6g params70 %.6g params80 %.6g\r\n",
        (unsigned long)now,tile,channel,sa.cells,sa.nonfinite,sa.min_value,sa.max_value,sb.cells,sb.nonfinite,sb.min_value,sb.max_value,
        read_float(parameters,0),read_float(parameters,0x10),read_float(parameters,0x20),read_float(parameters,0x30),read_float(parameters,0x40),read_float(parameters,0x50),read_float(parameters,0x60),read_float(parameters,0x70),read_float(parameters,0x80));
    log_line(line);
}
static SRWLOCK edge_log_lock=SRWLOCK_INIT;
static struct { uint64_t key,signature;DWORD tick;int used; } edge_seen[128];
static unsigned edge_next,edge_logs;
static volatile LONG edge_guard_logged,edge_finished;
static void observe_bridge_edge_costs(void *views,void *owner,void *parameters,void *inputs,const FPSpan *local,unsigned count){
    if(!survey_enabled||(LONG)(GetTickCount()-atomic_load(&survey_observer_until))>=0)return;
    if(InterlockedCompareExchange(&edge_finished,0,0)||!count||!readable(owner,0xb8)||!readable((char*)views-8,0xa8))return;
    uint64_t key=read_pointer((char*)views-8,0);
    unsigned channel=(unsigned)(key>>32);if(channel!=14&&channel!=15)return;
    void *grid=(void*)read_pointer(owner,0xb0);
    if(!readable(grid,0x4a8))return;
    unsigned nx=read_u32(grid,0x2fc),nz=read_u32(grid,0x300),tile=(unsigned)key;
    float step=read_float(grid,0x2ec),ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
    if(!nx||!nz||nx>4096||nz>4096||tile>=(uint64_t)nx*nz||!isfinite(step)||step<0.1f||step>16||!isfinite(ox)||!isfinite(oz))return;
    float x0=ox+(tile%nx)*16*step,z0=oz+(tile/nx)*16*step;
    int nearby=0;
    for(unsigned n=0;n<count;n++){
        const FPSpan *p=&local[n];float radius=p->half_width+FP_GUEST_EDGE_ALLOWANCE;
        if(fmaxf(p->ax,p->bx)+radius>=x0-step&&fminf(p->ax,p->bx)-radius<=x0+17*step&&
           fmaxf(p->az,p->bz)+radius>=z0-step&&fminf(p->az,p->bz)-radius<=z0+17*step){nearby=1;break;}
    }
    if(!nearby)return;
    unsigned char *mask=diagnostic_view(views,0x80,324);
    const float *speeds[4]={edge_float_view(views,0),edge_float_view(views,0x10),edge_float_view(views,0x40),edge_float_view(views,0x50)};
    const float *costs[4]={edge_float_view(views,0x20),edge_float_view(views,0x30),edge_float_view(views,0x60),edge_float_view(views,0x70)};
    int valid=mask!=NULL;
    for(unsigned n=0;n<4;n++)if(!speeds[n]||!costs[n])valid=0;
    if(!valid){
        if(InterlockedCompareExchange(&edge_guard_logged,1,0)==0)log_line("FP44: edge-cost buffer readability rejected; diagnostic unavailable\r\n");
        return;
    }
    FPEdgeStats s=collect_edge_stats(x0,z0,step,mask,speeds,costs,local,count);
    if(!s.edges)return;
    uint64_t signature=s.edges;
    signature=signature*613+s.masked;signature=signature*613+s.unusable;
    signature=signature*613+s.zero_speed;signature=signature*613+s.bad_cost;
    DWORD now=GetTickCount();int emit=0;
    AcquireSRWLockExclusive(&edge_log_lock);
    unsigned slot=128;
    for(unsigned i=0;i<128;i++)if(edge_seen[i].used&&edge_seen[i].key==key){slot=i;break;}
    if(slot==128)slot=edge_next++%128;
    if(!edge_seen[slot].used||edge_seen[slot].key!=key||edge_seen[slot].signature!=signature||now-edge_seen[slot].tick>=2000){
        edge_seen[slot].used=1;edge_seen[slot].key=key;edge_seen[slot].signature=signature;edge_seen[slot].tick=now;
        if(edge_logs<256){edge_logs++;emit=1;if(edge_logs==256)InterlockedExchange(&edge_finished,1);}
    }
    ReleaseSRWLockExclusive(&edge_log_lock);
    if(emit){
        char message[400];
        snprintf(message,sizeof(message),"FP44: edge costs tick %lu tile %u channel %u origin %.1f %.1f directed-edges %u masked %u unmasked-unusable %u zero-or-invalid-speed %u invalid-or-sentinel-cost %u speed %.6g..%.6g cost %.6g..%.6g\r\n",(unsigned long)now,tile,channel,x0,z0,s.edges,s.masked,s.unusable,s.zero_speed,s.bad_cost,s.min_speed,s.max_speed,s.min_cost,s.max_cost);
        log_line(message);
        observe_cost_inputs(inputs,parameters,x0,z0,step,local,count,now,tile,channel);
    }
}
