/* Validate request ownership, refresh physical evidence and handle native notifications. */
/* Time requests another scan; matching world/shape/grid revision remains valid
   while it runs. Only a completed verdict or real identity change revokes it. */
static void fphv_background_refresh(const FPHVProofSet*p){
 uint64_t now=FPHV_NOW();if(!p||!p->valid||now<p->observed_at||now-p->observed_at<=5000)return;
 AcquireSRWLockShared(&fphv_proof_lock);
 if(fphv_proofs.valid&&fphv_proofs.serial==p->serial&&fphv_proofs.observed_at==p->observed_at){atomic_store(&fphv_proof_background,1);atomic_store(&fphv_proof_needed,1);}
 ReleaseSRWLockShared(&fphv_proof_lock);
}
static _Atomic uintptr_t fphv_proof_grid;
static _Atomic unsigned fphv_proof_native_revision;
static _Atomic unsigned fphv_ui_stage=99;
static FPHVIndex fphv_index;
static FPNativeRegisterNotify fphv_register;
static FPHVCallback fphv_original_callback;
static FPHVCommand fphv_clear;
static FPNativeWaypointInput fphv_input;
static FPNativeTerminalInput fphv_terminal;
static FPNativeClearInput fphv_clear_input;
static FPGNative fphv_ground_native;
static unsigned fphv_ready;
static _Thread_local FPActualContext fphv_request_context;
static void(*fphv_begin_original)(void*,void*);
static _Atomic unsigned fphv_entries,fphv_context_misses,fphv_rejected[12];
static _Atomic unsigned fphv_grid_stage,fphv_grid_nonnull,fphv_grid_flags_readable,fphv_grid_matches_proof;
static _Atomic uint32_t fphv_grid_fields[5];
static _Atomic uint64_t fphv_grid_uid;
static SRWLOCK fphv_grid_report_lock=SRWLOCK_INIT;
static int fphv_grid_guard(void*service,uint64_t uid){
 uintptr_t grid=read_pointer(service,0x328);unsigned stage=1;uint32_t values[5]={0};unsigned flags_ok=0;
 if(readable((void*)grid,0x828)){
  const size_t offsets[5]={0x2fc,0x300,0x2ec,0x3f0,0x3f8};
  for(unsigned i=0;i<5;i++)values[i]=read_u32((void*)grid,offsets[i]);
  uintptr_t flags=read_pointer((void*)grid,0x4a0);flags_ok=readable((void*)flags,4);
  FPSurveyGrid geometry;stage=!survey_grid((void*)grid,&geometry)?2:!flags_ok?3:0;
 }
 AcquireSRWLockExclusive(&fphv_grid_report_lock);
 for(unsigned i=0;i<5;i++)atomic_store(&fphv_grid_fields[i],values[i]);
 atomic_store(&fphv_grid_nonnull,grid!=0);atomic_store(&fphv_grid_flags_readable,flags_ok);atomic_store(&fphv_grid_matches_proof,grid==atomic_load(&fphv_proof_grid));atomic_store(&fphv_grid_stage,stage);atomic_store_explicit(&fphv_grid_uid,uid,memory_order_release);
 ReleaseSRWLockExclusive(&fphv_grid_report_lock);return stage==0;
}
static int fphv_reject(unsigned reason){atomic_fetch_add(&fphv_rejected[reason],1);return 0;}
static void fphv_begin_request(void*manager,void*record){
 fphv_begin_original(manager,record);
 /* R14 is restored at 1525100 before either request call. Capture here,
    after the original two-argument update returns, while RCX/RSI are known. */
 fphv_request_context=(FPActualContext){manager,record};
}
static FPActualContext fphv_request_caller(const FPActualContext*ctx){
 atomic_fetch_add(&fphv_entries,1);
 if(ctx&&ctx->record==fphv_request_context.record)return fphv_request_context;
 atomic_fetch_add(&fphv_context_misses,1);return (FPActualContext){0};
}
static uint64_t fphv_last_query;static _Atomic unsigned fphv_query_cursor;
static int fphv_alive(void*c,FPHIdentity id){
 FPHVActor*a=c;return atomic_load(&water_world_active)&&a->epoch==atomic_load(&nature_world_epoch)&&a->world==atomic_load(&guest_graph_world)&&id.uid==atomic_load(&a->uid)&&readable(a->record,0x220)&&read_pointer(a->record,0)==id.uid&&readable(a->service,0x530)&&readable(a->manager,0x370)&&read_pointer(a->manager,0)==guest_context_base+wb_refs[382];
}
static int fphv_current(void*c,FPHIdentity id){
 FPHVActor*a=c;return fphv_alive(c,id)&&atomic_load(&a->active)&&!atomic_load(&a->manual)&&atomic_load(&a->published)==id.intent&&id.epoch==atomic_load(&nature_world_epoch)&&id.world==atomic_load(&guest_graph_world)&&id.revision==atomic_load(&bank_revision)&&id.surface==atomic_load(&vp_surface_revision)&&read_pointer(a->service,0x328)==a->grid&&readable((void*)a->grid,0x828)&&read_u32((void*)a->grid,0x824)==a->native_revision;
}
static int fphv_input_current(void*c,FPHIdentity id,uint64_t command){FPHVActor*a=c;return fphv_current(c,id)&&a->owner.command==command;}
static void fphv_notify(void*receiver,unsigned state){
 FPHVActor*a=receiver;uint64_t uid=atomic_load_explicit(&a->uid,memory_order_acquire);
 if(!uid||atomic_load(&a->traffic_gone)||a->epoch!=atomic_load(&nature_world_epoch)||a->world!=atomic_load(&guest_graph_world))return;
 if(!atomic_load(&a->active)||atomic_load(&a->manual)){if(!atomic_load(&a->manual)&&atomic_load(&a->traffic_deferred)&&state==2)return;fphv_original_callback(a->callback,state);return;}
 if(state==1){fphv_original_callback(a->callback,1);return;}
 if(state==5){
  atomic_fetch_add(&a->stop_notifies,1);
  unsigned kind=atomic_exchange(&a->stop_kind,0);uint64_t token=atomic_load(&a->stop_token);
  if(kind==1){atomic_store_explicit(&a->stop_ack,token,memory_order_release);return;}
  if(kind==2){atomic_store(&a->bank_ack_at,FPHV_NOW());atomic_store_explicit(&a->event,(token<<3)|FPO_EVENT_STOPPED,memory_order_release);return;}
  atomic_store(&a->manual,1);fphv_original_callback(a->callback,state);return;
 }
 unsigned phase=atomic_load(&a->phase);uint64_t command=atomic_load(&a->command);
 if(phase==FPO_GROUND&&state==2&&a->staging_ground==1&&a->staging_leg==a->owner.index){a->staging_ground=2;return;}
 if(phase==FPO_GROUND&&command&&command<(UINT64_MAX>>3)){
  unsigned event=state==2?FPO_EVENT_ARRIVED:(state==3||state==4)?FPO_EVENT_FAILED:0;
  if(event==FPO_EVENT_FAILED){atomic_store(&a->native_failure,state);atomic_store(&a->native_failure_command,command);}
  if(event)atomic_store_explicit(&a->event,(command<<3)|event,memory_order_release);
 }
 if(state==6){
  /* Native clear publishes5, then FD0D60 can publish6 when its deferred
     removed-UID queue drains. This is not a new external interruption if
     the exact acknowledged stop is still awaiting our post-update consume.
     No6 alone acknowledges cancellation, and manual takeover wins above. */
  uint64_t token=atomic_load(&a->stop_token),published=atomic_load(&a->published);
  int initial=phase==FPO_WAIT_PLAN&&token==published&&atomic_load(&a->stop_ack)==token;
  int handoff=phase==FPO_WAIT_STOP&&a->identity.intent==published&&token==command&&token==a->owner.command&&token<(UINT64_MAX>>3)&&atomic_load_explicit(&a->event,memory_order_acquire)==((token<<3)|FPO_EVENT_STOPPED);
  if(token&&!atomic_load(&a->stop_kind)&&(initial||handoff)){atomic_fetch_add(&a->cleanup_notifications,1);return;}
  atomic_fetch_add(&a->unmatched_cleanup,1);atomic_store(&a->cleanup_phase,phase);atomic_store(&a->cleanup_kind,atomic_load(&a->stop_kind));atomic_store(&a->cleanup_command,command);atomic_store(&a->cleanup_event,atomic_load(&a->event));
  atomic_store(&a->manual,1);fphv_original_callback(a->callback,state);
 }
}
static const FPHVCallback fphv_callback_vtable[]={fphv_notify};
static FPHVActor*fphv_find(void*service,uint64_t uid){
 for(unsigned i=0;i<FPHV_ACTORS;i++){FPHVActor*a=&fphv_actor[i];if(atomic_load_explicit(&a->uid,memory_order_acquire)==uid&&a->service==service&&a->epoch==atomic_load(&nature_world_epoch)&&a->world==atomic_load(&guest_graph_world))return a;}return NULL;
}
/* FCA390's drained clear command emits status5 only for native states0/1.
   FC9830 skips it for terminal states2..6. At the post-local-update barrier,
   an empty command queue and terminal native state prove there is no query
   producer left to cancel. Clear remaining inputs via the original API, then
   complete only our own stop token; never write native status or fake arrival. */
static int fphv_idle_stop(FPHVActor*a,void*local_service){
 unsigned kind=atomic_load(&a->stop_kind);uint64_t token=atomic_load(&a->stop_token),uid=atomic_load(&a->uid);
 if((kind!=1&&kind!=2)||!token||(kind==2&&token>=(UINT64_MAX>>3))||!atomic_load(&a->active)||atomic_load(&a->manual)||fpd_prepare_depth!=1||fpd_prepare_service!=local_service||!fphv_clear_input)return 0;
 if(kind==2&&atomic_load(&a->phase)!=FPO_WAIT_STOP)return 0;
 if(read_pointer(a->service,0x338)!=(uintptr_t)local_service||!readable(local_service,0x2d0))return 0;
 uint64_t queued=read_pointer(a->service,0x508);atomic_store(&a->report_stop_queue,queued);if(queued)return 0;
 unsigned index=UINT32_MAX;fphv_index((char*)a->service+0x350,&index,uid);if(index>=65536)return 0;
 uintptr_t states=read_pointer(a->service,0x460),callbacks=read_pointer(a->service,0x468),profiles=read_pointer(a->service,0x478);
 if(!readable((void*)(states+(size_t)index*4),4)||!readable((void*)(callbacks+(size_t)index*8),8)||!readable((void*)(profiles+index),1))return 0;
 unsigned state=read_u32((void*)states,(size_t)index*4);
 atomic_store(&a->report_stop_state,state);atomic_store(&a->report_stop_seen,1);
 if(state<2||state>6||read_pointer((void*)callbacks,(size_t)index*8)!=(uintptr_t)a||*(unsigned char*)(profiles+index)!=16)return 0;
 void*owner=(void*)read_pointer(local_service,0x2c8);if(!actual_node(owner,uid))return 0;
 if(token!=atomic_load(&a->stop_token)||kind!=atomic_load(&a->stop_kind))return 0;
 fphv_clear_input(owner,uid);
 AcquireSRWLockShared(&fphv_request_lock);
 if(token!=atomic_load(&a->stop_token)||!atomic_load(&a->active)||atomic_load(&a->manual)){ReleaseSRWLockShared(&fphv_request_lock);return 0;}
 unsigned expected=kind;if(!atomic_compare_exchange_strong(&a->stop_kind,&expected,0)){ReleaseSRWLockShared(&fphv_request_lock);return 0;}
 if(kind==1)atomic_store_explicit(&a->stop_ack,token,memory_order_release);
 else if(kind==2){atomic_store(&a->bank_ack_at,FPHV_NOW());atomic_store_explicit(&a->event,(token<<3)|FPO_EVENT_STOPPED,memory_order_release);}
 atomic_fetch_add(&a->idle_stops,1);ReleaseSRWLockShared(&fphv_request_lock);return 1;
}
