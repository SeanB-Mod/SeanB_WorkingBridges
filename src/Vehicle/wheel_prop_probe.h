#ifndef FP_WHEEL_PROP_PROBES
#define FP_WHEEL_PROP_PROBES 1
#endif
typedef struct {unsigned ready,generation,span,hit;uint32_t mask,surface;float deck,origin[3],position[3],normal[3],distance;} FPPropProbe;
static FPPropProbe wheel_prop_probes[8];static unsigned wheel_prop_probe_count,wheel_prop_probe_epoch;
static unsigned wheel_prop_seen[WB_MAX_SPANS];
static void wheel_prop_reset(void){wheel_prop_probe_count=0;wheel_prop_probe_epoch++;memset(wheel_prop_seen,0,sizeof(wheel_prop_seen));memset(wheel_prop_probes,0,sizeof(wheel_prop_probes));}
static void wheel_prop_report(void){
 FPPropProbe rows[8];unsigned count;AcquireSRWLockShared(&wheel_capture_lock);count=wheel_prop_probe_count;memcpy(rows,wheel_prop_probes,count*sizeof(*rows));ReleaseSRWLockShared(&wheel_capture_lock);
 char line[500];for(unsigned i=0;i<count;i++){FPPropProbe*v=&rows[i];if(!v->ready)continue;
 snprintf(line,sizeof(line),"FP190 PROP_PROBE span=%u gen=%u mask=%08x start=%.4f,%.4f,%.4f length=66.0 deck=%.4f hit=%u position=%.4f,%.4f,%.4f normal=%.4f,%.4f,%.4f distance=%.4f surface=%08x;diagnostic-only-not-returned-to-physics\r\n",v->span,v->generation,v->mask,v->origin[0],v->origin[1],v->origin[2],v->deck,v->hit,v->position[0],v->position[1],v->position[2],v->normal[0],v->normal[1],v->normal[2],v->distance,v->surface);startup_log_line(line);}
}
static void wheel_prop_probe(void*manager,uint32_t key,const float*origin,unsigned scoped,FPVehicleFootprint footprint,unsigned hit,const float*position){
 if(!FP_WHEEL_PROP_PROBES||!scoped||!manager||!origin||footprint.margin<1.f||(hit&&position&&position[1]>=footprint.deck-.1f))return;
 const FPSpanSnapshot*s=cached_spans();if(footprint.span>=s->count)return;const FPSpan*p=&s->spans[footprint.span];
 float dx=p->bx-p->ax,dz=p->bz-p->az,l2=dx*dx+dz*dz;if(l2<36)return;
 float along=((origin[0]-p->ax)*dx+(origin[2]-p->az)*dz)/sqrtf(l2);
 if(along<3||along>sqrtf(l2)-3)return;
 uint32_t mask;memcpy(&mask,(const char*)manager+0x394,4);if(mask!=0x12)return; /* Captured Building|Prop only. */
 if(!TryAcquireSRWLockExclusive(&wheel_capture_lock))return;
 if(wheel_prop_probe_count>=8||wheel_prop_seen[footprint.span]==s->generation){ReleaseSRWLockExclusive(&wheel_capture_lock);return;}
 unsigned index=wheel_prop_probe_count++,epoch=wheel_prop_probe_epoch;wheel_prop_seen[footprint.span]=s->generation;
 ReleaseSRWLockExclusive(&wheel_capture_lock);
 FPPropProbe v={0};v.generation=s->generation;v.span=footprint.span;v.deck=footprint.deck;v.mask=mask;
 float from[4]={origin[0],footprint.deck+2.f,origin[2],0},ray[4]={0,-1,0,0},range[4]={66,66,66,66};
 float distance=0,normal[4]={0},pos[4]={0};uint32_t surface=0;_Alignas(16) unsigned char body[256]={0};
 v.hit=original_wheel_query(manager,key,from,ray,range,mask,&distance,normal,pos,&surface,body);
 memcpy(v.origin,from,12);if(v.hit){memcpy(v.position,pos,12);memcpy(v.normal,normal,12);v.surface=surface;v.distance=distance;}v.ready=1;
 AcquireSRWLockExclusive(&wheel_capture_lock);if(epoch==wheel_prop_probe_epoch)wheel_prop_probes[index]=v;ReleaseSRWLockExclusive(&wheel_capture_lock);
}
