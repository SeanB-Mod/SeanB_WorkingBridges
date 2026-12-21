#include "vehicle_connected_math.h"
typedef struct {uint64_t count;float*data;uint64_t capacity;} FPVPNativeVector;
typedef void*(*FPVPAppend)(FPVPNativeVector*,const float*);
typedef void(*FPVPFree)(FPVPNativeVector*);
static FPVPAppend vp_native_append;
static FPVPFree vp_native_free;
typedef unsigned char(*FPVPReplan)(void*,unsigned);static FPVPReplan vp_native_replan;
static _Thread_local unsigned vp_replanning;
static _Atomic unsigned vp_surface_revision;
typedef struct {
 unsigned valid,key,epoch,revision,world,count,surface,failed,failure_checks,progress_count,start_bridge,span_count,last_used;
 uintptr_t car,route,data;
 float start[3],progress_start[3],goal[2];FPSpan spans[WB_MAX_SPANS];FPVPPoint point[FP_VP_POINTS];
} FPVPCache;
static FPVPCache vp_cache[64];static SRWLOCK vp_lock=SRWLOCK_INIT;
static FPVPWorkspace vp_workspaces[4];static _Atomic unsigned vp_workspace_busy[4];
static _Atomic unsigned vp_prepares,vp_commits,vp_hits,vp_rejected[12],vp_chords_blocked,vp_heights;
static volatile _Atomic unsigned vp_borrowed_grid_tag,vp_expected_grid_tag,vp_last_plan_points,vp_last_plan_bridges;
typedef struct {void*grid,*terrain;FPSurveyGrid geometry;} FPVPSource;
static float vp_height(float x,float z,void*opaque){FPVPSource*s=opaque;float q[4]={x,z,0,0};return original_vehicle_height(q,s->grid,s->terrain);}
static int vp_allowed(float x,float z,void*opaque){
 FPVPSource*s=opaque;const FPSurveyGrid*g=&s->geometry;float xx=floorf((x-g->ox)/g->step),zz=floorf((z-g->oz)/g->step);
 if(!isfinite(xx)||!isfinite(zz)||xx<0||zz<0||xx>=g->nx*16.f||zz>=g->nz*16.f)return 0;
 unsigned ix=(unsigned)xx,iz=(unsigned)zz;size_t cell=((size_t)(iz>>4)*g->nx+(ix>>4))*256+(iz&15)*16+(ix&15);
 if(cell>(UINTPTR_MAX-g->flags)/4)return 0;return(read_u32((void*)(g->flags+cell*4),0)&0x10001001u)==0x10001001u;
}
/* Cache pointers are identity tokens only. Reads use the current native
   callback's route/map/body; old native pointers are never followed. */
static FPVPCache*vp_slot(uintptr_t car,unsigned key,unsigned epoch,unsigned revision,unsigned world,int create){
 FPVPCache*empty=NULL;unsigned start=(vehicle_state_hash(key)^(unsigned)(car>>4))&63;
 for(unsigned i=0;i<64;i++){
  FPVPCache*c=&vp_cache[(start+i)&63];
  if(c->car==car&&c->key==key)return c;
  if(!empty&&((!c->valid&&!c->failed)||c->epoch!=epoch||c->revision!=revision||c->world!=world||(unsigned)(atomic_load(&vp_prepares)-c->last_used)>4096))empty=c;
 }return create?empty:NULL;
}
static void vp_note_failure(uintptr_t car,unsigned key,uintptr_t route,const FPVPNativeVector*v,const float*body,unsigned epoch,unsigned revision,unsigned world,unsigned surface){
 AcquireSRWLockExclusive(&vp_lock);FPVPCache*c=vp_slot(car,key,epoch,revision,world,1);
 if(c){c->last_used=atomic_load(&vp_prepares);int same=c->failed&&c->epoch==epoch&&c->revision==revision&&c->world==world&&c->surface==surface&&c->data==(uintptr_t)v->data&&c->count==v->count&&fabsf(c->goal[0]-v->data[0])<.001f&&fabsf(c->goal[1]-v->data[1])<.001f&&hypotf(body[0]-c->start[0],body[2]-c->start[2])<1.f&&fabsf(body[1]-c->start[1])<.5f;
  if(!same){c->failure_checks=0;memcpy(c->start,body,12);}c->valid=0;c->failed=1;c->car=car;c->key=key;c->route=route;c->data=(uintptr_t)v->data;c->count=(unsigned)v->count;c->epoch=epoch;c->revision=revision;c->world=world;c->surface=surface;c->goal[0]=v->data[0];c->goal[1]=v->data[1];
 }ReleaseSRWLockExclusive(&vp_lock);
}
static int vp_cache_matches(const FPVPCache*c,uintptr_t route,const FPVPNativeVector*v,unsigned epoch,unsigned revision,unsigned world){
 return c&&c->valid&&c->route==route&&c->data==(uintptr_t)v->data&&c->epoch==epoch&&c->revision==revision&&c->world==world&&c->surface==atomic_load(&vp_surface_revision)&&v->count&&v->count<=c->count&&
  fabsf(v->data[0]-c->goal[0])<.001f&&fabsf(v->data[1]-c->goal[1])<.001f&&
  fabsf(v->data[(v->count-1)*2]-c->point[v->count-1].x)<.001f&&fabsf(v->data[(v->count-1)*2+1]-c->point[v->count-1].z)<.001f;
}
static int vp_body_near_remaining(const FPVPCache*c,unsigned count,const float*body){
 const FPVPPoint*b=&c->point[count-1];
 float ax,az;if(count==c->progress_count){ax=c->progress_start[0];az=c->progress_start[2];}else if(count<c->count){ax=c->point[count].x;az=c->point[count].z;}else{ax=c->start[0];az=c->start[2];}
 float dx=b->x-ax,dz=b->z-az,l=dx*dx+dz*dz,t=l>.001f?fmaxf(0,fminf(1,((body[0]-ax)*dx+(body[2]-az)*dz)/l)):0;
 if(hypotf(body[0]-ax-t*dx,body[2]-az-t*dz)>5.f)return 0;
 unsigned previous=count<c->count?c->point[count].bridge:c->start_bridge;
 if(b->bridge&&b->bridge==previous&&b->bridge<=c->span_count){const FPSpan*span=&c->spans[b->bridge-1];float sx=span->bx-span->ax,sz=span->bz-span->az,sl=sx*sx+sz*sz;
  if(sl<.25f)return 0;float at=((body[0]-span->ax)*sx+(body[2]-span->az)*sz)/sl;
  if(at>=0&&at<=1){float y=span->ay+at*(span->by-span->ay);if(body[1]-y<-.25f||body[1]-y>3.f)return 0;}
 }
 return 1;
}
static void vp_prepare(void*manager,void*route,unsigned key){
 if(FP_HYBRID_STOCK_GROUND)return;
 atomic_fetch_add(&vp_prepares,1);if(vp_replanning)return;
 if(!atomic_load(&water_world_active)||!readable(manager,0x370)||!readable(route,0xe8)||key==UINT32_MAX||vehicle_route_lookup(manager,key)!=route){atomic_fetch_add(&vp_rejected[0],1);return;}
 FPVPNativeVector old;memcpy(&old,(char*)route+0xd0,sizeof(old));
 if(!old.count||old.count>FP_VP_POINTS||old.capacity<old.count||old.capacity>1048576||!readable(old.data,(size_t)old.count*8)){atomic_fetch_add(&vp_rejected[1],1);return;}
 unsigned char record[12]={0};memcpy(record+8,&key,4);FPVehicleContext physical={0,record,manager,0};float body[3];
 if(!vehicle_physical_position(&physical,body)){atomic_fetch_add(&vp_rejected[2],1);return;}
 uintptr_t car=read_pointer(manager,0x2d0);unsigned epoch=atomic_load(&nature_world_epoch),revision=atomic_load(&bank_revision),world=atomic_load(&guest_graph_world),surface=atomic_load(&vp_surface_revision);
 AcquireSRWLockExclusive(&vp_lock);FPVPCache*c=vp_slot(car,key,epoch,revision,world,0);
 if(!c&&!vp_slot(car,key,epoch,revision,world,1)){ReleaseSRWLockExclusive(&vp_lock);atomic_fetch_add(&vp_rejected[11],1);return;}
 if(c)c->last_used=atomic_load(&vp_prepares);
 int cached=vp_cache_matches(c,(uintptr_t)route,&old,epoch,revision,world)&&vp_body_near_remaining(c,(unsigned)old.count,body);
 int owned=c&&c->valid&&c->car==car&&c->route==(uintptr_t)route&&c->data==(uintptr_t)old.data&&c->epoch==epoch&&c->world==world&&fabsf(c->goal[0]-old.data[0])<.001f&&fabsf(c->goal[1]-old.data[1])<.001f;
 int wait=0;if(c&&!cached&&c->failed&&c->route==(uintptr_t)route&&c->data==(uintptr_t)old.data&&c->count==old.count&&c->epoch==epoch&&c->revision==revision&&c->world==world&&c->surface==surface&&fabsf(c->goal[0]-old.data[0])<.001f&&fabsf(c->goal[1]-old.data[1])<.001f&&hypotf(body[0]-c->start[0],body[2]-c->start[2])<1.f&&fabsf(body[1]-c->start[1])<.5f){unsigned check=c->failure_checks;if(check<65)check=++c->failure_checks;wait=check!=1&&check!=4&&check!=16&&check!=64;}
 ReleaseSRWLockExclusive(&vp_lock);
 if(wait)return;
 if(cached){atomic_fetch_add(&vp_hits,1);return;}
 /* Invalidate previous route provenance before doing engine/numeric work. */
 AcquireSRWLockExclusive(&vp_lock);c=vp_slot(car,key,epoch,revision,world,0);if(c)c->valid=0;ReleaseSRWLockExclusive(&vp_lock);
 if(owned&&vp_native_replan){vp_replanning=1;vp_native_replan(manager,key);vp_replanning=0;memcpy(&old,(char*)route+0xd0,sizeof(old));if(!old.count||old.count>FP_VP_POINTS||old.capacity<old.count||!readable(old.data,(size_t)old.count*8))return;}
 const FPBankGraph*g=bank_layout();if(!g->valid||!g->curves_valid||!g->widths_valid||g->world!=world||g->revision!=revision){vp_note_failure(car,key,(uintptr_t)route,&old,body,epoch,revision,world,surface);atomic_fetch_add(&vp_rejected[3],1);return;}
 FPVPSource source={0};source.grid=(void*)read_pointer(manager,0x2e8);source.terrain=(void*)read_pointer(manager,0x2f0);
 atomic_store(&vp_borrowed_grid_tag,fp_grid_tag((uintptr_t)source.grid));atomic_store(&vp_expected_grid_tag,fp_grid_tag(atomic_load(&bridge_water_grid)));
 /* These are the grid/terrain arguments borrowed by this exact automatic
    controller, not a dereference of a saved WorldGrid address. */
 if((uintptr_t)source.grid!=atomic_load(&bridge_water_grid)||!survey_grid(source.grid,&source.geometry)){vp_note_failure(car,key,(uintptr_t)route,&old,body,epoch,revision,world,surface);atomic_fetch_add(&vp_rejected[4],1);return;}
 float goal[3]={old.data[0],0,old.data[1]};goal[1]=vp_height(goal[0],goal[2],&source);if(!isfinite(goal[1])){atomic_fetch_add(&vp_rejected[5],1);return;}
 FPVPAnchor start,finish;
 if(!vp_anchor(g,body,3.f,vp_height,&source,&start)||!vp_anchor(g,goal,.25f,vp_height,&source,&finish)){vp_note_failure(car,key,(uintptr_t)route,&old,body,epoch,revision,world,surface);atomic_fetch_add(&vp_rejected[6],1);return;}
 unsigned workspace=4;for(unsigned i=0;i<4;i++){unsigned expected=0;if(atomic_compare_exchange_strong(&vp_workspace_busy[i],&expected,1)){workspace=i;break;}}
 if(workspace==4){atomic_fetch_add(&vp_rejected[11],1);return;}FPVPWorkspace*work=&vp_workspaces[workspace];FPVPPlan*plan=&work->plan;
 if(!vp_build(g,&start,&finish,vp_allowed,&source,plan,work)){atomic_store(&vp_workspace_busy[workspace],0);vp_note_failure(car,key,(uintptr_t)route,&old,body,epoch,revision,world,surface);atomic_fetch_add(&vp_rejected[7],1);return;}
 FPVPPoint original_goal={goal[0],goal[2],0,0};if(!vp_add(plan,original_goal)||!plan->count){atomic_store(&vp_workspace_busy[workspace],0);vp_note_failure(car,key,(uintptr_t)route,&old,body,epoch,revision,world,surface);atomic_fetch_add(&vp_rejected[8],1);return;}
 if(plan->count>1&&hypotf(plan->point[0].x-body[0],plan->point[0].z-body[2])<.25f){memmove(plan->point,plan->point+1,(plan->count-1)*sizeof(FPVPPoint));plan->count--;}
 atomic_store(&vp_last_plan_points,plan->count);atomic_store(&vp_last_plan_bridges,plan->bridges);
 FPVPNativeVector fresh={0};
 for(unsigned i=0;i<plan->count;i++){
  const FPVPPoint*p=&plan->point[plan->count-1-i];float q[4]={p->x,p->z,0,0};
  if(fresh.count<fresh.capacity){memcpy(fresh.data+fresh.count*2,q,8);fresh.count++;}else vp_native_append(&fresh,q);
  if(fresh.count!=i+1||fresh.capacity<fresh.count||!fresh.data){vp_native_free(&fresh);atomic_store(&vp_workspace_busy[workspace],0);atomic_fetch_add(&vp_rejected[9],1);return;}
 }
 if(!atomic_load(&water_world_active)||epoch!=atomic_load(&nature_world_epoch)||revision!=atomic_load(&bank_revision)||surface!=atomic_load(&vp_surface_revision)||world!=atomic_load(&guest_graph_world)||memcmp((char*)route+0xd0,&old,sizeof(old))){vp_native_free(&fresh);atomic_store(&vp_workspace_busy[workspace],0);atomic_fetch_add(&vp_rejected[10],1);return;}
 AcquireSRWLockExclusive(&vp_lock);c=vp_slot(car,key,epoch,revision,world,1);
 if(!c){ReleaseSRWLockExclusive(&vp_lock);vp_native_free(&fresh);atomic_store(&vp_workspace_busy[workspace],0);atomic_fetch_add(&vp_rejected[11],1);return;}
 c->valid=0;c->failed=0;c->surface=surface;c->last_used=atomic_load(&vp_prepares);c->car=car;c->key=key;c->route=(uintptr_t)route;c->data=(uintptr_t)fresh.data;c->epoch=epoch;c->revision=revision;c->world=world;c->count=plan->count;
 memcpy(c->start,body,sizeof(body));memcpy(c->progress_start,body,sizeof(body));c->progress_count=c->count;c->start_bridge=vp_bridge(g,start.edge)>=0?(unsigned)vp_bridge(g,start.edge)+1:0;c->span_count=g->bridges;for(unsigned i=0;i<g->bridges;i++)c->spans[i]=g->bridge[i].span;c->goal[0]=goal[0];c->goal[1]=goal[2];
 for(unsigned i=0;i<c->count;i++)c->point[i]=plan->point[c->count-1-i];
 memcpy((char*)route+0xd0,&fresh,sizeof(fresh));c->valid=1;ReleaseSRWLockExclusive(&vp_lock);
 atomic_store(&vp_workspace_busy[workspace],0);vp_native_free(&old);atomic_fetch_add(&vp_commits,1);
}
static int vp_context(void*manager,void*route,unsigned key,uint64_t index,unsigned final,const float*xz,float*height,uintptr_t*car_out,unsigned*remaining){
 if(FP_HYBRID_STOCK_GROUND)return 0;
 if(!atomic_load(&water_world_active)||!readable(manager,0x370)||!readable(route,0xe8))return 0;
 FPVPNativeVector v;memcpy(&v,(char*)route+0xd0,sizeof(v));if(!v.count||v.count>FP_VP_POINTS||!readable(v.data,(size_t)v.count*8))return 0;
 if(final)index=v.count-1;if(index>=v.count||fabsf(v.data[index*2]-xz[0])>.02f||fabsf(v.data[index*2+1]-xz[1])>.02f)return 0;
 unsigned char physical_record[12]={0};memcpy(physical_record+8,&key,4);FPVehicleContext physical={0,physical_record,manager,0};float body[3];if(!vehicle_physical_position(&physical,body))return 0;
 uintptr_t car=read_pointer(manager,0x2d0);unsigned epoch=atomic_load(&nature_world_epoch),revision=atomic_load(&bank_revision),world=atomic_load(&guest_graph_world);
 AcquireSRWLockShared(&vp_lock);FPVPCache*c=vp_slot(car,key,epoch,revision,world,0);int ok=vp_cache_matches(c,(uintptr_t)route,&v,epoch,revision,world)&&vp_body_near_remaining(c,(unsigned)v.count,body);
 if(ok){const FPVPPoint*p=&c->point[index];ok=fabsf(p->x-xz[0])<=.02f&&fabsf(p->z-xz[1])<=.02f;if(ok&&p->bridge)*height=p->y;}
 ReleaseSRWLockShared(&vp_lock);if(ok){*car_out=car;*remaining=(unsigned)v.count;atomic_fetch_add(&vp_heights,1);}return ok;
}
typedef struct {unsigned valid,key,epoch,revision,world,index,remaining,surface;uintptr_t car;} FPVPPrune;
static _Thread_local FPVPPrune vp_prune;
static int vp_prune_test(FPVPPrune scope,void*manager,unsigned key,const float*origin,const float*direction,const float*length){
 if(!scope.valid||scope.car!=(uintptr_t)manager||scope.key!=key||!atomic_load(&water_world_active)||scope.epoch!=atomic_load(&nature_world_epoch)||scope.revision!=atomic_load(&bank_revision)||scope.world!=atomic_load(&guest_graph_world)||scope.surface!=atomic_load(&vp_surface_revision))return 0;
 float dx=direction[0]*length[0],dz=direction[2]*length[0],dy=direction[1]*length[0],l=dx*dx+dz*dz;if(!isfinite(l)||l<.0001f)return 0;
 AcquireSRWLockExclusive(&vp_lock);FPVPCache*c=vp_slot(scope.car,key,scope.epoch,scope.revision,scope.world,0);int blocked=0;
 if(c&&c->valid&&c->epoch==scope.epoch&&c->revision==scope.revision&&c->world==scope.world&&scope.remaining<=c->count&&scope.index<scope.remaining){
  const FPVPPoint*end=&c->point[scope.index];
  if(hypotf(origin[0]+dx-end->x,origin[2]+dz-end->z)<.05f){float previous=0;
   for(unsigned i=scope.remaining-1;i>scope.index;i--){const FPVPPoint*p=&c->point[i];float ex=p->x-origin[0],ez=p->z-origin[2],at=(ex*dx+ez*dz)/l,side=ex*dz-ez*dx;
    if(hypotf(ex,ez)<2.f)continue;
    if(at<previous-.001f||at>1.001f||side*side/l>.75f*.75f){blocked=1;break;}
    if(p->bridge){float y=origin[1]+at*dy;if(!isfinite(y)||y-p->y<-.25f||y-p->y>3.f){blocked=1;break;}}previous=at;
   }
   if(!blocked&&scope.remaining>1){c->progress_count=scope.remaining-1;memcpy(c->progress_start,origin,12);}
  }
 }ReleaseSRWLockExclusive(&vp_lock);if(blocked)atomic_fetch_add(&vp_chords_blocked,1);return blocked;
}

#include "vehicle_entity_route.h"
static _Atomic unsigned vp_native_modes[8];
static volatile _Atomic uintptr_t vp_current_manager;
static void vp_dispatch_prepare(void*manager,void*route,unsigned key){unsigned mode=read_u32(route,0x30);atomic_fetch_add(&vp_native_modes[mode<7?mode:7],1);atomic_store(&vp_current_manager,(uintptr_t)manager);if(mode==4)vp_prepare(manager,route,key);}
static PRUNTIME_FUNCTION vp_prepare_table;
static size_t emit_vp_prepare(unsigned char*out,unsigned*body_end){
 size_t n=0;
#define VPE(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define VPD(v) do{uint32_t b=(v);memcpy(out+n,&b,4);n+=4;}while(0)
 VPE(0x48,0x81,0xec,0xc8,0,0,0);
 const unsigned char pre[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c},mod[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){VPE(pre[i],0x89,mod[i],0x24);VPD(0x20+i*8);}
 for(unsigned i=0;i<6;i++){VPE(0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24);VPD(0x60+i*16);}
 VPE(0x4c,0x8b,0xf0,0x4c,0x89,0xf9,0x4c,0x89,0xf2,0x44,0x8b,0x45,0x6f,0x48,0xb8);uintptr_t fn=(uintptr_t)&vp_dispatch_prepare;memcpy(out+n,&fn,8);n+=8;VPE(0xff,0xd0);
 for(unsigned i=0;i<6;i++){VPE(0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24);VPD(0x60+i*16);}
 for(unsigned i=0;i<7;i++){VPE(pre[i],0x8b,mod[i],0x24);VPD(0x20+i*8);}
 VPE(0x48,0x81,0xc4,0xc8,0,0,0);*body_end=(unsigned)n;
 /* Count is read only after an optional complete native vector replacement.
    No native point pointer has been borrowed at this checkpoint yet. */
 VPE(0x41,0x8b,0x46,0x30,0x83,0xf8,0x03,0xc3);
#undef VPE
#undef VPD
 return n;
}
static int register_vp_prepare(unsigned char*page){
 unsigned end;if(emit_vp_prepare(page+9312,&end)>384)return 0;
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+9712);*t=(RUNTIME_FUNCTION){9312,9312+end,9728};
 const unsigned char info[]={1,7,2,0,7,1,25,0};memcpy(page+9728,info,8);
 if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;vp_prepare_table=t;return 1;
}
