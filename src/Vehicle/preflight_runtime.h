/* Selection-screen proof work. Native query/result storage is never edited. */
#include "Integration/preflight_route.h"
typedef struct {uint64_t serial,uid;uintptr_t grid,local;unsigned epoch,world,count;uint32_t source,goals[64];} FPHPInput;
static SRWLOCK fphp_lock=SRWLOCK_INIT;
static FPHPInput fphp_input,fphp_active;
static FPHPRoute fphp_route;

static _Thread_local uint64_t fphp_ui_serial,fphp_ui_uid;
static _Atomic uint64_t fphp_wanted,fphp_ui_deadline;
static _Atomic unsigned fphp_status,fphp_waiting,fphp_report_reason,fphp_captures,fphp_ticks,fphp_last_outcome,fphp_last_reason,fphp_report_ground,fphp_report_goal;
static unsigned fphp_initialized,fphp_started;
static _Atomic unsigned fphp_result_epoch,fphp_result_world,fphp_result_revision,fphp_result_surface;
static _Atomic uint64_t fphp_result_deadline;
static uint64_t fphp_started_at;
static void fphp_outcome(unsigned reason){
 static _Atomic unsigned reports;
 if(atomic_fetch_add(&reports,1)>=64)return;
 char text[192];
 snprintf(text,sizeof(text),"Ranger reachability %s reason=%u%s ground=%u goal=%u waiting=%u\r\n",
     reason?"failed":"approved",reason,reason==6+FPH_NO_ROUTE?" no-route":"",
     atomic_load(&fphp_report_ground),atomic_load(&fphp_report_goal),atomic_load(&fphp_waiting));
 failure_log_line(text);
}
static void fphp_fail(unsigned reason){fphp_outcome(reason);atomic_store(&fphp_report_reason,reason);atomic_store(&fphp_last_reason,reason);atomic_store(&fphp_last_outcome,3);atomic_store(&fphp_status,3);}
static int fphp_command(const char*value){
 unsigned a,b,c,d,e,f,g,h,i,j,k,l;int end=0;
 if(sscanf(value,"P2 DRIVER %u %u %u %u%n",&a,&b,&c,&d,&end)==4&&!value[end]){
  char line[192];snprintf(line,sizeof(line),"FP215H19 driver editor_active=%u editor_ticks=%u hud_ticks=%u suppressed_hud=%u\r\n",a,b,c,d);startup_log_line(line);return 1;
 }
 end=0;
 if(sscanf(value,"P2 TASK %u %u %u %u %u %u %u %u %u %u %u %u%n",&a,&b,&c,&d,&e,&f,&g,&h,&i,&j,&k,&l,&end)==12&&!value[end]){
  char line[384];snprintf(line,sizeof(line),"FP215H19 task installed=%u gate_calls=%u queued=%u started=%u ground_callbacks=%u approved=%u blocked=%u cancelled=%u dead=%u advances=%u waiting=%u active=%u\r\n",a,b,c,d,e,f,g,h,i,j,k,l);startup_log_line(line);return 1;
 }
 unsigned long long serial,uid;int used=0;
 if(sscanf(value,"P1 OPEN %llu %llx%n",&serial,&uid,&used)==2&&!value[used]&&serial&&uid){
  fphp_ui_serial=serial;fphp_ui_uid=uid;atomic_store(&fphp_ui_deadline,FPHV_NOW()+30000);atomic_store(&fphp_status,1);atomic_store(&fphp_report_reason,0);
  AcquireSRWLockExclusive(&fphp_lock);fphp_input=(FPHPInput){0};ReleaseSRWLockExclusive(&fphp_lock);atomic_store(&fphp_wanted,serial);return 1;
 }
 if(!strcmp(value,"P1 CLOSE")){fphp_ui_serial=fphp_ui_uid=0;AcquireSRWLockShared(&fphp_lock);unsigned captured=fphp_input.serial==atomic_load(&fphp_wanted);ReleaseSRWLockShared(&fphp_lock);if(!captured){fphp_fail(1);}return 1;}
 if(!strcmp(value,"P1 CANCEL")){fphp_ui_serial=fphp_ui_uid=0;atomic_store(&fphp_wanted,0);atomic_store(&fphp_status,0);atomic_store(&fphp_waiting,0);return 1;}return 0;
}
static uintptr_t fphp_submit(void*grid,uintptr_t out,const void*raw,void*owner){
 /* Guarded caller 6B282C still holds its query manager in R15. The request's
    native cookie is the source UID (6B24D8,6B281E,6B2828). */
 if(fphp_ui_serial&&fphp_ui_uid&&readable(raw,sizeof(FPGNativeRequest))&&readable(owner,0x340)){
  FPGNativeRequest request;memcpy(&request,raw,sizeof(request));FPHPInput in={0};
  if(request.mode==0&&request.profile==16&&request.cookie==fphp_ui_uid&&read_pointer(owner,0x328)==(uintptr_t)grid&&request.source.count==1&&request.source.capacity>=1&&request.destination.count&&request.destination.count<=64&&request.destination.capacity>=request.destination.count&&readable(request.source.data,4)&&readable(request.destination.data,(size_t)request.destination.count*4)){
   atomic_fetch_add(&fphp_captures,1);in.serial=fphp_ui_serial;in.uid=fphp_ui_uid;in.grid=(uintptr_t)grid;in.local=read_pointer(owner,0x338);in.epoch=atomic_load(&nature_world_epoch);in.world=atomic_load(&guest_graph_world);in.count=(unsigned)request.destination.count;memcpy(&in.source,request.source.data,4);memcpy(in.goals,request.destination.data,in.count*4);
   AcquireSRWLockExclusive(&fphp_lock);if(atomic_load(&fphp_wanted)==in.serial)fphp_input=in;ReleaseSRWLockExclusive(&fphp_lock);
  }
 }
 return observe_reach_submit(grid,out,raw);
}
static void fphp_cancel(void){
 if(!fphp_started)return;
 if(fphp_active.epoch==atomic_load(&nature_world_epoch)&&fphp_active.world==atomic_load(&guest_graph_world))fps_cancel(&fphp_route.session);
 else fps_abandon(&fphp_route.session);
 fphp_started=0;atomic_store(&fphp_waiting,0);
}
static int fphp_bridges(const FPBankGraph*g,const FPHVProofSet*p,FPHIdentity id,FPHBridge*out,unsigned char*eligible){
 FPHNode *nodes=prepare_work.nodes;nodes[0]=(FPHNode){.id=1};nodes[1]=(FPHNode){.id=2};unsigned nodes_count=2;
 if(!g->valid||!g->bridges||g->bridges>FPH_SPANS)return 0;
 memset(eligible,0,FPH_NODES);eligible[0]=eligible[1]=1;
 for(unsigned i=0;i<g->bridges;i++){
  const FPRouteEdge*b=&g->bridge[i];const FPSpan*s=&b->span;const FPHVProof*proof=NULL;
  for(unsigned j=0;j<p->count;j++)if(fphv_span_equal(s,&p->proof[j].span)){if(proof)return 0;proof=&p->proof[j];}
  if(!proof)return 0;double dx=s->bx-s->ax,dz=s->bz-s->az,len=hypot(dx,dz);if(len<.5)return 0;
  unsigned ea=fphv_junction_degree(g,b->a)==1,eb=fphv_junction_degree(g,b->b)==1;if(proof->extend[0]!=ea||proof->extend[1]!=eb)return 0;
  uint64_t aid=3+2*i,bid=4+2*i;
  for(unsigned j=0;j<i;j++){if(g->bridge[j].a==b->a)aid=out[j].a.id;if(g->bridge[j].b==b->a)aid=out[j].b.id;if(g->bridge[j].a==b->b)bid=out[j].a.id;if(g->bridge[j].b==b->b)bid=out[j].b.id;}
  FPHNode a={aid,s->ax-ea*2.5*dx/len,proof->bank_y[0],s->az-ea*2.5*dz/len},z={bid,s->bx+eb*2.5*dx/len,proof->bank_y[1],s->bz+eb*2.5*dz/len};
  out[i]=(FPHBridge){.id=100+i,.a=a,.b=z,.half_width=s->half_width,.state=proof->state,.directions=3,.identity=id};
  int ai=fph_add(nodes,&nodes_count,a),bi=fph_add(nodes,&nodes_count,z);if(ai<0||bi<0)return 0;eligible[ai]=(unsigned char)ea;eligible[bi]=(unsigned char)eb;
 }return 1;
}
static void fphp_prepare(void*local_service){
 uint64_t wanted=atomic_load(&fphp_wanted);if(wanted!=fphp_active.serial){
  fphp_cancel();AcquireSRWLockShared(&fphp_lock);FPHPInput in=fphp_input;ReleaseSRWLockShared(&fphp_lock);
  if(!wanted||in.serial!=wanted||in.local!=(uintptr_t)local_service)return;
  fphp_active=in;fphp_started_at=FPHV_NOW();fphp_started=1;fphp_route.session.valid=0;
  if(!fphp_initialized){fps_init(&fphp_route.session);fphp_adapter_init(&fphp_target_set,&fphp_route.session,&fphv_ground_native);fphp_initialized=1;}
 }
 if(!fphp_started||fphp_active.local!=(uintptr_t)local_service)return;
 atomic_fetch_add(&fphp_ticks,1);
 if(atomic_load(&fphp_status)!=1){fphp_cancel();return;}
 FPHPInput*in=&fphp_active;const FPBankGraph*g=bank_layout();unsigned reason=0;FPSurveyGrid geometry;
 if(in->epoch!=atomic_load(&nature_world_epoch)||in->world!=atomic_load(&guest_graph_world)){fphp_fail(9);fphp_cancel();return;}
 if(FPHV_NOW()-fphp_started_at>30000)reason=2;
 else if(!readable((void*)in->grid,0x828)||!survey_grid((void*)in->grid,&geometry))reason=3;
 if(reason){fphp_fail(reason);fphp_cancel();return;}
 unsigned revision=read_u32((void*)in->grid,0x824);atomic_store(&fphv_proof_grid,in->grid);atomic_store(&fphv_proof_native_revision,revision);
 FPHIdentity id={in->world,in->epoch,atomic_load(&bank_revision),atomic_load(&vp_surface_revision),in->serial,16,in->uid};
 if(!fphp_route.session.valid){
  const FPHVProofSet *proof=prepare_proofs();
  if(!proof->valid||proof->world!=id.world||proof->epoch!=id.epoch||proof->revision!=id.revision||proof->grid!=in->grid||proof->native_revision!=revision){atomic_store(&fphp_waiting,1);atomic_store(&fphv_proof_needed,1);return;}
  fphv_background_refresh(proof);atomic_store(&fphp_waiting,0);FPHBridge *bridges=prepare_work.edges;unsigned char eligible[FPH_NODES];
  if(!fphp_bridges(g,proof,id,bridges,eligible)||!fphp_route_begin(&fphp_route,id,revision,in->source,in->goals,1,bridges,g->bridges,eligible,geometry.ox,geometry.oz,geometry.step,geometry.nx,geometry.nz)){fphp_fail(4);fphp_cancel();return;}
 }
 /* The goal node represents ANY native foundation arrival cell. It is a
    terminal permission set, never a ground source or a driving waypoint. */
 if(!fphp_target_set.count||fphp_target_set.goals!=in->goals)fphp_target_set=(FPHPSet){.native=&fphv_ground_native,.goals=in->goals,.count=in->count,.session=&fphp_route.session};
 fphp_target_set.count=in->count;
 if(fphp_route.session.ground_count==0){
  for(unsigned i=0;i<fphp_route.session.node_count;i++)if(i!=1)fphp_route.session.ground[fphp_route.session.ground_count++]=(FPHGround){2,fphp_route.session.node[i].id,id,FPH_BLOCKED,FPH_STOCK_GROUND,0,0};
  fphp_route.session.dirty=1;
 }
 if(!fph_identity(id,fphp_route.identity)){fphp_fail(5);fphp_cancel();return;}
 if(revision!=fphp_route.revision){
  if(!fps_rebase(&fphp_route.session,id,revision,NULL)){fphp_fail(5);fphp_cancel();return;}fphp_route.revision=revision;
  for(unsigned i=0;i<fphp_route.session.bridge_count;i++)fps_bridge_proof(&fphp_route.session,fphp_route.session.bridge[i].id,id,FPH_UNKNOWN);
 }
 /* Keep ground work through unrelated changes, but require a current physical
    deck scan before permission. Never translate a nav counter into approval. */
 const FPHVProofSet *refreshed=prepare_proofs();
 int deck_current=refreshed->valid&&refreshed->world==id.world&&refreshed->epoch==id.epoch&&refreshed->revision==id.revision&&refreshed->grid==in->grid&&refreshed->native_revision==revision;
 if(deck_current){
  fphv_background_refresh(refreshed);FPHBridge *updated=prepare_work.edges;unsigned char eligible[FPH_NODES];
  if(!fphp_bridges(g,refreshed,id,updated,eligible)){fphp_fail(4);fphp_cancel();return;}
  for(unsigned i=0;i<g->bridges;i++){
   FPHBridge*old=&fphp_route.session.bridge[i];
   if(memcmp(&old->a,&updated[i].a,sizeof(FPHNode))||memcmp(&old->b,&updated[i].b,sizeof(FPHNode))){fps_cancel(&fphp_route.session);return;}
   if(old->state!=updated[i].state)fps_bridge_proof(&fphp_route.session,old->id,id,updated[i].state);
  }
  atomic_store(&fphp_waiting,0);
 }else{atomic_store(&fphp_waiting,1);atomic_store(&fphv_proof_needed,1);}

 unsigned budget=FPHV_NOW()-fphv_last_query>=20;unsigned before=fphp_route.session.next_pair;
 unsigned status=fphp_route_tick(&fphp_route,fphp_set_api(),(void*)in->grid,id,revision,budget);
 atomic_store(&fphp_report_ground,fphp_route.session.ground_count);atomic_store(&fphp_report_goal,fphp_route.goal);
 if(budget&&before!=fphp_route.session.next_pair)fphv_last_query=FPHV_NOW();
 if(status==FPH_ROUTE){fphp_outcome(0);fps_release_certificates(&fphp_route.session);atomic_store(&fphp_result_epoch,in->epoch);atomic_store(&fphp_result_world,in->world);atomic_store(&fphp_result_revision,(unsigned)id.revision);atomic_store(&fphp_result_surface,(unsigned)id.surface);atomic_store(&fphp_result_deadline,FPHV_NOW()+2000);atomic_store(&fphp_last_reason,0);atomic_store(&fphp_last_outcome,2);atomic_store(&fphp_status,2);atomic_store(&fphp_report_reason,0);}
 else if(status==FPH_NO_ROUTE||status==FPH_INVALID){fphp_fail(6+status);fphp_cancel();}
}
__declspec(dllexport) int FP_HybridPreflightPending(void*state){
 (void)state;if(!fphv_ready||!atomic_load(&water_world_active)||atomic_load(&fphp_status)!=1)return 0;
 if(FPHV_NOW()>atomic_load(&fphp_ui_deadline)){fphp_fail(10);return 0;}return 1;
}
__declspec(dllexport) int FP_HybridPreflightApproved(void*state){(void)state;return fphv_ready&&atomic_load(&water_world_active)&&atomic_load(&fphp_status)==2&&atomic_load(&fphp_result_epoch)==atomic_load(&nature_world_epoch)&&atomic_load(&fphp_result_world)==atomic_load(&guest_graph_world)&&atomic_load(&fphp_result_revision)==atomic_load(&bank_revision)&&atomic_load(&fphp_result_surface)==atomic_load(&vp_surface_revision)&&FPHV_NOW()<=atomic_load(&fphp_result_deadline)?1:0;}

static size_t fphp_emit_submit(unsigned char*out,uintptr_t target){const unsigned char code[]={0x4d,0x89,0xf9,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xe0};memcpy(out,code,sizeof(code));memcpy(out+5,&target,8);return sizeof(code);}
