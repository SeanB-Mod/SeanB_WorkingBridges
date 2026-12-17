/* Complete or stop a session and issue the next native ground leg. */
static void fphv_status(FPHVActor*a){atomic_store(&a->report_session_status,a->session.status);atomic_store(&a->report_initialized,a->initialized);atomic_store(&a->report_planned,a->planned);atomic_store(&a->report_next_pair,a->session.next_pair);unsigned portals=0;for(unsigned i=0;i<a->bridges;i++)portals+=a->lane_portals[i]!=0;atomic_store(&a->report_commit,atomic_load(&a->crossing_committed));atomic_store(&a->report_entered,atomic_load(&a->crossing_entered));atomic_store(&a->report_portals,portals);atomic_store(&a->report_lane_fallback,a->lane_fallback);float flow_values[3]={(float)(isfinite(a->stream.authority)?a->stream.authority:-1),(float)(isfinite(a->stream.observed_progress)?a->stream.observed_progress:-1),(float)a->stream.lane};fphv_report_point(a->report_flow_values,flow_values);atomic_store(&a->report_flow_flags,a->streaming|(a->stream_paused<<1)|(a->stream.lane<<2));atomic_store(&a->report_flow_sent,a->stream.next);atomic_store(&a->report_flow_count,a->stream.count);atomic_store(&a->report_group_first,a->traffic_offer_leg);atomic_store(&a->report_group_end,a->traffic_group_end);atomic_store(&a->report_stage_state,a->staging_ground);atomic_store(&a->report_stage_leg,a->staging_leg);atomic_store(&a->report_stage_ready,a->staging_ready);atomic_store(&a->report_stage_queries,a->staging_queries);atomic_store(&a->report_stage_slot,a->staging_slot);fphv_report_point(a->report_original_goal,a->goal.p);atomic_store(&a->report_request_mode,a->mode);atomic_store(&a->report_reason,a->reason);atomic_store(&a->report_plan,a->owner.plan.count);atomic_store(&a->report_leg,a->owner.index);atomic_store(&a->report_queries,a->session.ground_count);atomic_store(&a->report_decks,a->deck_inputs);atomic_store(&a->report_native_revision,a->native_revision);atomic_store(&a->report_processed,a->processed);}
static void fphv_finish(void*c,FPHIdentity id,int success){
 FPHVActor*a=c;if(!fphv_alive(c,id)||atomic_load(&a->manual)||atomic_load(&a->published)!=id.intent)return;
 fps_release_certificates(&a->session);fphv_staging_discard(a,1);
 if(fpd_prepare_depth==1){void*local=(void*)read_pointer(a->service,0x338);if(readable(local,0x2d0)){void*owner=(void*)read_pointer(local,0x2c8);if(actual_node(owner,id.uid))fphv_clear_input(owner,id.uid);}}
 fphv_status(a);atomic_store(&a->active,0);atomic_store(&a->phase,success?FPO_DONE:FPO_FAILED);fphv_traffic_retire(a);
 if(success&&atomic_load(&a->traffic_deferred))return; /* old completion is not completion of the deferred destination */
 fphv_register(a->service,id.uid,a->callback);fphv_original_callback(a->callback,success?2:3);
}
static int fphv_stop(void*c,FPHIdentity id,uint64_t command){
 FPHVActor*a=c;if(!fphv_alive(c,id)||atomic_load(&a->published)!=id.intent)return 0;atomic_store(&a->phase,FPO_WAIT_STOP);atomic_store(&a->command,command);atomic_store(&a->stop_token,command);atomic_store(&a->stop_kind,2);
 atomic_store(&a->bank_stop_at,FPHV_NOW());atomic_store(&a->bank_ack_at,0);atomic_store(&a->bank_feed_at,0);atomic_store(&a->deck_proof_waits,0);
 /* An already idle, drained native feeder can use the existing guarded
    post-update stop acknowledgement immediately. Never do this for0/1. */
 if((a->owner.state==FPO_WAIT_STOP||a->owner.state==FPO_WAIT_GROUND_STOP)&&fphv_current(a,id)){
  void*local=(void*)read_pointer(a->service,0x338);
  if(fphv_idle_stop(a,local)){atomic_fetch_add(&a->fast_bank_stops,1);return 1;}
  if(!fphv_current(a,id)||atomic_load(&a->stop_token)!=command||atomic_load(&a->stop_kind)!=2)return 0;
 }
 atomic_fetch_add(&a->queued_bank_stops,1);fphv_clear(a->service,id.uid);return 1;
}
static int fphv_origin(FPHVActor*a,float body[3],double origin[3],void**owner_out,double maximum){
 void*local=(void*)read_pointer(a->service,0x338);if(!readable(local,0x2d0))return 0;void*owner=(void*)read_pointer(local,0x2c8);void*node=actual_node(owner,a->identity.uid);
 if(!node||!readable(node,0xe0)||!fphv_body(a,body))return 0;
 FPActualCurve*curve=(FPActualCurve*)((char*)node+0x30);memcpy(origin,curve->pose,24);
 float observed[3]={(float)origin[0],(float)origin[1],(float)origin[2]};fphv_report_point(a->report_origin,observed);
 if(!isfinite(origin[0])||!isfinite(origin[1])||!isfinite(origin[2])||hypot(origin[0]-body[0],origin[2]-body[2])>maximum)return 0;
 *owner_out=owner;return 1;
}
static int fphv_stock_prefix(FPHVActor*a,const float body[3],const double origin[3]){
 /* The native predictive origin must itself be supported stock ground; a
    proof from the body's XZ must not authorize a stale origin on a cliff. */
 FPSurveyGrid grid;if(!survey_grid((void*)a->grid,&grid)||!readable((void*)(a->grid+0x81c),4))return 0;
 float grade;memcpy(&grade,(void*)(a->grid+0x81c),4);if(!isfinite(grade)||grade<=0||grade>10)return 0;
 double distance=hypot(origin[0]-body[0],origin[2]-body[2]);if(distance>16)return 0;unsigned samples=(unsigned)ceil(distance/.5);if(!samples)samples=1;float previous=NAN;
 for(unsigned i=0;i<=samples;i++){
  double t=(double)i/samples,x=body[0]+(origin[0]-body[0])*t,z=body[2]+(origin[2]-body[2])*t;uint32_t cell;
  if(!fpg_cell(x,z,grid.ox,grid.oz,grid.step,grid.nx,grid.nz,&cell)){a->reason=11;return 0;}
  float height=fphv_terrain(a,x,z);if(!isfinite(height)||(!i&&(body[1]<height-.25f||body[1]>height+3.f))||(i&&fabsf(height-previous)>grade*distance/samples+.05)){a->reason=12;return 0;}previous=height;
 }
 return 1;
}
static int fphv_ground(void*c,FPHIdentity id,uint64_t command,const FPHLeg*leg){
 FPHVActor*a=c;
 if(!a->crossing_committed&&a->owner.index+1<a->owner.plan.count&&a->owner.plan.leg[a->owner.index+1].kind==FPH_DECK){FPHVBridge*b=fphv_bridge(a,a->owner.plan.leg[a->owner.index+1].bridge);if(b){a->committed_span=fphv_traffic_span(&b->span);a->crossing_committed=1;a->crossing_entered=0;}}
 a->streaming=a->stream_paused=0;FPHNode*n=fphv_node(a,leg->to);float body[3];double origin[3];void*owner;
 if(!n||!fphv_current(c,id)||!fphv_origin(a,body,origin,&owner,16)){a->reason=10;return 0;}(void)owner;
 if(!fphv_stock_prefix(a,body,origin))return 0;
 /* Polling the deck's physical end can precede consumption of its terminal
    input. Remove that private feeder before queuing native ground work. */
 if(a->owner.index&&a->owner.plan.leg[a->owner.index-1].kind==FPH_DECK){
  if(fpd_prepare_depth!=1||fpd_prepare_service!=(void*)read_pointer(a->service,0x338)||!fphv_clear_input){a->reason=15;return 0;}
  fphv_clear_input(owner,id.uid);
  atomic_fetch_add(&a->exit_clears,1);
 }
 FPNativePose32 goal=a->goal;
 /* The final request can be a reserved docking/approach transform. Terrain
    height is only a planning/support sample; preserve the original terminal
    pose and request mode byte-for-byte for the native facility approach. */
 int final=leg->to==a->session.plan.goal.id&&a->owner.index+1==a->owner.plan.count;
 if(!final){goal.p[0]=(float)n->x;goal.p[1]=(float)n->y;goal.p[2]=(float)n->z;}
 a->staging_ground=0;

 fphv_report_point(a->report_target,goal.p);
 int oriented=final&&a->mode==1;
 /* A shifted lane needs a forward approach. Give the stock driver the
    validated bank point and deck heading before it enters the span. */
 if(!final&&a->owner.index+1<a->owner.plan.count){
  const FPHLeg *next=&a->owner.plan.leg[a->owner.index+1];
  FPHVBridge *bridge=next->kind==FPH_DECK&&next->from==leg->to?fphv_bridge(a,next->bridge):NULL;
  if(bridge&&bridge->edge.state==FPH_APPROVED&&a->lane_portals[(unsigned)(bridge-a->bridge)]){
   const FPHNode *exit=fphv_node(a,next->to);
   if(exit&&hypot(exit->x-n->x,exit->z-n->z)>=.5){
    double yaw=atan2(exit->x-n->x,exit->z-n->z);
    goal.q[0]=goal.q[2]=0;
    goal.q[1]=(float)sin(yaw*.5);
    goal.q[3]=(float)cos(yaw*.5);
    oriented=1;
   }
  }
 }
 if(!final&&!oriented)atomic_fetch_add(&a->bank_position_requests,1);
 atomic_store(&a->ground_cells_known,0);FPSurveyGrid layout;uint32_t source_cell,target_cell;
 if(survey_grid((void*)a->grid,&layout)&&fpg_cell(origin[0],origin[2],layout.ox,layout.oz,layout.step,layout.nx,layout.nz,&source_cell)&&fpg_cell(goal.p[0],goal.p[2],layout.ox,layout.oz,layout.step,layout.nx,layout.nz,&target_cell)&&source_cell<=(UINTPTR_MAX-layout.flags)/4&&target_cell<=(UINTPTR_MAX-layout.flags)/4){
  void*source=(void*)(layout.flags+(size_t)source_cell*4),*target=(void*)(layout.flags+(size_t)target_cell*4);
  if(readable(source,4)&&readable(target,4)){atomic_store(&a->ground_source_cell,source_cell);atomic_store(&a->ground_target_cell,target_cell);atomic_store(&a->ground_source_flags,read_u32(source,0));atomic_store(&a->ground_target_flags,read_u32(target,0));atomic_store(&a->ground_cells_known,1);}
 }
 atomic_store(&a->phase,FPO_GROUND);atomic_store(&a->command,command);a->phase_started=FPHV_NOW();a->legs++;a->last_ground_arrival=0;a->bank_approach=0;
 if(oriented)original_travel_transform(a->service,id.uid,&goal,a->scalar);else original_travel_position(a->service,id.uid,goal.p,a->scalar);return 1;
}
