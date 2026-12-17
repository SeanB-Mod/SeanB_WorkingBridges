/* Track occupancy and admission for vehicles sharing a deck. */
static unsigned fphv_traffic_index(FPHVActor*a){return(unsigned)(a-fphv_actor);}
static int fphv_has_traffic(FPHVActor*a){
 unsigned i=fphv_traffic_index(a);int held=0;AcquireSRWLockShared(&fphv_traffic_lock);
 if(i<FPT_ACTORS&&fphv_traffic.world==a->world&&fphv_traffic.epoch==a->epoch)held=fphv_traffic.actor[i].holds!=0;held|=a->crossing_committed;
 ReleaseSRWLockShared(&fphv_traffic_lock);return held;
}
static void fphv_traffic_retire(FPHVActor*a){
 a->crossing_committed=a->crossing_entered=0;
 unsigned i=fphv_traffic_index(a);AcquireSRWLockExclusive(&fphv_traffic_lock);if(i<FPT_ACTORS){fpt_cancel_wait(&fphv_traffic,i);fpf_cancel(&fphv_flow,i);}ReleaseSRWLockExclusive(&fphv_traffic_lock);
 atomic_store(&a->traffic_admitted,0);atomic_store(&a->traffic_waiting,0);a->traffic_offer_intent=0;
}
static int fphv_capture(void*provider,uint64_t uid,const void*target,float scalar,unsigned mode,const FPActualContext*ctx){
 if(!fphv_ready||!ctx||!atomic_load(&water_world_active)||!readable(provider,32)||read_pointer(provider,0)!=guest_context_base+wb_refs[383]||!readable(ctx->manager,0x370)||read_pointer(ctx->manager,0)!=guest_context_base+wb_refs[382]||!readable(ctx->record,0x220)||read_pointer(ctx->record,0)!=uid||!readable(target,mode==1?32:16)||!isfinite(scalar))return fphv_reject(1);
 void*service=(void*)read_pointer(provider,0x10);if(!readable(service,0x530))return fphv_reject(2);
 /* Vehicle navigation owns service+328. The water helper may have observed a
    different grid (or none); its last pointer is not vehicle-world identity. */
 if(!fphv_grid_guard(service,uid))return fphv_reject(3);
 FPHVActor*a=fphv_find(service,uid);const FPBankGraph*g=bank_layout();if((!g->valid||g->world!=atomic_load(&guest_graph_world)||!g->bridges||g->bridges>FPH_BRIDGES)&&!a)return fphv_reject(4);
 unsigned index=UINT32_MAX;fphv_index((char*)service+0x350,&index,uid);
 uintptr_t profiles=read_pointer(service,0x478),callbacks=read_pointer(service,0x468);
 if(index>=65536||!readable((void*)(profiles+index),1)||*(unsigned char*)(profiles+index)!=16||!readable((void*)(callbacks+(size_t)index*8),8))return fphv_reject(5);
 FPNativePose32 goal={0};goal.q[3]=1;
 if(mode==1)memcpy(&goal,target,32);else memcpy(goal.p,target,16);
 for(unsigned k=0;k<3;k++)if(!isfinite(goal.p[k])||fabsf(goal.p[k])>100000)return fphv_reject(6);
 void*callback=(void*)read_pointer((void*)callbacks,(size_t)index*8);
 if(a&&callback!=a&&callback!=a->callback)return fphv_reject(7);
 if(!a&&(callback!=(char*)ctx->record+0x18||!readable(callback,8)||read_pointer(callback,0)!=guest_context_base+wb_refs[384]))return fphv_reject(8);
 /* Keep this vehicle's committed crossing stable while coalescing target
    updates. Wide bridges acquire no shared traffic reservation here. */
 if(a&&a->record!=ctx->record)return fphv_reject(9);
 if(a&&atomic_load(&a->active)&&!atomic_load(&a->manual)&&(fphv_has_traffic(a)||atomic_load(&a->phase)==FPO_WAIT_PLAN)){
  atomic_fetch_add(&a->coalesced_updates,1);AcquireSRWLockExclusive(&fphv_request_lock);a->deferred_goal=goal;a->deferred_scalar=scalar;a->deferred_mode=mode;atomic_store(&a->traffic_deferred,1);ReleaseSRWLockExclusive(&fphv_request_lock);
  fphv_original_callback(a->callback,1);return 1;
 }
 AcquireSRWLockExclusive(&fphv_request_lock);
 if(!a)for(unsigned i=0;i<FPHV_ACTORS;i++)if(!atomic_load(&fphv_actor[i].uid)){
  a=&fphv_actor[i];a->vtable=fphv_callback_vtable;a->provider=provider;a->service=service;a->manager=ctx->manager;a->record=ctx->record;a->callback=callback;a->epoch=atomic_load(&nature_world_epoch);a->world=atomic_load(&guest_graph_world);fps_init(&a->session);fpg_init(&a->staging_broker);a->staging_slot=-1;a->staging_initialized=1;fphp_adapter_init(&a->query_adapter,&a->session,&fphv_ground_native);atomic_store_explicit(&a->uid,uid,memory_order_release);break;
 }
 if(!a||a->record!=ctx->record){ReleaseSRWLockExclusive(&fphv_request_lock);return fphv_reject(9);}
 uint64_t intent=atomic_fetch_add(&fphv_intent,1)+1;
 atomic_store(&a->traffic_deferred,0);a->pending_goal=goal;a->pending_scalar=scalar;a->pending_mode=mode;atomic_store(&a->manual,0);atomic_store(&a->proof_waiting,0);atomic_store(&a->phase,FPO_WAIT_PLAN);atomic_store(&a->event,0);atomic_store(&a->stop_ack,0);atomic_store(&a->stop_token,intent);atomic_store(&a->stop_kind,1);atomic_store(&a->active,1);atomic_store_explicit(&a->published,intent,memory_order_release);
 ReleaseSRWLockExclusive(&fphv_request_lock);
 /* Public API serializes registry replacement and command queuing. Callback
    storage is permanent; no native callback points to a stack object. */
 fphv_register(service,uid,a);fphv_original_callback(a->callback,1);fphv_clear(service,uid);atomic_store(&fphv_proof_needed,1);return 1;
}
static void fphv_release_stock(void*service,uint64_t uid){
 FPHVActor*a=fphv_find(service,uid);if(!a)return;atomic_store(&a->traffic_deferred,0);fphv_traffic_retire(a);atomic_store(&a->manual,1);atomic_store(&a->active,0);FPHIdentity id={0};id.uid=uid;if(fphv_alive(a,id))fphv_register(service,uid,a->callback);
}
static void fphv_release_context(const FPActualContext*ctx,uint64_t uid){
 if(!ctx)return;for(unsigned i=0;i<FPHV_ACTORS;i++){FPHVActor*a=&fphv_actor[i];if(atomic_load_explicit(&a->uid,memory_order_acquire)==uid&&a->manager==ctx->manager&&a->record==ctx->record&&a->world==atomic_load(&guest_graph_world)&&a->epoch==atomic_load(&nature_world_epoch)){fphv_release_stock(a->service,uid);return;}}
}
static void fphv_request_transform(void*provider,uint64_t uid,const void*goal,float scalar,const FPActualContext*ctx){
 FPActualContext caller=fphv_request_caller(ctx);ctx=&caller;
 if(!fphv_capture(provider,uid,goal,scalar,1,ctx)){
  fphv_release_context(ctx,uid);
  typedef void(*ProviderRequest)(void*,uint64_t,const void*,float);ProviderRequest original=(ProviderRequest)read_pointer((void*)read_pointer(provider,0),0x90);original(provider,uid,goal,scalar);
 }
}
static void fphv_request_position(void*provider,uint64_t uid,const void*goal,float scalar,const FPActualContext*ctx){
 FPActualContext caller=fphv_request_caller(ctx);ctx=&caller;
 if(!fphv_capture(provider,uid,goal,scalar,2,ctx)){
  fphv_release_context(ctx,uid);
  typedef void(*ProviderRequest)(void*,uint64_t,const void*,float);ProviderRequest original=(ProviderRequest)read_pointer((void*)read_pointer(provider,0),0x88);original(provider,uid,goal,scalar);
 }
}
static void fphv_provider_clear(void*provider,uint64_t uid){
 void*service=(void*)read_pointer(provider,0x10);FPHVActor*a=fphv_find(service,uid);if(a){atomic_fetch_add(&a->provider_clears,1);atomic_store(&a->traffic_deferred,0);atomic_store(&a->manual,1);}fphv_clear(service,uid);
}
static void fphv_report_point(_Atomic uint32_t*out,const float*p){for(unsigned k=0;k<3;k++){uint32_t bits;memcpy(&bits,p+k,4);atomic_store(out+k,bits);}}
static float fphv_report_value(_Atomic uint32_t*p){uint32_t bits=atomic_load(p);float value;memcpy(&value,&bits,4);return value;}
static int fphv_body(FPHVActor*a,float out[3]){FPVehicleContext c={0,(void*)a->record,a->manager,0};int ok=FPHV_BODY_COPY(&c,out);if(ok)fphv_report_point(a->report_body,out);return ok;}
static float fphv_terrain(FPHVActor*a,double x,double z){
 float q[4]={(float)x,(float)z,0,0};return original_vehicle_height(q,(void*)read_pointer(a->manager,0x360),(void*)read_pointer(a->manager,0x368));
}
static FPHNode*fphv_node(FPHVActor*a,uint64_t id){for(unsigned i=0;i<a->session.node_count;i++)if(a->session.node[i].id==id)return &a->session.node[i];return NULL;}
static FPHVBridge*fphv_bridge(FPHVActor*a,uint64_t id){for(unsigned i=0;i<a->bridges;i++)if(a->bridge[i].edge.id==id)return &a->bridge[i];return NULL;}
static FPTSpan fphv_traffic_span(const FPSpan*s){return(FPTSpan){s->ax,s->ay,s->az,s->bx,s->by,s->bz,s->half_width};}
static void fphv_cancel_queries(FPHVActor*);
static void fphv_traffic_poll(FPHVActor*a,uint64_t now){
 if(now<a->traffic_poll_at)return;a->traffic_poll_at=now+100;
 unsigned i=fphv_traffic_index(a);if(i>=FPT_ACTORS)return;
 unsigned live_index=UINT32_MAX;fphv_index((char*)a->service+0x350,&live_index,atomic_load(&a->uid));
 if(live_index==UINT32_MAX&&!atomic_load(&a->manual)&&(!readable(a->record,8)||read_pointer(a->record,0)!=atomic_load(&a->uid))){
  AcquireSRWLockExclusive(&fphv_traffic_lock);memset(&fphv_traffic.actor[i],0,sizeof(fphv_traffic.actor[i]));memset(&fphv_flow.actor[i],0,sizeof(fphv_flow.actor[i]));ReleaseSRWLockExclusive(&fphv_traffic_lock);
  fphv_cancel_queries(a);atomic_store(&a->traffic_gone,1);atomic_store(&a->active,0);atomic_store(&a->traffic_holds,0);atomic_store(&a->traffic_waiting,0);atomic_store(&a->traffic_admitted,0);atomic_store(&a->traffic_deferred,0);return;
 }
 if(atomic_load(&a->manual)){atomic_store(&a->traffic_deferred,0);fphv_traffic_retire(a);}
 unsigned leased=0;AcquireSRWLockShared(&fphv_traffic_lock);leased=fphv_traffic.actor[i].admitted;ReleaseSRWLockShared(&fphv_traffic_lock);
 int moving=atomic_load(&a->active)&&leased&&!atomic_load(&a->traffic_deferred);
 FPHIdentity id={0};id.uid=atomic_load(&a->uid);float body[3];if(!fphv_alive(a,id)||!fphv_body(a,body))return;double point[3]={body[0],body[1],body[2]};
 if(a->crossing_committed){if(!fpt_clear_of(a->committed_span,point))a->crossing_entered=1;else if(a->crossing_entered)a->crossing_committed=0;}
 /* Carry continuity across tightly joined decks; release a pending target
    on actual ground rather than during the first metres of the next deck. */
 if(!a->crossing_committed&&atomic_load(&a->active)&&!atomic_load(&a->manual)&&a->planned&&a->owner.index<a->owner.plan.count){
  unsigned deck=a->owner.index;if(a->owner.plan.leg[deck].kind==FPH_GROUND)deck++;
  if(deck<a->owner.plan.count&&a->owner.plan.leg[deck].kind==FPH_DECK){FPHVBridge*b=fphv_bridge(a,a->owner.plan.leg[deck].bridge);if(b){FPTSpan span=fphv_traffic_span(&b->span);unsigned occupied=!fpt_clear_of(span,point);if(!atomic_load(&a->traffic_deferred)||occupied||deck==a->owner.index){a->committed_span=span;a->crossing_committed=1;a->crossing_entered=occupied;}}}
 }
 AcquireSRWLockExclusive(&fphv_traffic_lock);fpf_sample(&fphv_flow,i,id.uid,point,now);fpf_release_gates(&fphv_flow,i,now);ReleaseSRWLockExclusive(&fphv_traffic_lock);
 if(moving){
  FPTSpan future[FPH_BRIDGES];unsigned count=0;
  for(unsigned j=a->owner.index;j<a->owner.plan.count;j++)if(a->owner.plan.leg[j].kind==FPH_DECK){FPHVBridge*b=fphv_bridge(a,a->owner.plan.leg[j].bridge);if(!b||!fpt_append(future,&count,FPH_BRIDGES,fphv_traffic_span(&b->span)))return;}
  AcquireSRWLockExclusive(&fphv_traffic_lock);fpt_release_passed(&fphv_traffic,i,future,count,point);atomic_store(&a->traffic_holds,fphv_traffic.actor[i].holds);ReleaseSRWLockExclusive(&fphv_traffic_lock);return;
 }
 /* Observe all known physical occupants before any UID is allowed to start.
    Saved/manual occupants are blockers even without a fresh movement plan. */
 const FPBankGraph*g=bank_layout();FPTSpan occupied[FPH_BRIDGES];unsigned occupied_count=0;
 if(g->valid&&g->world==a->world)for(unsigned j=0;j<g->bridges&&j<FPH_BRIDGES;j++){
  FPTSpan span=fphv_traffic_span(&g->bridge[j].span);
  if(span.half_width<FPF_WIDE&&!fpt_clear_of(span,point))occupied[occupied_count++]=span;
 }
 AcquireSRWLockExclusive(&fphv_traffic_lock);
 if(!atomic_load(&a->traffic_deferred))fpt_prune_clear(&fphv_traffic,i,point);
 fphv_traffic.actor[i].fault=0;for(unsigned j=0;j<occupied_count;j++)fpt_observe(&fphv_traffic,i,id.uid,occupied[j]);atomic_store(&a->traffic_fault,fphv_traffic.actor[i].fault);
 int clear=fpt_release_clear(&fphv_traffic,i,point);atomic_store(&a->traffic_holds,fphv_traffic.actor[i].holds);ReleaseSRWLockExclusive(&fphv_traffic_lock);
 if(!a->crossing_committed&&(!atomic_load(&a->active)||atomic_load(&a->phase)!=FPO_WAIT_PLAN)&&(clear||(!atomic_load(&a->active)&&a->owner.state==FPO_DONE))&&atomic_load(&a->traffic_deferred)&&!atomic_load(&a->manual)){
  FPNativePose32 goal;float scalar;unsigned mode;AcquireSRWLockExclusive(&fphv_request_lock);goal=a->deferred_goal;scalar=a->deferred_scalar;mode=a->deferred_mode;atomic_store(&a->traffic_deferred,0);ReleaseSRWLockExclusive(&fphv_request_lock);
  FPActualContext ctx={a->manager,a->record};if(!fphv_capture(a->provider,id.uid,mode==1?(void*)&goal:(void*)goal.p,scalar,mode,&ctx)){a->reason=82;}
 }
}
static int fphv_span_equal(const FPSpan*,const FPSpan*);
#include "../traffic_staging_runtime.h"
/* Reserve only the run up to the next physically/native-proven waiting bay.
   Unsafe/short gaps retain the atomic H30 connected-run fallback. */
static int fphv_flow_direction(FPHVActor*a,const FPHLeg*leg,FPHVBridge*b){
 FPHNode*from=fphv_node(a,leg->from),*to=fphv_node(a,leg->to);if(!from||!to||!b)return 0;
 return (to->x-from->x)*(b->span.bx-b->span.ax)+(to->z-from->z)*(b->span.bz-b->span.az)>=0?1:-1;
}
/* Just-in-time access to the next deck only. Native ground approaches do
   not acquire tickets or future holds. If access is denied locally, cancel
   the ground producer and wait for its real acknowledgement before retry. */
static int fphv_stop(void*,FPHIdentity,uint64_t);
static int fphv_traffic_admit(FPHVActor*a){
 uint64_t now=FPHV_NOW();unsigned index=fphv_traffic_index(a),current=a->owner.index;
 if(index>=FPT_ACTORS||current>=a->owner.plan.count)return -1;
 if(a->owner.state==FPO_WAIT_GROUND_STOP)return 1;
 unsigned deck=current;
 if(a->owner.plan.leg[current].kind==FPH_GROUND){
  if(current+1>=a->owner.plan.count||a->owner.plan.leg[current+1].kind!=FPH_DECK)return 1;
  deck=current+1;
 }
 const FPHLeg*entry=&a->owner.plan.leg[deck];FPHVBridge*bridge=fphv_bridge(a,entry->bridge);if(!bridge)return -1;
 float body[3];if(!fphv_body(a,body))return -1;double point[3]={body[0],body[1],body[2]};
 if(bridge->span.half_width>=FPF_WIDE){
  /* Wide decks have no custom admission, gate, ticket or vehicle-count cap.
     Preserve only any physically occupied tail of the previous narrow deck. */
  AcquireSRWLockExclusive(&fphv_traffic_lock);fpt_prune_clear(&fphv_traffic,index,point);fpt_cancel_wait(&fphv_traffic,index);unsigned held=fphv_traffic.actor[index].holds;ReleaseSRWLockExclusive(&fphv_traffic_lock);
  atomic_store(&a->traffic_holds,held);atomic_store(&a->traffic_admitted,0);atomic_store(&a->traffic_waiting,0);atomic_store(&a->traffic_blocker,0);atomic_store(&a->traffic_offer_intent,0);a->traffic_offer_leg=UINT_MAX;return 1;
 }
 int direction=fphv_flow_direction(a,entry,bridge);
 FPFItem item={fphv_traffic_span(&bridge->span),0,0,0,0};
 FPFItem entrance=item;entrance.direction=direction;
 FPFActor observed={0};memcpy(observed.body,point,sizeof(point));observed.valid=1;
 if(!fpf_near(&observed,&entrance)&&current!=deck){
  /* Any already occupied tail is retained, but it confers no future access. */
  AcquireSRWLockExclusive(&fphv_traffic_lock);fpt_prune_clear(&fphv_traffic,index,point);fpt_cancel_wait(&fphv_traffic,index);ReleaseSRWLockExclusive(&fphv_traffic_lock);
  atomic_store(&a->traffic_admitted,0);atomic_store(&a->traffic_waiting,0);a->traffic_offer_leg=UINT_MAX;atomic_store(&a->traffic_offer_intent,0);return 1;
 }
 if(atomic_load(&a->traffic_offer_intent)==a->processed&&a->traffic_offer_leg==deck&&atomic_load(&a->traffic_admitted))return 1;
 if(atomic_load(&a->traffic_offer_intent)!=a->processed||a->traffic_offer_leg!=deck){
  AcquireSRWLockExclusive(&fphv_traffic_lock);fpt_prune_clear(&fphv_traffic,index,point);fpf_sample(&fphv_flow,index,a->identity.uid,point,now);
  int offered=fpf_offer(&fphv_traffic,&fphv_flow,index,a->identity.uid,&item,1);ReleaseSRWLockExclusive(&fphv_traffic_lock);
  if(!offered)return -1;atomic_store(&a->traffic_offer_intent,a->processed);a->traffic_offer_leg=deck;a->traffic_group_end=deck+1;
 }
 AcquireSRWLockExclusive(&fphv_traffic_lock);fpf_sample(&fphv_flow,index,a->identity.uid,point,now);int granted=fpf_try(&fphv_traffic,&fphv_flow,index,now);
 if(granted==1&&!fpf_gate(&fphv_traffic,&fphv_flow,index,item.span,direction,0,now))granted=0;
 FPTActor*slot=&fphv_traffic.actor[index];atomic_store(&a->traffic_holds,slot->holds);atomic_store(&a->traffic_blocker,slot->blocker);ReleaseSRWLockExclusive(&fphv_traffic_lock);
 atomic_store(&a->traffic_admitted,granted==1);atomic_store(&a->traffic_waiting,granted==0);
 if(!granted&&a->owner.state==FPO_GROUND){
  if(!fpo_next_command(&a->owner))return -1;a->owner.state=FPO_WAIT_GROUND_STOP;a->owner.event=0;
  if(!fphv_stop(a,a->identity,a->owner.command))return -1;return 1;
 }
 return granted;
}
