#ifndef FP_NAVIGATION_PROBE_H
#define FP_NAVIGATION_PROBE_H
/* Bounded read-only evidence. No route flags, masks or transforms are changed.
   One report per park. Cost captures: at most4 distinct tiles/profile,32 cells/tile. */
typedef struct {unsigned profile,tile,cells,blocked;uint32_t flags_or,flags_and,first_flags;float x,z;unsigned first_mask;} FPNavigationCost;
typedef struct {unsigned profile;uint64_t count_a,count_b;uintptr_t opaque_result;} FPNavigationRoute;
typedef struct {uintptr_t owner;uint64_t route;unsigned row,parented,count;float x,z,current_y,returned_y,min_y,max_y,heights[4];} FPNavigationGuest;
typedef struct {float x,z,terrain,deck,limits[4];} FPNavigationGradient;
static FPNavigationGradient navigation_gradients[16];static unsigned navigation_gradient_count;
static SRWLOCK navigation_lock=SRWLOCK_INIT;
static FPNavigationCost navigation_costs[128];static unsigned navigation_cost_count;static atomic_uint navigation_per_profile[32];
static FPNavigationRoute navigation_routes[32];static unsigned navigation_route_count,navigation_route_profiles[32];
static FPNavigationGuest navigation_guests[32];static unsigned navigation_guest_count;
static HANDLE navigation_timer;static _Atomic unsigned navigation_active,navigation_armed;static unsigned navigation_topology_messages;
static VOID CALLBACK navigation_report(PVOID context,BOOLEAN fired){
 (void)context;(void)fired;if(!atomic_exchange(&navigation_active,0))return;
 FPNavigationCost c[128];FPNavigationRoute r[32];FPNavigationGuest g[32];FPNavigationGradient q[16];unsigned nc,nr,ng,nq;
 AcquireSRWLockShared(&navigation_lock);nc=navigation_cost_count;nr=navigation_route_count;ng=navigation_guest_count;nq=navigation_gradient_count;memcpy(q,navigation_gradients,nq*sizeof(*q));
 memcpy(c,navigation_costs,nc*sizeof(*c));memcpy(r,navigation_routes,nr*sizeof(*r));memcpy(g,navigation_guests,ng*sizeof(*g));ReleaseSRWLockShared(&navigation_lock);
 char line[500];snprintf(line,sizeof(line),"FP190 NAV report cost_tiles=%u route_samples=%u stacked_guest_samples=%u;read-only\r\n",nc,nr,ng);startup_log_line(line);
 snprintf(line,sizeof(line),"FP190 VEHICLE_WATER depth_comparisons_allowed=%u;bridge-above-water-only\r\n",atomic_load(&vehicle_water_promotions));startup_log_line(line);
 if(atomic_load_explicit(&water_depth_sample_ready,memory_order_acquire)==2){snprintf(line,sizeof(line),"FP190 WATER_DEPTH_INPUT pixel=%d,%d index=%u depth=%.5f floor=%.5f;bounded-first-sample\r\n",water_depth_sample_x,water_depth_sample_z,water_depth_sample_index,water_depth_sample_depth,water_depth_sample_floor);startup_log_line(line);}

 for(unsigned i=0;i<8;i++){unsigned count=atomic_load(&vehicle_water_reasons[i]);if(count){snprintf(line,sizeof(line),"FP190 VEHICLE_WATER_REASON reason=%u count=%u first_stage=%08x first_published=%08x;numeric-only\r\n",i,count,atomic_load(&vehicle_water_stage[i]),atomic_load(&vehicle_water_published[i]));startup_log_line(line);}}
 for(unsigned i=0;i<nc;i++){FPNavigationCost*v=&c[i];snprintf(line,sizeof(line),"FP190 NAV COST profile=%u tile=%u cells=%u blocked=%u flags_or=%08x flags_and=%08x first=%.3f,%.3f/%08x/m%u\r\n",v->profile,v->tile,v->cells,v->blocked,v->flags_or,v->flags_and,v->x,v->z,v->first_flags,v->first_mask);startup_log_line(line);}
 for(unsigned i=0;i<nr;i++){FPNavigationRoute*v=&r[i];snprintf(line,sizeof(line),"FP190 NAV ROUTE profile=%u countA=%llu countB=%llu opaque_result=%llx;not-assumed-success\r\n",v->profile,(unsigned long long)v->count_a,(unsigned long long)v->count_b,(unsigned long long)v->opaque_result);startup_log_line(line);}
 for(unsigned i=0;i<nq;i++){FPNavigationGradient*v=&q[i];snprintf(line,sizeof(line),"FP190 NAV GRADIENT xz=%.3f,%.3f terrain=%.5f deck=%.5f limits=%.5f,%.5f,%.5f,%.5f;prior-obstructions-retained\r\n",v->x,v->z,v->terrain,v->deck,v->limits[0],v->limits[1],v->limits[2],v->limits[3]);startup_log_line(line);}
 for(unsigned i=0;i<ng;i++){FPNavigationGuest*v=&g[i];snprintf(line,sizeof(line),"FP190 NAV GUEST owner=%llx row=%u parented=%u xz=%.3f,%.3f current_y=%.3f returned_y=%.3f overlaps=%u route=%llu first4=%.3f,%.3f,%.3f,%.3f;unchanged\r\n",(unsigned long long)v->owner,v->row,v->parented,v->x,v->z,v->current_y,v->returned_y,v->count,(unsigned long long)v->route,v->heights[0],v->heights[1],v->heights[2],v->heights[3]);startup_log_line(line);}
}
static void navigation_start(void){
 unsigned expected=0;if(!atomic_compare_exchange_strong(&navigation_armed,&expected,1))return;
 atomic_store(&navigation_active,1);
 if(navigation_timer)ChangeTimerQueueTimer(NULL,navigation_timer,120000,0);
 else if(!CreateTimerQueueTimer(&navigation_timer,NULL,navigation_report,NULL,120000,0,WT_EXECUTEONLYONCE))atomic_store(&navigation_active,0);
}
static void navigation_reset(void){
 navigation_report(NULL,FALSE);
 AcquireSRWLockExclusive(&navigation_lock);navigation_cost_count=navigation_route_count=navigation_guest_count=navigation_topology_messages=navigation_gradient_count=0;
 for(unsigned i=0;i<32;i++)atomic_store(&navigation_per_profile[i],0);memset(navigation_route_profiles,0,sizeof(navigation_route_profiles));atomic_store(&navigation_armed,0);ReleaseSRWLockExclusive(&navigation_lock);
}
static void navigation_topology(const char *value){
 if(!value||strncmp(value,"FP190 TOPOLOGY\n",15))return;
 size_t length=0;while(length<262144&&value[length]){unsigned char ch=(unsigned char)value[length];if(ch!='\n'&&ch!='\r'&&(ch<32||ch>126))return;length++;}if(length>=262144)return;
 int published=0;
 if(guest_route_topology(value))published=bank_publish(value);else bank_reset();
 if(length>=32768){
  char line[128];
  snprintf(line,sizeof(line),"FP topology large bytes=%zu bank_published=%d\r\n",length,published);
  startup_log_line(line);
  return;
 }
 if(!TryAcquireSRWLockExclusive(&navigation_lock))return;
 unsigned print=navigation_topology_messages++<32;ReleaseSRWLockExclusive(&navigation_lock);
 if(print){startup_log_line(value);startup_log_line("\r\n");}
}
static void navigation_cost(void *views,void *owner,const FPSpanSnapshot*sp){
 if(!sp->count||(uintptr_t)views<8)return;
 uint64_t key=read_pointer((char*)views-8,0);unsigned profile=(unsigned)(key>>32),tile=(unsigned)key;
 if(profile>=32)return;navigation_start();if(!atomic_load(&navigation_active))return;
 if(atomic_load_explicit(&navigation_per_profile[profile],memory_order_relaxed)>=4)return;
 if(!TryAcquireSRWLockExclusive(&navigation_lock))return;
 if(navigation_per_profile[profile]>=4||navigation_cost_count>=128){ReleaseSRWLockExclusive(&navigation_lock);return;}
 for(unsigned i=0;i<navigation_cost_count;i++)if(navigation_costs[i].profile==profile&&navigation_costs[i].tile==tile){ReleaseSRWLockExclusive(&navigation_lock);return;}
 ReleaseSRWLockExclusive(&navigation_lock);
 if(!readable(owner,0xb8))return;void *grid=(void*)read_pointer(owner,0xb0);FPSurveyGrid g;if(!survey_grid(grid,&g)||tile>=(uint64_t)g.nx*g.nz)return;
 unsigned char *mask=diagnostic_view(views,0x80,324);if(!mask)return;
 FPNavigationCost v={0};v.profile=profile;v.tile=tile;v.flags_and=UINT32_MAX;
 unsigned tx=tile%g.nx,tz=tile/g.nx;
 for(unsigned row=0;row<16&&v.cells<32;row++)for(unsigned col=0;col<16&&v.cells<32;col++){
  float x=g.ox+(tx*16+col+.5f)*g.step,z=g.oz+(tz*16+row+.5f)*g.step,h;int inside=0;
  for(unsigned i=0;i<sp->count;i++)if(cached_span_height(sp,i,x,z,-1000000,&h)){inside=1;break;}
  if(!inside)continue;size_t cell=(size_t)tile*256+row*16+col;
  if(cell>(UINTPTR_MAX-g.flags)/4||!readable((void*)(g.flags+cell*4),4))return;
  uint32_t flags=read_u32((void*)(g.flags+cell*4),0);unsigned blocked=mask[(row+1)*18+col+1]!=0;
  if(!v.cells){v.x=x;v.z=z;v.first_flags=flags;v.first_mask=blocked;}
  v.cells++;v.blocked+=blocked;v.flags_or|=flags;v.flags_and&=flags;
 }
 if(!v.cells||!TryAcquireSRWLockExclusive(&navigation_lock))return;
 if(navigation_per_profile[profile]<4&&navigation_cost_count<128){navigation_costs[navigation_cost_count++]=v;navigation_per_profile[profile]++;}
 ReleaseSRWLockExclusive(&navigation_lock);
}
static void navigation_gradient(const float*xz,float terrain,float deck,void*grid){
 if(!xz||!isfinite(terrain)||terrain<.1f||fabsf(terrain-deck)<.01f)return;
 navigation_start();if(!atomic_load(&navigation_active)||!TryAcquireSRWLockExclusive(&navigation_lock))return;
 if(navigation_gradient_count<16){FPNavigationGradient*v=&navigation_gradients[navigation_gradient_count++];*v=(FPNavigationGradient){.x=xz[0],.z=xz[1],.terrain=terrain,.deck=deck};for(unsigned i=0;i<4;i++)v->limits[i]=read_float(grid,0x810+i*4);}
 ReleaseSRWLockExclusive(&navigation_lock);
}
static void navigation_route(unsigned profile,uintptr_t result,const void*a,const void*b){
 if(profile>=32||!atomic_load(&navigation_active))return;
 FPNavigationRoute v={profile,UINT64_MAX,UINT64_MAX,result};
 if(readable(a,8))v.count_a=read_pointer(a,0)&UINT64_C(0x3fffffffffffffff);
 if(readable(b,8))v.count_b=read_pointer(b,0)&UINT64_C(0x3fffffffffffffff);
 if(!TryAcquireSRWLockExclusive(&navigation_lock))return;
 if(navigation_route_count<32&&navigation_route_profiles[profile]<2){navigation_routes[navigation_route_count++]=v;navigation_route_profiles[profile]++;}
 ReleaseSRWLockExclusive(&navigation_lock);
}
#endif
