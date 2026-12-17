#include "../Shared/anchor_diagnostic.h"
/* The live Ranger uses PhysicsLocomotion -> Locomotion, not the legacy AI
   waypoint controller. Correct its native distance-parametrized trajectory
   before the primary steering direction is computed. No actor/body transform is written. */
typedef struct {uint64_t generation;unsigned char*data;uint64_t capacity,head,count;} FPActualDeque;
typedef struct {FPActualDeque past,future;double pose[6];unsigned char metadata[48];} FPActualCurve;
typedef struct {void*owner;uint64_t index;} FPActualIterator;
typedef struct {void*manager;const void*record;} FPActualContext;
typedef void*(*FPActualSample)(void*,float*,uint64_t,const float*);
typedef void*(*FPActualLine)(void*,const double*,const double*,const void*,const double*,const double*,const void*);
typedef FPActualIterator*(*FPActualResize)(FPActualDeque*,FPActualIterator*,const FPActualIterator*,uint64_t);
static FPActualSample actual_sample,actual_direction_original;static FPActualLine actual_line;static FPActualResize actual_resize;
_Static_assert(sizeof(FPActualDeque)==40&&sizeof(FPActualCurve)==176,"native curve/deque layouts");
typedef struct {
 uintptr_t manager,owner,node;uint64_t uid;
 unsigned world,epoch,revision,surface,valid,failed,checks,used;
 float goal[3],body[3];
} FPActualCache;
static FPActualCache actual_cache[64];static SRWLOCK actual_lock=SRWLOCK_INIT;
static _Atomic uint64_t actual_manual_generation;
static _Atomic unsigned source_graph_capture_attempts;
static void source_graph_capture_selected(FPADRecord*diagnostic,const FPBankGraph*g,uintptr_t grid,const FPSurveyGrid*geometry){
 if(!diagnostic)return;unsigned n=atomic_load(&source_graph_capture_attempts);
 if(n>=2||!atomic_compare_exchange_strong(&source_graph_capture_attempts,&n,n+1))return;
 DWORD error=GetLastError();fpsg_capture(&diagnostic->source_snapshot,g,grid,geometry,fpnf_native_read,NULL);
 if(diagnostic->meta.epoch!=atomic_load(&nature_world_epoch)||diagnostic->meta.revision!=atomic_load(&bank_revision)||diagnostic->meta.world!=atomic_load(&guest_graph_world)||diagnostic->meta.surface!=atomic_load(&vp_surface_revision)){diagnostic->source_snapshot.unstable=1;diagnostic->source_snapshot.valid=0;}
 SetLastError(error);
}

/* Explicit manual-origin requests are separate from normal native lookahead.
   Access only while actual_lock is held; completed/old-world slots are reusable. */
typedef struct {uint64_t uid,required,applied;unsigned epoch,world;} FPManualOrigin;
static FPManualOrigin actual_manual_origins[64];
static uint64_t actual_manual_pending(uint64_t uid,unsigned epoch,unsigned world){
 for(unsigned i=0;i<64;i++){FPManualOrigin*p=&actual_manual_origins[i];if(p->uid==uid&&p->epoch==epoch&&p->world==world)return p->required!=p->applied?p->required:0;}return 0;
}
static void actual_manual_applied(uint64_t uid,unsigned epoch,unsigned world,uint64_t generation){
 if(!generation)return;for(unsigned i=0;i<64;i++){FPManualOrigin*p=&actual_manual_origins[i];if(p->uid==uid&&p->epoch==epoch&&p->world==world&&p->required==generation){p->applied=generation;return;}}
}
static void actual_manual_handoff(uint64_t uid){
 AcquireSRWLockExclusive(&actual_lock);unsigned epoch=atomic_load(&nature_world_epoch),world=atomic_load(&guest_graph_world),slot=64,free_slot=64;
 for(unsigned i=0;i<64;i++){FPManualOrigin*p=&actual_manual_origins[i];if(p->uid==uid&&p->epoch==epoch&&p->world==world){slot=i;break;}if(free_slot==64&&(!p->uid||p->epoch!=epoch||p->world!=world||p->required==p->applied))free_slot=i;}
 uint64_t generation=atomic_fetch_add(&actual_manual_generation,1)+1;
 if(slot==64)slot=free_slot;if(slot<64)actual_manual_origins[slot]=(FPManualOrigin){uid,generation,0,epoch,world};
 for(unsigned i=0;i<64;i++)if(actual_cache[i].manager&&actual_cache[i].uid==uid){actual_cache[i].valid=actual_cache[i].failed=actual_cache[i].checks=0;}
 ReleaseSRWLockExclusive(&actual_lock);
}
static _Atomic unsigned actual_calls,actual_commits,actual_hits,actual_floors,actual_segments,actual_outside,actual_rejected[12];
static volatile _Atomic unsigned actual_grid_tag,actual_expected_grid_tag,actual_last_points;
static uint32_t actual_uid_hash(uint64_t key){uint64_t v=(key<<18)+~key;v^=v>>31;v*=21;v^=v>>11;v*=65;v^=v>>22;return(uint32_t)v;}
static void*actual_node(void*owner,uint64_t uid){
 if(!readable(owner,0x2e0))return NULL;uint64_t count=read_pointer(owner,0x2c8);uintptr_t buckets=read_pointer(owner,0x2c0);
 if(!count||count>65536||!readable((void*)buckets,count*8))return NULL;uintptr_t sentinel=buckets+(actual_uid_hash(uid)%count)*8,node=read_pointer((void*)sentinel,0);
 for(unsigned i=0;i<64&&node!=sentinel;i++){if(!readable((void*)node,0xe0))return NULL;if(read_pointer((void*)node,0x10)==uid)return(void*)node;node=read_pointer((void*)node,0);}return NULL;
}
static int actual_deque_valid(const FPActualDeque*d){return d->count<=d->capacity&&d->capacity<=1048576&&(!d->count||(d->capacity&&d->head<d->capacity&&readable(d->data,(size_t)d->capacity*240)));}
static unsigned char*actual_row(const FPActualDeque*d,uint64_t i){return d->data+((d->head+i)%d->capacity)*240;}
static int actual_end(const FPActualCurve*c,double end[3],unsigned char*terminal,int*keep){
 if(!actual_deque_valid(&c->past)||!actual_deque_valid(&c->future))return 0;const FPActualDeque*d=c->future.count?&c->future:&c->past;if(!d->count)return 0;
 const unsigned char*p=actual_row(d,d->count-1);memcpy(end,p+0x38,24);double start[3];memcpy(start,p+8,24);
 for(unsigned i=0;i<3;i++)if(!isfinite(end[i])||fabs(end[i])>100000||!isfinite(start[i]))return 0;
 *keep=read_u32(p,0)>=8||(hypot(end[0]-start[0],end[2]-start[2])<.0001&&fabs(end[1]-start[1])<.0001);if(*keep)memcpy(terminal,p,240);return 1;
}
static FPActualCache*actual_slot(uintptr_t manager,uint64_t uid,int create){
 unsigned start=(actual_uid_hash(uid)^(unsigned)(manager>>4))&63;FPActualCache*free_slot=NULL;unsigned tick=atomic_load(&actual_calls);
 for(unsigned i=0;i<64;i++){FPActualCache*c=&actual_cache[(start+i)&63];if(c->manager==manager&&c->uid==uid)return c;if(!free_slot&&(!c->manager||(!c->valid&&!c->failed)||(unsigned)(tick-c->used)>4096))free_slot=c;}return create?free_slot:NULL;
}
static int actual_same(const FPActualCache*c,void*owner,void*node,unsigned epoch,unsigned revision,unsigned world,unsigned surface,const double*end){
 return c&&c->owner==(uintptr_t)owner&&c->node==(uintptr_t)node&&c->epoch==epoch&&c->revision==revision&&c->world==world&&c->surface==surface&&fabs(end[0]-c->goal[0])<.02&&fabs(end[1]-c->goal[1])<.02&&fabs(end[2]-c->goal[2])<.02;
}
static void actual_failure(const FPActualContext*ctx,uint64_t uid,void*owner,void*node,unsigned epoch,unsigned revision,unsigned world,unsigned surface,const double*end,const float*body,unsigned reason){
 atomic_fetch_add(&actual_rejected[reason],1);AcquireSRWLockExclusive(&actual_lock);FPActualCache*c=actual_slot((uintptr_t)ctx->manager,uid,1);
 if(c){int same=c->failed&&actual_same(c,owner,node,epoch,revision,world,surface,end)&&hypotf(c->body[0]-body[0],c->body[2]-body[2])<1.f&&fabsf(c->body[1]-body[1])<.5f;if(!same)c->checks=0;
  c->valid=0;c->failed=1;c->manager=(uintptr_t)ctx->manager;c->uid=uid;c->owner=(uintptr_t)owner;c->node=(uintptr_t)node;c->epoch=epoch;c->revision=revision;c->world=world;c->surface=surface;c->used=atomic_load(&actual_calls);for(unsigned i=0;i<3;i++)c->goal[i]=(float)end[i];memcpy(c->body,body,12);
 }ReleaseSRWLockExclusive(&actual_lock);
}
static int actual_link(const float*a,const float*b,FPVPSource*source,int deck){
 float length=hypotf(a[0]-b[0],a[2]-b[2]);if(deck)return isfinite(length)&&length<=4.1f;
 if(length>40.1f||fabsf(vp_height(a[0],a[2],source)-a[1])>1.f||fabsf(vp_height(b[0],b[2],source)-b[1])>1.f)return 0;unsigned steps=(unsigned)ceilf(length);if(!steps)steps=1;float previous=vp_height(a[0],a[2],source);
 for(unsigned i=0;i<=steps;i++){float t=(float)i/steps,x=a[0]+t*(b[0]-a[0]),z=a[2]+t*(b[2]-a[2]);if(!vp_allowed(x,z,source))return 0;float h=vp_height(x,z,source);if(!isfinite(h)||(i&&fabsf(h-previous)>.8f*(length/steps)+.1f))return 0;previous=h;}return 1;
}
typedef struct {FPVPSource*source;FPADRecord*record;unsigned phase;} FPADAllowed;
static int fpad_allowed_result(FPADAllowed*c,float x,float z,int valid,unsigned flags,int ok){
 if(c->record){FPADRebuild*d=&c->record->rebuild;d->source_queries++;if(d->source_stored<FPAD_SOURCE_CAP)d->source_trace[d->source_stored++]=(FPADSourceQuery){x,z,(unsigned)valid,flags,c->phase,(unsigned)ok};else d->source_dropped++;if(!ok){d->source_denied++;if(!d->source_failure_seen){d->source_failure_seen=1;d->first_denied_valid=valid;d->first_denied_phase=c->phase;d->first_denied_flags=flags;d->first_denied_x=x;d->first_denied_z=z;}}}return ok;
}
static int fpad_allowed(float x,float z,void*opaque){
 FPADAllowed*c=opaque;const FPSurveyGrid*g=&c->source->geometry;float xx=floorf((x-g->ox)/g->step),zz=floorf((z-g->oz)/g->step);
 if(!isfinite(xx)||!isfinite(zz)||xx<0||zz<0||xx>=g->nx*16.f||zz>=g->nz*16.f)return fpad_allowed_result(c,x,z,0,0,0);
 unsigned ix=(unsigned)xx,iz=(unsigned)zz;size_t cell=((size_t)(iz>>4)*g->nx+(ix>>4))*256+(iz&15)*16+(ix&15);
 if(cell>(UINTPTR_MAX-g->flags)/4)return fpad_allowed_result(c,x,z,0,0,0);
 unsigned flags=read_u32((void*)(g->flags+cell*4),0);return fpad_allowed_result(c,x,z,1,flags,(flags&0x10001001u)==0x10001001u);
}
static int fpad_link(const float*a,const float*b,FPVPSource*source,int deck,FPADRecord*r,unsigned which){
 if(!r)return actual_link(a,b,source,deck);
 FPADLink*d=&r->rebuild.link[which];FPADAllowed observed={source,r,which+2};
 float length=hypotf(a[0]-b[0],a[2]-b[2]);d->length=length;
 if(deck){int ok=isfinite(length)&&length<=4.1f;d->reason=ok?8:1;return ok;}
 if(length>40.1f){d->reason=2;return 0;}
 float h=vp_height(a[0],a[2],source);if(fabsf(h-a[1])>1.f){d->reason=3;d->height=h;d->x=a[0];d->z=a[2];return 0;}
 h=vp_height(b[0],b[2],source);if(fabsf(h-b[1])>1.f){d->reason=4;d->height=h;d->x=b[0];d->z=b[2];return 0;}
 unsigned steps=(unsigned)ceilf(length);if(!steps)steps=1;float previous=vp_height(a[0],a[2],source);
 for(unsigned i=0;i<=steps;i++){
  float t=(float)i/steps,x=a[0]+t*(b[0]-a[0]),z=a[2]+t*(b[2]-a[2]);d->step=i;d->x=x;d->z=z;
  if(!fpad_allowed(x,z,&observed)){d->reason=5;return 0;}
  h=vp_height(x,z,source);d->height=h;d->previous=previous;
  if(!isfinite(h)){d->reason=6;return 0;}
  if(i&&fabsf(h-previous)>.8f*(length/steps)+.1f){d->reason=7;d->limit=.8f*(length/steps)+.1f;return 0;}
  previous=h;
 }d->reason=8;return 1;
}
static void actual_release_curve(FPActualCurve*c){
 /* Both deque buffers use the exact E4240 allocation-owner protocol read by
    C1D00. It reads only+08, never a vector count/capacity. No guessed free. */
 if(c->past.data)vp_native_free((FPVPNativeVector*)(void*)&c->past);
 if(c->future.data&&c->future.data!=c->past.data)vp_native_free((FPVPNativeVector*)(void*)&c->future);
}
typedef double*(*FPActualPose)(double*,const double*,const double*);
static FPActualPose actual_pose;
/*1524FA0 resolves entity-relative+48 into the cached WORLD destination+200.
  Its producer writes+200/204/208 and optional goal quaternion+20C..218. */
static int actual_destination(const FPActualContext*ctx,double goal[3]){
 if(!ctx||!readable(ctx->record,0x220)||((const unsigned char*)ctx->record)[0x38]!=2)return 0;
 float p[3];memcpy(p,(const char*)ctx->record+0x200,12);for(unsigned i=0;i<3;i++){if(!isfinite(p[i])||fabsf(p[i])>100000)return 0;goal[i]=p[i];}return 1;
}
static void actual_metadata(unsigned char*out,const unsigned char*base,const double*p,const double*d,const FPActualContext*ctx,int final){
 memcpy(out,base,48);_Alignas(16) double position[4]={p[0],p[1],p[2],0},direction[4]={d[0],d[1],d[2],0},pose[8];actual_pose(pose,position,direction);
 float transform[8];for(unsigned i=0;i<4;i++)transform[i]=(float)pose[i];for(unsigned i=0;i<3;i++)transform[4+i]=(float)p[i];transform[7]=0;
 if(final){float q[4];memcpy(q,(const char*)ctx->record+0x20c,16);float norm=0;for(unsigned i=0;i<4;i++)norm+=q[i]*q[i];if(isfinite(norm)&&norm>.99f&&norm<1.01f)memcpy(transform,q,16);}
 memcpy(out,transform,32); /* Opaque navigation/action bytes+20..2F untouched. */
}
static int actual_rebuild(void*owner,uint64_t uid,const FPActualContext*ctx){
 atomic_fetch_add(&actual_calls,1);uint64_t manual_generation=atomic_load(&actual_manual_generation);
 if(!atomic_load(&water_world_active)||!guest_context_base||!ctx||!readable(ctx->manager,0x370)||read_pointer(ctx->manager,0)!=guest_context_base+wb_refs[382]||!readable(ctx->record,12)||read_pointer(ctx->record,0)!=uid||!readable(owner,0x2e0)||read_pointer(owner,0)!=guest_context_base+wb_refs[357]){atomic_fetch_add(&actual_rejected[0],1);return 0;}
 void*node=actual_node(owner,uid);if(!node){atomic_fetch_add(&actual_rejected[1],1);return 0;}FPActualCurve*live=(FPActualCurve*)((char*)node+0x30),old;memcpy(&old,live,sizeof(old));
 double native_end[3],end[3];if(!actual_destination(ctx,end)){atomic_fetch_add(&actual_rejected[2],1);return 0;}unsigned char terminal[240]={0};int keep=0;if(!actual_end(&old,native_end,terminal,&keep)){atomic_fetch_add(&actual_rejected[2],1);return 0;}
 for(unsigned i=0;i<6;i++)if(!isfinite(old.pose[i])||fabs(old.pose[i])>100000){atomic_fetch_add(&actual_rejected[2],1);return 0;}
 FPVehicleContext physical={0,(void*)ctx->record,ctx->manager,0};float body[3];if(!vehicle_physical_position(&physical,body)){atomic_fetch_add(&actual_rejected[3],1);return 0;}
 unsigned epoch=atomic_load(&nature_world_epoch),revision=atomic_load(&bank_revision),world=atomic_load(&guest_graph_world),surface=atomic_load(&vp_surface_revision);
 AcquireSRWLockExclusive(&actual_lock);FPActualCache*c=actual_slot((uintptr_t)ctx->manager,uid,1);
 if(!c){ReleaseSRWLockExclusive(&actual_lock);atomic_fetch_add(&actual_rejected[10],1);return 0;}c->used=atomic_load(&actual_calls);int same=actual_same(c,owner,node,epoch,revision,world,surface,end);unsigned diagnostic_trigger=!same?1u:c->valid?2u:3u,diagnostic_valid=c->valid,diagnostic_failed=c->failed,diagnostic_checks=c->checks;
 if(same&&c->valid&&fabs(native_end[0]-end[0])<.02&&fabs(native_end[2]-end[2])<.02&&fabs(native_end[1]-c->goal[1])<.02){ReleaseSRWLockExclusive(&actual_lock);atomic_fetch_add(&actual_hits,1);return 1;}
 if(same&&c->failed==2&&hypotf(body[0]-c->body[0],body[2]-c->body[2])<32.f&&fabsf(body[1]-c->body[1])<3.f){ReleaseSRWLockExclusive(&actual_lock);return 0;}
 if(same&&c->failed&&hypotf(body[0]-c->body[0],body[2]-c->body[2])<1.f&&fabsf(body[1]-c->body[1])<.5f){unsigned check=c->checks;if(check<65)check=++c->checks;if(check!=1&&check!=4&&check!=16&&check!=64){ReleaseSRWLockExclusive(&actual_lock);return 0;}}
 uint64_t manual_origin=actual_manual_pending(uid,epoch,world);
 c->valid=0;ReleaseSRWLockExclusive(&actual_lock);
 /* Normal automatic driving preserves the native predictive curve origin.
    Only an explicit manual handoff selects the physical origin until published. */
 if(!manual_origin&&hypot(old.pose[0]-body[0],old.pose[2]-body[2])>6){actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,4);return 0;}
 const FPBankGraph*g=bank_layout();if(!g->valid||!g->curves_valid||!g->widths_valid||g->world!=world||g->revision!=revision){actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,5);return 0;}
 uintptr_t flags_grid=read_pointer(ctx->manager,0x348);unsigned diagnostic_grid_tag=fp_grid_tag(flags_grid),diagnostic_expected_tag=fp_grid_tag(atomic_load(&bridge_water_grid));atomic_store(&actual_grid_tag,diagnostic_grid_tag);atomic_store(&actual_expected_grid_tag,diagnostic_expected_tag);
 FPVPSource source={0};source.grid=(void*)read_pointer(ctx->manager,0x360);source.terrain=(void*)read_pointer(ctx->manager,0x368);
 if(flags_grid!=atomic_load(&bridge_water_grid)||!survey_grid((void*)flags_grid,&source.geometry)){actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,6);return 0;}
 float start[3]={manual_origin?body[0]:(float)old.pose[0],body[1],manual_origin?body[2]:(float)old.pose[2]},goal[3]={(float)end[0],(float)end[1],(float)end[2]};FPVPAnchor a,b;
 FPADRecord*diagnostic=NULL;
 if(!fpad_anchors_begin(g,start,goal,vp_height,&source,&a,&b,uid,(FPADMeta){epoch,revision,world,surface,diagnostic_grid_tag,diagnostic_expected_tag,diagnostic_trigger,diagnostic_valid,diagnostic_failed,diagnostic_checks,{(float)native_end[0],(float)native_end[1],(float)native_end[2]},(unsigned)old.future.count,(unsigned)old.past.count,{(float)old.pose[0],(float)old.pose[1],(float)old.pose[2]},{body[0],body[1],body[2]},(float)hypot(old.pose[0]-body[0],old.pose[2]-body[2]),manual_generation,manual_origin?1u:0u,manual_origin},&diagnostic)){actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,7);return 0;}
 source_graph_capture_selected(diagnostic,g,flags_grid,&source.geometry);
 unsigned wi=4;for(unsigned i=0;i<4;i++){unsigned zero=0;if(atomic_compare_exchange_strong(&vp_workspace_busy[i],&zero,1)){wi=i;break;}}
 if(wi==4){atomic_fetch_add(&actual_rejected[10],1);fpad_finish(diagnostic,FPAD_OUT_WORKSPACE,0);return 0;}FPVPWorkspace*w=&vp_workspaces[wi];FPVPPlan*plan=&w->plan;
 FPADAllowed observed_source={&source,diagnostic,1};int planned=vp_build(g,&a,&b,diagnostic?fpad_allowed:vp_allowed,diagnostic?(void*)&observed_source:(void*)&source,plan,w);fpad_plan(diagnostic,plan,w,planned,0);
 if(diagnostic&&diagnostic->source_snapshot.attempted){DWORD error=GetLastError();fpsg_recheck(&diagnostic->source_snapshot,flags_grid,&source.geometry,fpnf_native_read,NULL);
  if(epoch!=atomic_load(&nature_world_epoch)||revision!=atomic_load(&bank_revision)||world!=atomic_load(&guest_graph_world)||surface!=atomic_load(&vp_surface_revision)){diagnostic->source_snapshot.unstable=1;diagnostic->source_snapshot.valid=0;}SetLastError(error);}

 if(!planned||!plan->count){atomic_store(&vp_workspace_busy[wi],0);actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,8);fpad_finish(diagnostic,FPAD_OUT_PLAN,0);return 0;}
 if(!plan->bridges){atomic_store(&vp_workspace_busy[wi],0);actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,8);AcquireSRWLockExclusive(&actual_lock);c=actual_slot((uintptr_t)ctx->manager,uid,0);if(c)c->failed=2;ReleaseSRWLockExclusive(&actual_lock);atomic_fetch_add(&actual_outside,1);fpad_finish(diagnostic,FPAD_OUT_NO_BRIDGE,0);return 0;}
 unsigned geometry_detail=1;
 for(unsigned i=0;i<plan->count;i++){FPVPPoint*q=&plan->point[i];if(!q->bridge)q->y=vp_height(q->x,q->z,&source);if(!isfinite(q->y))goto geometry_failed;}
 fpad_plan(diagnostic,plan,w,planned,1);
 FPVPPoint*first=&plan->point[0],*last=&plan->point[plan->count-1];int start_bridge=vp_bridge(g,a.edge),goal_bridge=vp_bridge(g,b.edge);float connector_floor;
 int start_deck=start_bridge>=0&&fp_span_height_with_padding(&g->bridge[start_bridge].span,start[0],start[2],-1000000,0,&connector_floor)&&fabsf(connector_floor-body[1])<=3.f;
 int goal_deck=goal_bridge>=0&&fp_span_height_with_padding(&g->bridge[goal_bridge].span,goal[0],goal[2],-1000000,0,&connector_floor)&&fabsf(connector_floor-goal[1])<=.25f;
 float from[3]={start[0],start_deck?first->y:vp_height(start[0],start[2],&source),start[2]},entry[3]={first->x,first->y,first->z},exit[3]={last->x,last->y,last->z};
 if(diagnostic){FPADRebuild*d=&diagnostic->rebuild;memcpy(d->connector[0],from,12);memcpy(d->connector[1],entry,12);memcpy(d->connector[2],exit,12);memcpy(d->connector[3],goal,12);d->start_deck=start_deck;d->goal_deck=goal_deck;}
 geometry_detail=2;if(fabsf(from[1]-body[1])>3.f)goto geometry_failed;
 geometry_detail=3;if(diagnostic)diagnostic->rebuild.entry_checked=1;
 if(!fpad_link(from,entry,&source,start_deck,diagnostic,0))goto geometry_failed;if(diagnostic)diagnostic->rebuild.entry_ok=1;
 geometry_detail=4;if(diagnostic)diagnostic->rebuild.exit_checked=1;
 if(!fpad_link(exit,goal,&source,goal_deck,diagnostic,1))goto geometry_failed;if(diagnostic)diagnostic->rebuild.exit_ok=1;
 geometry_detail=5;
 if(!vp_add(plan,(FPVPPoint){goal[0],goal[2],goal[1],0}))goto geometry_failed;
 fpad_plan(diagnostic,plan,w,planned,1);
 geometry_detail=6;unsigned segments=keep?1:0;float px=from[0],pz=from[2],py=from[1];for(unsigned i=0;i<plan->count;i++){FPVPPoint*q=&plan->point[i];if(hypotf(q->x-px,q->z-pz)>.001f||fabsf(q->y-py)>.001f)segments++;px=q->x;pz=q->z;py=q->y;}
 if(diagnostic)diagnostic->rebuild.segments=segments;
 if(!segments||segments>FP_VP_POINTS)goto geometry_failed;
 geometry_detail=7;FPActualCurve fresh={0};memcpy(fresh.pose,old.pose,sizeof(fresh.pose));memcpy(fresh.metadata,old.metadata,48);fresh.pose[0]=from[0];fresh.pose[1]=from[1];fresh.pose[2]=from[2];FPActualIterator where={&fresh.future.data,0},inserted={0};actual_resize(&fresh.future,&inserted,&where,segments);
 if(fresh.future.count!=segments||!actual_deque_valid(&fresh.future)){actual_release_curve(&fresh);goto geometry_failed;}
 const FPActualDeque*original=old.future.count?&old.future:&old.past;unsigned char metadata[48];memcpy(metadata,old.metadata,48);
 double position[3]={from[0],from[1],from[2]};unsigned at=0;for(unsigned i=0;i<plan->count;i++){
  FPVPPoint*q=&plan->point[i];double next[3]={q->x,q->y,q->z},direction[3]={next[0]-position[0],next[1]-position[1],next[2]-position[2]};double length=sqrt(direction[0]*direction[0]+direction[1]*direction[1]+direction[2]*direction[2]);if(length<=.001)continue;
  for(unsigned j=0;j<3;j++)direction[j]/=length;unsigned char segment[240]={0},start_meta[48],end_meta[48];const void*end_metadata=(at+1==segments-(keep?1:0))?actual_row(original,original->count-1)+0xc0:metadata;
  actual_metadata(start_meta,metadata,position,direction,ctx,0);actual_metadata(end_meta,end_metadata,next,direction,ctx,at+1==segments-(keep?1:0));if(!at){memcpy(fresh.metadata,start_meta,48);for(unsigned j=0;j<3;j++)fresh.pose[3+j]=direction[j];}
  actual_line(segment,position,direction,start_meta,next,direction,end_meta);memcpy(actual_row(&fresh.future,at++),segment,240);memcpy(position,next,24);memcpy(metadata,end_meta,48);
 }
 if(keep){double final[3]={goal[0],goal[1],goal[2]},direction[3]={fresh.pose[3],fresh.pose[4],fresh.pose[5]};if(at){const unsigned char*last_segment=actual_row(&fresh.future,at-1);memcpy(direction,last_segment+0x50,24);}
 memcpy(terminal+8,final,24);memcpy(terminal+0x38,final,24);unsigned char meta[48];actual_metadata(meta,terminal+0x90,final,direction,ctx,1);memcpy(terminal+0x90,meta,48);float q[4];memcpy(q,meta,16);double heading[3]={2.*(q[0]*q[2]+q[3]*q[1]),2.*(q[1]*q[2]-q[3]*q[0]),1.-2.*(q[0]*q[0]+q[1]*q[1])};memcpy(terminal+0x20,heading,24);memcpy(terminal+0x50,heading,24);actual_metadata(meta,terminal+0xc0,final,direction,ctx,1);memcpy(terminal+0xc0,meta,48);memcpy(actual_row(&fresh.future,at++),terminal,240);}
 double latest_goal[3];int destination_current=actual_destination(ctx,latest_goal)&&!memcmp(latest_goal,end,24);
 if(manual_generation!=atomic_load(&actual_manual_generation)||!destination_current||at!=segments||!atomic_load(&water_world_active)||epoch!=atomic_load(&nature_world_epoch)||revision!=atomic_load(&bank_revision)||world!=atomic_load(&guest_graph_world)||surface!=atomic_load(&vp_surface_revision)||memcmp(live,&old,sizeof(old))){actual_release_curve(&fresh);atomic_store(&vp_workspace_busy[wi],0);atomic_fetch_add(&actual_rejected[11],1);fpad_finish(diagnostic,FPAD_OUT_PUBLICATION,0);return 0;}
 AcquireSRWLockExclusive(&actual_lock);c=actual_slot((uintptr_t)ctx->manager,uid,1);
 if(manual_generation!=atomic_load(&actual_manual_generation)){ReleaseSRWLockExclusive(&actual_lock);actual_release_curve(&fresh);atomic_store(&vp_workspace_busy[wi],0);atomic_fetch_add(&actual_rejected[11],1);fpad_finish(diagnostic,FPAD_OUT_PUBLICATION,1);return 0;}
 if(!c){ReleaseSRWLockExclusive(&actual_lock);actual_release_curve(&fresh);atomic_store(&vp_workspace_busy[wi],0);atomic_fetch_add(&actual_rejected[10],1);fpad_finish(diagnostic,FPAD_OUT_CACHE,0);return 0;}
 c->valid=0;c->failed=0;c->manager=(uintptr_t)ctx->manager;c->uid=uid;c->owner=(uintptr_t)owner;c->node=(uintptr_t)node;c->epoch=epoch;c->revision=revision;c->world=world;c->surface=surface;c->used=atomic_load(&actual_calls);memcpy(c->goal,goal,12);memcpy(c->body,body,12);
 actual_manual_applied(uid,epoch,world,manual_origin);
 memcpy(live,&fresh,sizeof(fresh));c->valid=1;ReleaseSRWLockExclusive(&actual_lock);atomic_store(&actual_last_points,plan->count);atomic_store(&vp_workspace_busy[wi],0);actual_release_curve(&old);atomic_fetch_add(&actual_commits,1);atomic_fetch_add(&actual_segments,segments);fpad_finish(diagnostic,FPAD_OUT_COMMITTED,0);return 1;
geometry_failed:
 atomic_store(&vp_workspace_busy[wi],0);actual_failure(ctx,uid,owner,node,epoch,revision,world,surface,end,body,9);fpad_finish(diagnostic,FPAD_OUT_GEOMETRY,geometry_detail);return 0;
}
static __attribute__((unused)) void*actual_curve_sample(void*owner,float*out,uint64_t uid,const float*distance,const FPActualContext*ctx){
 actual_rebuild(owner,uid,ctx);return actual_sample(owner,out,uid,distance);
}
static float actual_curve_floor(const float*xz,const FPVehicleContext*ctx,float original){
 if(!atomic_load(&water_world_active)||!xz||!isfinite(xz[0])||!isfinite(xz[1])||!ctx||!readable(ctx->manager,0x370)||!readable(ctx->record,12)||!readable(ctx->position,12)||read_pointer(ctx->manager,0)!=guest_context_base+wb_refs[382])return original;
 uint64_t uid=read_pointer(ctx->record,0);float position[3];memcpy(position,ctx->position,12);if(!isfinite(position[1])||fabsf(position[0]-xz[0])>.02f||fabsf(position[2]-xz[1])>.02f)return original;
 AcquireSRWLockShared(&actual_lock);FPActualCache*c=actual_slot((uintptr_t)ctx->manager,uid,0);int owned=c&&c->valid&&c->epoch==atomic_load(&nature_world_epoch)&&c->revision==atomic_load(&bank_revision)&&c->world==atomic_load(&guest_graph_world)&&c->surface==atomic_load(&vp_surface_revision);ReleaseSRWLockShared(&actual_lock);if(!owned)return original;
 const FPSpanSnapshot*sp=cached_spans();for(unsigned i=0;i<sp->count;i++){float floor;if(cached_span_height(sp,i,position[0],position[2],-1000000,&floor)&&fabsf(floor-position[1])<.05f){atomic_fetch_add(&actual_floors,1);return floor;}}return original;
}
/* Captured live151ECD0 caller1521E47: R13=CarAI manager,R12=current record.
   The old151EDB8 caller1526CF5 was only collision prediction, after steering. */
static _Atomic unsigned actual_direction_calls,actual_direction_contexts;
static void*actual_curve_direction(void*physics,float*out,uint64_t uid,const float*distance,const FPActualContext*ctx){
 if(FP_HYBRID_STOCK_GROUND)return actual_direction_original(physics,out,uid,distance);
 atomic_fetch_add(&actual_direction_calls,1);
 if(ctx&&readable(ctx->manager,0x370)&&read_pointer(ctx->manager,0)==guest_context_base+wb_refs[382]&&readable(ctx->record,12)&&read_pointer(ctx->record,0)==uid&&readable(physics,0x2d0)){
  uintptr_t buckets=read_pointer(physics,0x2b8);uint64_t count=read_pointer(physics,0x2c0);
  if(count&&count<=65536&&readable((void*)buckets,count*8)){
   uintptr_t sentinel=buckets+(actual_uid_hash(uid)%count)*8,node=read_pointer((void*)sentinel,0);
   for(unsigned i=0;i<64&&node!=sentinel;i++){
    if(!readable((void*)node,0xa8))break;
    if(read_pointer((void*)node,0x10)==uid){
     uint64_t path=read_pointer((void*)node,0x20);void*owner=(void*)read_pointer((void*)node,0xa0);
     if(path==uid){atomic_fetch_add(&actual_direction_contexts,1);actual_rebuild(owner,path,ctx);}break;
    }node=read_pointer((void*)node,0);
   }
  }
 }
 return actual_direction_original(physics,out,uid,distance);
}
static PRUNTIME_FUNCTION actual_curve_table;
static int register_actual_curve(unsigned char*page){
 /* Original four arguments plus one borrowed caller context. All native
    arguments and the returned output pointer pass through exactly once. */
 const unsigned char bytes[]={0x48,0x83,0xec,0x48,0x4c,0x89,0x6c,0x24,0x30,0x4c,0x89,0x64,0x24,0x38,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x20,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0,0x48,0x83,0xc4,0x48,0xc3};
 memcpy(page+10304,bytes,sizeof(bytes));uintptr_t fn=(uintptr_t)&actual_curve_direction;memcpy(page+10330,&fn,8);
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+10368);*t=(RUNTIME_FUNCTION){10304,10344,10384};const unsigned char unwind[]={1,4,1,0,4,0x82,0,0};memcpy(page+10384,unwind,8);if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;actual_curve_table=t;return 1;
}
static const unsigned char wb_direction_provider_guard[3][41]={{64,83,72,131,236,48,65,15,40,1,72,139,218,72,139,73,8,76,141,76,36,32,15,41,68,36,32,232,208,164,179,254,72,139,195,72,131,196,48,91,195},{64,83,72,131,236,48,65,15,40,1,72,139,218,72,139,73,8,76,141,76,36,32,15,41,68,36,32,232,16,161,179,254,72,139,195,72,131,196,48,91,195},{64,83,72,131,236,48,65,15,40,1,72,139,218,72,139,73,8,76,141,76,36,32,15,41,68,36,32,232,96,198,179,254,72,139,195,72,131,196,48,91,195}};
#define direction_provider_guard (wb_direction_provider_guard[wb_version])

static const unsigned char wb_direction_sampler_guard[3][293]={{72,137,92,36,8,72,137,116,36,16,87,72,131,236,80,72,139,217,73,139,241,77,139,216,73,139,192,72,247,208,73,193,227,18,76,3,216,72,139,250,73,139,195,51,210,72,193,232,31,73,51,195,76,107,200,21,73,139,193,72,193,232,11,73,51,193,72,107,200,65,72,139,193,72,193,232,22,72,51,193,139,192,72,247,179,192,2,0,0,72,139,131,184,2,0,0,72,139,12,208,76,141,12,208,73,59,201,116,17,15,31,0,76,59,65,16,116,37,72,139,9,73,59,201,117,242,15,40,5,11,224,158,2,72,139,199,15,17,7,72,139,92,36,96,72,139,116,36,104,72,131,196,80,95,195,15,16,6,76,141,76,36,32,76,139,65,32,72,141,84,36,48,72,139,137,160,0,0,0,15,41,68,36,32,232,163,222,255,255,15,40,92,36,48,72,139,199,15,40,37,196,223,158,2,15,40,195,72,139,92,36,96,15,40,211,72,139,116,36,104,15,40,204,15,198,211,255,15,89,212,15,198,195,201,15,89,196,15,198,204,201,15,89,203,15,88,219,15,92,200,15,40,195,15,198,195,201,15,198,201,201,15,88,209,15,89,194,15,198,210,201,15,89,211,15,92,208,15,198,210,201,15,88,212,15,17,23,72,131,196,80,95,195},{72,137,92,36,8,72,137,116,36,16,87,72,131,236,80,72,139,217,73,139,241,77,139,216,73,139,192,72,247,208,73,193,227,18,76,3,216,72,139,250,73,139,195,51,210,72,193,232,31,73,51,195,76,107,200,21,73,139,193,72,193,232,11,73,51,193,72,107,200,65,72,139,193,72,193,232,22,72,51,193,139,192,72,247,179,192,2,0,0,72,139,131,184,2,0,0,72,139,12,208,76,141,12,208,73,59,201,116,17,15,31,0,76,59,65,16,116,37,72,139,9,73,59,201,117,242,15,40,5,235,223,158,2,72,139,199,15,17,7,72,139,92,36,96,72,139,116,36,104,72,131,196,80,95,195,15,16,6,76,141,76,36,32,76,139,65,32,72,141,84,36,48,72,139,137,160,0,0,0,15,41,68,36,32,232,163,222,255,255,15,40,92,36,48,72,139,199,15,40,37,164,223,158,2,15,40,195,72,139,92,36,96,15,40,211,72,139,116,36,104,15,40,204,15,198,211,255,15,89,212,15,198,195,201,15,89,196,15,198,204,201,15,89,203,15,88,219,15,92,200,15,40,195,15,198,195,201,15,198,201,201,15,88,209,15,89,194,15,198,210,201,15,89,211,15,92,208,15,198,210,201,15,88,212,15,17,23,72,131,196,80,95,195},{72,137,92,36,8,72,137,116,36,16,87,72,131,236,80,72,139,217,73,139,241,77,139,216,73,139,192,72,247,208,73,193,227,18,76,3,216,72,139,250,73,139,195,51,210,72,193,232,31,73,51,195,76,107,200,21,73,139,193,72,193,232,11,73,51,193,72,107,200,65,72,139,193,72,193,232,22,72,51,193,139,192,72,247,179,192,2,0,0,72,139,131,184,2,0,0,72,139,12,208,76,141,12,208,73,59,201,116,17,15,31,0,76,59,65,16,116,37,72,139,9,73,59,201,117,242,15,40,5,123,191,158,2,72,139,199,15,17,7,72,139,92,36,96,72,139,116,36,104,72,131,196,80,95,195,15,16,6,76,141,76,36,32,76,139,65,32,72,141,84,36,48,72,139,137,160,0,0,0,15,41,68,36,32,232,163,222,255,255,15,40,92,36,48,72,139,199,15,40,37,52,191,158,2,15,40,195,72,139,92,36,96,15,40,211,72,139,116,36,104,15,40,204,15,198,211,255,15,89,212,15,198,195,201,15,89,196,15,198,204,201,15,89,203,15,88,219,15,92,200,15,40,195,15,198,195,201,15,198,201,201,15,88,209,15,89,194,15,198,210,201,15,89,211,15,92,208,15,198,210,201,15,88,212,15,17,23,72,131,196,80,95,195}};
#define direction_sampler_guard (wb_direction_sampler_guard[wb_version])


static const unsigned char wb_actual_destination_guard[3][655]={{72,139,196,83,86,87,72,129,236,144,0,0,0,15,41,112,200,72,139,242,15,41,120,184,68,15,41,72,152,72,137,104,32,76,137,112,224,76,139,241,76,137,120,216,69,15,182,248,232,59,253,255,255,76,139,70,64,51,237,137,174,72,1,0,0,15,87,246,243,15,16,70,80,15,87,255,15,18,118,72,15,22,240,68,15,16,78,84,77,133,192,116,73,73,139,190,0,3,0,0,72,141,148,36,192,0,0,0,72,139,207,232,92,60,236,254,72,141,143,40,4,0,0,232,192,10,182,254,68,139,132,36,192,0,0,0,72,141,84,36,32,72,139,207,232,107,97,236,254,72,141,143,40,4,0,0,232,47,11,182,254,15,88,116,36,48,128,126,21,2,117,31,128,126,101,1,117,25,243,15,16,134,56,1,0,0,15,87,246,15,18,182,48,1,0,0,69,15,87,201,15,22,240,135,174,116,2,0,0,15,182,70,56,132,192,116,18,60,4,117,4,133,237,117,10,128,126,58,0,117,4,50,219,235,2,179,1,68,15,41,68,36,80,69,132,255,72,139,172,36,200,0,0,0,76,139,188,36,128,0,0,0,116,11,243,68,15,16,5,243,35,215,1,235,9,243,68,15,16,5,44,37,215,1,73,139,190,40,3,0,0,72,139,6,72,137,132,36,176,0,0,0,72,139,79,8,72,129,193,224,2,0,0,72,131,121,8,0,116,25,76,141,132,36,184,0,0,0,72,141,148,36,176,0,0,0,232,171,207,181,254,132,192,117,7,73,139,190,32,3,0,0,76,139,180,36,136,0,0,0,15,87,192,65,15,194,193,0,15,80,192,131,248,15,116,117,132,219,117,72,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,40,15,16,134,12,2,0,0,65,15,194,193,0,15,80,192,131,248,15,117,20,243,15,16,134,28,2,0,0,65,15,46,192,122,6,15,132,170,0,0,0,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,68,15,41,76,36,32,15,41,116,36,48,255,144,144,0,0,0,235,86,132,219,117,48,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,16,243,15,16,134,28,2,0,0,65,15,46,192,122,2,116,77,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,102,15,127,116,36,32,255,144,136,0,0,0,15,19,182,0,2,0,0,15,18,246,243,15,17,182,8,2,0,0,68,15,19,142,12,2,0,0,68,15,23,142,20,2,0,0,243,68,15,17,134,28,2,0,0,68,15,40,68,36,80,15,40,116,36,112,15,40,124,36,96,68,15,40,76,36,64,72,129,196,144,0,0,0,95,94,91,195},{72,139,196,83,86,87,72,129,236,144,0,0,0,15,41,112,200,72,139,242,15,41,120,184,68,15,41,72,152,72,137,104,32,76,137,112,224,76,139,241,76,137,120,216,69,15,182,248,232,59,253,255,255,76,139,70,64,51,237,137,174,72,1,0,0,15,87,246,243,15,16,70,80,15,87,255,15,18,118,72,15,22,240,68,15,16,78,84,77,133,192,116,73,73,139,190,0,3,0,0,72,141,148,36,192,0,0,0,72,139,207,232,204,58,236,254,72,141,143,40,4,0,0,232,0,7,182,254,68,139,132,36,192,0,0,0,72,141,84,36,32,72,139,207,232,219,95,236,254,72,141,143,40,4,0,0,232,111,7,182,254,15,88,116,36,48,128,126,21,2,117,31,128,126,101,1,117,25,243,15,16,134,56,1,0,0,15,87,246,15,18,182,48,1,0,0,69,15,87,201,15,22,240,135,174,116,2,0,0,15,182,70,56,132,192,116,18,60,4,117,4,133,237,117,10,128,126,58,0,117,4,50,219,235,2,179,1,68,15,41,68,36,80,69,132,255,72,139,172,36,200,0,0,0,76,139,188,36,128,0,0,0,116,11,243,68,15,16,5,243,33,215,1,235,9,243,68,15,16,5,44,35,215,1,73,139,190,40,3,0,0,72,139,6,72,137,132,36,176,0,0,0,72,139,79,8,72,129,193,224,2,0,0,72,131,121,8,0,116,25,76,141,132,36,184,0,0,0,72,141,148,36,176,0,0,0,232,235,203,181,254,132,192,117,7,73,139,190,32,3,0,0,76,139,180,36,136,0,0,0,15,87,192,65,15,194,193,0,15,80,192,131,248,15,116,117,132,219,117,72,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,40,15,16,134,12,2,0,0,65,15,194,193,0,15,80,192,131,248,15,117,20,243,15,16,134,28,2,0,0,65,15,46,192,122,6,15,132,170,0,0,0,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,68,15,41,76,36,32,15,41,116,36,48,255,144,144,0,0,0,235,86,132,219,117,48,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,16,243,15,16,134,28,2,0,0,65,15,46,192,122,2,116,77,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,102,15,127,116,36,32,255,144,136,0,0,0,15,19,182,0,2,0,0,15,18,246,243,15,17,182,8,2,0,0,68,15,19,142,12,2,0,0,68,15,23,142,20,2,0,0,243,68,15,17,134,28,2,0,0,68,15,40,68,36,80,15,40,116,36,112,15,40,124,36,96,68,15,40,76,36,64,72,129,196,144,0,0,0,95,94,91,195},{72,139,196,83,86,87,72,129,236,144,0,0,0,15,41,112,200,72,139,242,15,41,120,184,68,15,41,72,152,72,137,104,32,76,137,112,224,76,139,241,76,137,120,216,69,15,182,248,232,59,253,255,255,76,139,70,64,51,237,137,174,72,1,0,0,15,87,246,243,15,16,70,80,15,87,255,15,18,118,72,15,22,240,68,15,16,78,84,77,133,192,116,73,73,139,190,0,3,0,0,72,141,148,36,192,0,0,0,72,139,207,232,236,93,236,254,72,141,143,40,4,0,0,232,80,44,182,254,68,139,132,36,192,0,0,0,72,141,84,36,32,72,139,207,232,251,130,236,254,72,141,143,40,4,0,0,232,191,44,182,254,15,88,116,36,48,128,126,21,2,117,31,128,126,101,1,117,25,243,15,16,134,56,1,0,0,15,87,246,15,18,182,48,1,0,0,69,15,87,201,15,22,240,135,174,116,2,0,0,15,182,70,56,132,192,116,18,60,4,117,4,133,237,117,10,128,126,58,0,117,4,50,219,235,2,179,1,68,15,41,68,36,80,69,132,255,72,139,172,36,200,0,0,0,76,139,188,36,128,0,0,0,116,11,243,68,15,16,5,75,39,215,1,235,9,243,68,15,16,5,132,40,215,1,73,139,190,40,3,0,0,72,139,6,72,137,132,36,176,0,0,0,72,139,79,8,72,129,193,224,2,0,0,72,131,121,8,0,116,25,76,141,132,36,184,0,0,0,72,141,148,36,176,0,0,0,232,59,241,181,254,132,192,117,7,73,139,190,32,3,0,0,76,139,180,36,136,0,0,0,15,87,192,65,15,194,193,0,15,80,192,131,248,15,116,117,132,219,117,72,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,40,15,16,134,12,2,0,0,65,15,194,193,0,15,80,192,131,248,15,117,20,243,15,16,134,28,2,0,0,65,15,46,192,122,6,15,132,170,0,0,0,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,68,15,41,76,36,32,15,41,116,36,48,255,144,144,0,0,0,235,86,132,219,117,48,243,15,16,134,8,2,0,0,15,18,190,0,2,0,0,15,22,248,15,194,254,0,15,80,199,131,224,7,60,7,117,16,243,15,16,134,28,2,0,0,65,15,46,192,122,2,116,77,72,139,22,76,141,68,36,32,198,70,56,1,65,15,40,216,72,139,7,72,139,207,102,15,127,116,36,32,255,144,136,0,0,0,15,19,182,0,2,0,0,15,18,246,243,15,17,182,8,2,0,0,68,15,19,142,12,2,0,0,68,15,23,142,20,2,0,0,243,68,15,17,134,28,2,0,0,68,15,40,68,36,80,15,40,116,36,112,15,40,124,36,96,68,15,40,76,36,64,72,129,196,144,0,0,0,95,94,91,195}};
#define actual_destination_guard (wb_actual_destination_guard[wb_version])

static const unsigned char wb_actual_pose_guard[3][118]={{72,137,92,36,8,87,72,129,236,192,0,0,0,102,15,111,5,43,254,36,3,72,139,218,15,41,68,36,32,72,141,84,36,32,15,87,192,72,139,249,72,141,76,36,96,242,15,17,68,36,48,232,24,133,101,1,72,139,208,72,141,76,36,64,232,219,127,101,1,15,40,0,15,40,72,16,72,139,199,15,17,7,15,40,3,15,17,79,16,15,40,75,16,72,139,156,36,208,0,0,0,15,17,71,32,15,17,79,48,72,129,196,192,0,0,0,95,195},{72,137,92,36,8,87,72,129,236,192,0,0,0,102,15,111,5,235,255,36,3,72,139,218,15,41,68,36,32,72,141,84,36,32,15,87,192,72,139,249,72,141,76,36,96,242,15,17,68,36,48,232,216,136,101,1,72,139,208,72,141,76,36,64,232,155,131,101,1,15,40,0,15,40,72,16,72,139,199,15,17,7,15,40,3,15,17,79,16,15,40,75,16,72,139,156,36,208,0,0,0,15,17,71,32,15,17,79,48,72,129,196,192,0,0,0,95,195},{72,137,92,36,8,87,72,129,236,192,0,0,0,102,15,111,5,203,223,36,3,72,139,218,15,41,68,36,32,72,141,84,36,32,15,87,192,72,139,249,72,141,76,36,96,242,15,17,68,36,48,232,136,99,101,1,72,139,208,72,141,76,36,64,232,75,94,101,1,15,40,0,15,40,72,16,72,139,199,15,17,7,15,40,3,15,17,79,16,15,40,75,16,72,139,156,36,208,0,0,0,15,17,71,32,15,17,79,48,72,129,196,192,0,0,0,95,195}};
#define actual_pose_guard (wb_actual_pose_guard[wb_version])

static int actual_layout_valid(uintptr_t base){
 return !memcmp((void*)(base+wb_refs[246]),actual_destination_guard,sizeof(actual_destination_guard))&&!memcmp((void*)(base+wb_refs[9]),actual_pose_guard,sizeof(actual_pose_guard))&&!memcmp((void*)(base+wb_refs[236]),direction_provider_guard,sizeof(direction_provider_guard))&&!memcmp((void*)(base+wb_refs[26]),direction_sampler_guard,sizeof(direction_sampler_guard))&&!memcmp((void*)(base+wb_refs[238]),actual_provider_guard,sizeof(actual_provider_guard))&&!memcmp((void*)(base+wb_refs[25]),actual_sample_guard,sizeof(actual_sample_guard))&&!memcmp((void*)(base+wb_refs[15]),actual_line_guard,sizeof(actual_line_guard))&&!memcmp((void*)(base+wb_refs[28]),actual_resize_guard,sizeof(actual_resize_guard))&&!memcmp((void*)(base+wb_refs[71]),actual_map_guard,sizeof(actual_map_guard));
}

