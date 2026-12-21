/* Advance the request from the local path preparation callback. */
static void fphv_prepare_tick(void*local_service){
 if(!fphv_ready||!atomic_load(&water_world_active))return;
 fphp_prepare(local_service);
 const FPBankGraph*g=bank_layout();const FPHVProofSet *proof=NULL;
 AcquireSRWLockExclusive(&fphv_traffic_lock);fpt_world(&fphv_traffic,atomic_load(&guest_graph_world),atomic_load(&nature_world_epoch));fpf_world(&fphv_flow,&fphv_traffic);ReleaseSRWLockExclusive(&fphv_traffic_lock);
 uint64_t now=FPHV_NOW();unsigned query_budget=(now-fphv_last_query)>=20?2:0;
 for(unsigned i=0;i<FPHV_ACTORS;i++){
  FPHVActor*a=&fphv_actor[i];if(atomic_load(&a->uid)&&a->epoch==atomic_load(&nature_world_epoch)&&a->world==atomic_load(&guest_graph_world)&&readable(a->service,0x340)&&read_pointer(a->service,0x338)==(uintptr_t)local_service)fphv_traffic_poll(a,now);
 }
 unsigned detail=0;
 unsigned query_start=fphv_query_cursor;
 for(unsigned offset=0;offset<FPHV_ACTORS;offset++){
  unsigned i=(query_start+offset)%FPHV_ACTORS;FPHVActor*a=&fphv_actor[i];uint64_t uid=atomic_load_explicit(&a->uid,memory_order_acquire);if(!uid)continue;
  fphv_status(a);if(!atomic_load(&a->active))continue;
  if(a->epoch!=atomic_load(&nature_world_epoch)||a->world!=atomic_load(&guest_graph_world)){fps_abandon(&a->session);fphv_staging_discard(a,0);atomic_store(&a->active,0);continue;}
  if(!readable(a->service,0x530)||read_pointer(a->service,0x338)!=(uintptr_t)local_service)continue;
  if(a->initialized&&!a->planned&&(detail||atomic_exchange(&fphv_route_detail_requested,0))){detail=1;fphv_report_route_detail(a,uid);}
  fphv_idle_stop(a,local_service);
  uintptr_t live_grid=read_pointer(a->service,0x328);if(readable((void*)live_grid,0x828)){atomic_store(&fphv_proof_grid,live_grid);atomic_store(&fphv_proof_native_revision,read_u32((void*)live_grid,0x824));}
  if(atomic_load(&a->manual)){
   if(a->grid)fphv_cancel_queries(a);fphv_traffic_retire(a);atomic_store(&a->active,0);fphv_register(a->service,uid,a->callback);continue;
  }
  uint64_t intent=atomic_load_explicit(&a->published,memory_order_acquire);
  if(intent!=a->processed){
   if(atomic_load_explicit(&a->stop_ack,memory_order_acquire)!=intent)continue;
   if(a->grid)fphv_cancel_queries(a);
   AcquireSRWLockShared(&fphv_request_lock);if(atomic_load(&a->published)!=intent||atomic_load(&a->stop_ack)!=intent){ReleaseSRWLockShared(&fphv_request_lock);continue;}a->goal=a->pending_goal;a->scalar=a->pending_scalar;a->mode=a->pending_mode;ReleaseSRWLockShared(&fphv_request_lock);
   a->processed=intent;a->crossing_committed=a->crossing_entered=0;a->lane_plan_attempted=a->lane_restart_pending=a->lane_fallback=0;memset(a->lane_portals,0,sizeof(a->lane_portals));atomic_store(&a->traffic_offer_intent,0);atomic_store(&a->traffic_admitted,0);atomic_store(&a->traffic_waiting,0);a->initialized=a->planned=0;a->streaming=a->stream_paused=0;a->stream.valid=0;a->staging_ground=0;a->traffic_offer_leg=UINT32_MAX;a->last_ground_arrival=0;a->bank_approach=0;a->reason=0;atomic_store(&a->native_failure,0);atomic_store(&a->native_failure_command,0);a->grid=read_pointer(a->service,0x328);
   if(!readable((void*)a->grid,0x828)){a->reason=1;atomic_store(&a->active,0);fphv_register(a->service,uid,a->callback);fphv_original_callback(a->callback,3);continue;}
   a->native_revision=read_u32((void*)a->grid,0x824);a->identity=(FPHIdentity){a->world,a->epoch,atomic_load(&bank_revision),atomic_load(&vp_surface_revision),intent,16,uid};fpo_begin(&a->owner,a->identity);
   if(!g->bridges){atomic_store(&a->active,0);fphv_register(a->service,uid,a->callback);if(a->mode==1)original_travel_transform(a->service,uid,&a->goal,a->scalar);else original_travel_position(a->service,uid,a->goal.p,a->scalar);continue;}
  }
  unsigned current_revision=readable((void*)live_grid,0x828)?read_u32((void*)live_grid,0x824):0;
  if(live_grid==a->grid&&current_revision!=a->native_revision){
   int keep=1;if(a->lane_restart_pending){a->native_revision=current_revision;}else if(a->initialized){unsigned dropped=0;keep=fps_rebase(&a->session,a->identity,current_revision,&dropped);
    if(keep&&a->planned&&dropped)for(unsigned k=a->owner.index;k<a->owner.plan.count;k++)if(a->owner.plan.leg[k].kind==FPH_GROUND){unsigned found=0;for(unsigned j=0;j<a->session.ground_count;j++)found|=a->session.ground[j].native_request==a->owner.plan.leg[k].native_request;if(!found)keep=0;}
    for(unsigned k=0;k<a->bridges;k++){a->bridge[k].edge.state=FPH_UNKNOWN;fps_bridge_proof(&a->session,a->bridge[k].edge.id,a->identity,FPH_UNKNOWN);}
   }
   if(keep)a->native_revision=current_revision;
  }
  if(!fphv_current(a,a->identity)){
   if(!fphv_alive(a,a->identity)){atomic_store(&a->active,0);continue;}
   /* Scene edits revoke the old plan before another input. A new plan waits
      for cancellation and fresh physics/native ground outcomes. */
   AcquireSRWLockExclusive(&fphv_request_lock);if(atomic_load(&a->published)!=a->processed||atomic_load(&a->manual)){ReleaseSRWLockExclusive(&fphv_request_lock);continue;}uint64_t next=atomic_fetch_add(&fphv_intent,1)+1;a->pending_goal=a->goal;a->pending_scalar=a->scalar;a->pending_mode=a->mode;atomic_store(&a->published,next);ReleaseSRWLockExclusive(&fphv_request_lock);
   atomic_store(&a->phase,FPO_WAIT_PLAN);atomic_store(&a->proof_waiting,0);atomic_store(&a->event,0);atomic_store(&a->stop_ack,0);atomic_store(&a->stop_token,next);atomic_store(&a->stop_kind,1);fphv_clear(a->service,uid);atomic_store(&fphv_proof_needed,1);continue;
  }
  if(!a->initialized){
   if(!proof)proof=prepare_proofs();
   int result=fphv_session(a,g,proof);if(!result){atomic_store(&a->proof_waiting,1);atomic_store(&fphv_proof_needed,1);continue;}atomic_store(&a->proof_waiting,0);
   if(result<0){a->reason=a->reason?a->reason:2;fphv_finish(a,a->identity,0);continue;}
  }
  if(a->initialized)fphv_refresh_decks(a);
  /* A committed exclusive feeder does not stop for an unrelated global grid
     revision, but an explicit current physical deck rejection still revokes it. */
  if(a->owner.state==FPO_DECK&&a->owner.index<a->owner.plan.count){FPHVBridge*b=fphv_bridge(a,a->owner.plan.leg[a->owner.index].bridge);if(b&&b->edge.state==FPH_BLOCKED){a->reason=90;fpo_fail(&a->owner,fphv_owner_api(a));continue;}}
  if(a->streaming&&a->owner.state==FPO_DECK&&!fphv_stream_update(a,now)){fpo_fail(&a->owner,fphv_owner_api(a));continue;}

  if(a->lane_restart_pending){int ready=fphv_lane_restart(a);if(ready<0){a->reason=96;fphv_finish(a,a->identity,0);}continue;}
  if(!a->planned){
   unsigned before=a->session.next_pair,status=fps_tick(&a->session,fphp_adapter_api(&a->query_adapter),(void*)a->grid,a->identity,a->native_revision,1.2,.35,query_budget);
   if(a->session.next_pair!=before&&query_budget){query_budget--;fphv_query_cursor=(i+1)%FPHV_ACTORS;fphv_last_query=now;a->queries++;}
   if(status==FPH_INVALID||status==FPH_NO_ROUTE){if(fphv_lane_fallback(a))continue;a->reason=3+status;fphv_finish(a,a->identity,0);continue;}
   if(status!=FPH_ROUTE){
    if(fphv_rejected_terminal_cell(a)){
     a->reason=36;
     fphv_cancel_queries(a);
     fphv_finish(a,a->identity,0);
    }
    continue;
   }
   if(!a->session.plan.count){fphv_finish(a,a->identity,1);continue;}
   if(!a->crossing_entered){a->crossing_committed=0;for(unsigned j=0;j<a->session.plan.count;j++)if(a->session.plan.leg[j].kind==FPH_DECK){FPHVBridge*b=fphv_bridge(a,a->session.plan.leg[j].bridge);if(b){a->committed_span=fphv_traffic_span(&b->span);a->crossing_committed=1;a->crossing_entered=0;}break;}}
   if(fphv_lane_prepare(a))continue;
   if(!fpo_plan(&a->owner,&a->session.plan)){a->reason=8;fphv_finish(a,a->identity,0);continue;}a->planned=1;
  }
  /* Local entry uses the existing proved native ground leg; no bay detour or advance run reservation. */
  int traffic=fphv_traffic_admit(a);if(traffic<0){a->reason=traffic==-2?81:80;fphv_finish(a,a->identity,0);continue;}if(!traffic)continue;
  uint64_t event=atomic_exchange_explicit(&a->event,0,memory_order_acq_rel);if(event){a->events++;if((event&7)==FPO_EVENT_ARRIVED&&a->owner.state==FPO_GROUND)a->last_ground_arrival=event>>3;if((event&7)==FPO_EVENT_FAILED&&a->owner.state==FPO_GROUND&&atomic_load(&a->native_failure_command)==(event>>3))a->reason=50+atomic_load(&a->native_failure);fpo_event(&a->owner,a->identity,event>>3,(unsigned)(event&7));}
  if(a->owner.state==FPO_GROUND)fphv_poll_bank(a);
  if(a->owner.state==FPO_DECK)fphv_poll_deck(a);
  unsigned state=fpo_tick(&a->owner,fphv_owner_api(a));
  /* At most one extra owner step: consume only the exact stop acknowledgement
     just produced in this preparation scope, not arrival/failure/manual. */
  if(state==FPO_WAIT_STOP&&a->owner.command<(UINT64_MAX>>3)){
   uint64_t expected=(a->owner.command<<3)|FPO_EVENT_STOPPED;
   if(atomic_compare_exchange_strong_explicit(&a->event,&expected,0,memory_order_acq_rel,memory_order_acquire)){
    a->events++;if(fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_STOPPED)){
     state=fpo_tick(&a->owner,fphv_owner_api(a));if(state==FPO_DECK)atomic_fetch_add(&a->same_update_feeds,1);
    }
   }
  }
  atomic_store(&a->phase,state);atomic_store(&a->command,a->owner.command);
 }
}

static void fphv_prepare(void *local_service){
 if(!TryAcquireSRWLockExclusive(&prepare_lock))return;
 fphv_prepare_tick(local_service);
 ReleaseSRWLockExclusive(&prepare_lock);
}
