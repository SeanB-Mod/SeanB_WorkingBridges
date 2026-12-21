/* Process route annotations and expose outstanding deck proof requests to the game. */
static void fphv_annotation(const char*value){
 if(value&&fphp_command(value))return;
 if(!value)return;size_t size=0;while(size<1024&&value[size])size++;if(size==1024)return;
 unsigned long long task_uid=0,task_target=0;unsigned task_kind=0,task_active=0;int task_used=0;
 if(sscanf(value,"P3 TASK %llx %u %u %llx%n",&task_uid,&task_kind,&task_active,&task_target,&task_used)==4&&!value[task_used]){
  if(!atomic_load(&water_world_active)||!task_uid||task_uid>UINT64_C(9007199254740991)||task_target>UINT64_C(9007199254740991)||task_kind<1||task_kind>3||task_active>1)return;
  unsigned world=atomic_load(&guest_graph_world),epoch=atomic_load(&nature_world_epoch);
  AcquireSRWLockExclusive(&fphv_task_tag_lock);
  if(world!=fphv_task_tag_world||epoch!=fphv_task_tag_epoch){memset(fphv_task_tag,0,sizeof(fphv_task_tag));fphv_task_tag_world=world;fphv_task_tag_epoch=epoch;fphv_task_tag_overflow=0;}
  unsigned index=FPHV_ACTORS;
  for(unsigned i=0;i<FPHV_ACTORS;i++)if(fphv_task_tag[i].uid==task_uid){index=i;break;}
  if(task_active){
   if(index==FPHV_ACTORS)for(unsigned i=0;i<FPHV_ACTORS;i++)if(!fphv_task_tag[i].uid||!fphv_task_tag[i].active){index=i;break;}
   if(index<FPHV_ACTORS)fphv_task_tag[index]=(FPHVTaskTag){task_uid,task_target,task_kind,1};else fphv_task_tag_overflow=1;
  }else if(index<FPHV_ACTORS&&fphv_task_tag[index].kind==task_kind&&fphv_task_tag[index].target==task_target)fphv_task_tag[index].active=0;
  ReleaseSRWLockExclusive(&fphv_task_tag_lock);return;
 }
 unsigned long long serial=0;int used=0;
 unsigned ui_stage=0;if(sscanf(value,"H1 UI %u%n",&ui_stage,&used)==1&&!value[used]&&ui_stage<=5){atomic_store(&fphv_ui_stage,ui_stage);return;}used=0;
 if(sscanf(value,"H1 BEGIN %llu%n",&serial,&used)==1&&!value[used]&&serial){
  uintptr_t grid=atomic_load(&fphv_proof_grid);if(!grid)return;
  AcquireSRWLockExclusive(&fphv_proof_lock);FPHVProofSet *set=&fphv_pending_proofs;memset(set,0,sizeof(*set));
  set->serial=serial;set->intent=atomic_load(&fphv_intent);set->epoch=atomic_load(&nature_world_epoch);set->world=atomic_load(&guest_graph_world);set->revision=atomic_load(&bank_revision);set->native_revision=atomic_load(&fphv_proof_native_revision);set->grid=grid;
  ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 FPHVFailure failure={0};unsigned row=0;
 if(sscanf(value,"H2 F %llu %u %u %u %u %u %f %f %f %d %f %f%n",&serial,&row,&failure.stage,&failure.part,&failure.sample,&failure.phase,&failure.x,&failure.y,&failure.z,&failure.hits,&failure.distance,&failure.normal,&used)==12&&!value[used]){
  if(!row||row>FPH_SPANS||failure.stage<1||failure.stage>5||failure.part>3||failure.phase>3||failure.sample>4096||failure.hits < -1||failure.hits>10000||!isfinite(failure.x)||!isfinite(failure.y)||!isfinite(failure.z)||!isfinite(failure.distance)||!isfinite(failure.normal)||fabsf(failure.x)>100000||fabsf(failure.y)>100000||fabsf(failure.z)>100000)return;
  AcquireSRWLockExclusive(&fphv_proof_lock);if(fphv_pending_proofs.serial==serial)fphv_pending_proofs.failure[row-1]=failure;ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 used=0;FPHVLane lane={0};
 if(sscanf(value,"H4 L %llu %u %u %f%n",&serial,&row,&lane.state,&lane.offset,&used)==4&&!value[used]){
  if(!row||row>FPH_SPANS||lane.state>2||!isfinite(lane.offset)||(lane.state==2?fabsf(lane.offset-(float)FPF_LANE)>.001f:fabsf(lane.offset)>.001f))return;
  AcquireSRWLockExclusive(&fphv_proof_lock);if(fphv_pending_proofs.serial==serial&&row==fphv_pending_proofs.count+1)fphv_pending_proofs.lane[row-1]=lane;ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 used=0;unsigned continuous=0;
 if(sscanf(value,"H6 P %llu %u %u%n",&serial,&row,&continuous,&used)==3&&!value[used]){
  if(!row||row>FPH_SPANS||continuous!=1)return;
  AcquireSRWLockExclusive(&fphv_proof_lock);if(fphv_pending_proofs.serial==serial&&row==fphv_pending_proofs.count+1&&fphv_pending_proofs.lane[row-1].state==2)fphv_pending_proofs.lane[row-1].continuous=1;ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 used=0;unsigned long long entity=0;
 if(sscanf(value,"H3 C %llu %u %u %llu %u %f %f %f %f %f %d %f%n",&serial,&row,&failure.detail,&entity,&failure.world_hit,&failure.hx,&failure.hy,&failure.hz,&failure.nx,&failure.nz,&failure.terrain_hits,&failure.terrain_distance,&used)==12&&!value[used]){
  if(!row||row>FPH_SPANS||failure.detail>7||failure.world_hit>1||entity>UINT64_C(9007199254740991)||failure.terrain_hits< -1||failure.terrain_hits>10000||!isfinite(failure.hx)||!isfinite(failure.hy)||!isfinite(failure.hz)||!isfinite(failure.nx)||!isfinite(failure.nz)||!isfinite(failure.terrain_distance)||fabsf(failure.hx)>100000||fabsf(failure.hy)>100000||fabsf(failure.hz)>100000)return;
  AcquireSRWLockExclusive(&fphv_proof_lock);
  if(fphv_pending_proofs.serial==serial&&fphv_pending_proofs.failure[row-1].stage){FPHVFailure*f=&fphv_pending_proofs.failure[row-1];f->detail=failure.detail;f->entity=entity;f->world_hit=failure.world_hit;f->hx=failure.hx;f->hy=failure.hy;f->hz=failure.hz;f->nx=failure.nx;f->nz=failure.nz;f->terrain_hits=failure.terrain_hits;f->terrain_distance=failure.terrain_distance;}
  ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 used=0;
 FPHVProof p={0};unsigned state=0;
 if(sscanf(value,"H1 D %llu %f %f %f %f %f %f %f %f %f %u %u %u%n",&serial,&p.span.ax,&p.span.ay,&p.span.az,&p.span.bx,&p.span.by,&p.span.bz,&p.span.half_width,&p.bank_y[0],&p.bank_y[1],&p.extend[0],&p.extend[1],&state,&used)==13&&!value[used]){
  const float*fields=(const float*)&p.span;for(unsigned k=0;k<7;k++)if(!isfinite(fields[k])||fabsf(fields[k])>100000)return;
  if(!isfinite(p.bank_y[0])||!isfinite(p.bank_y[1])||fabsf(p.bank_y[0])>100000||fabsf(p.bank_y[1])>100000||p.span.half_width<1||p.span.half_width>20||p.extend[0]>1||p.extend[1]>1||(state!=FPH_BLOCKED&&state!=FPH_APPROVED))return;
  p.state=state;AcquireSRWLockExclusive(&fphv_proof_lock);
  if(fphv_pending_proofs.serial==serial&&fphv_pending_proofs.count<FPH_SPANS)fphv_pending_proofs.proof[fphv_pending_proofs.count++]=p;
  ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 unsigned count=0;
 if(sscanf(value,"H1 END %llu %u%n",&serial,&count,&used)==2&&!value[used]){
  AcquireSRWLockExclusive(&fphv_proof_lock);FPHVProofSet*p=&fphv_pending_proofs;
  if(serial==p->serial&&count==p->count&&count&&p->epoch==atomic_load(&nature_world_epoch)&&p->world==atomic_load(&guest_graph_world)&&p->revision==atomic_load(&bank_revision)&&p->grid==atomic_load(&fphv_proof_grid)&&p->native_revision==atomic_load(&fphv_proof_native_revision)){static _Atomic unsigned batches;if(atomic_fetch_add(&batches,1)<32){char report[120];snprintf(report,sizeof(report),"Ranger validated span set count=%u revision=%u\r\n",count,p->revision);failure_log_line(report);}
  p->valid=1;p->observed_at=FPHV_NOW();fphv_proofs=*p;atomic_store(&fphv_proof_background,0);atomic_store(&fphv_proof_needed,0);}
  ReleaseSRWLockExclusive(&fphv_proof_lock);return;
 }
 if(!strcmp(value,"H1 REPORT")){
  atomic_store(&fphv_route_detail_requested,1);
  char line[400];
  AcquireSRWLockShared(&fphv_grid_report_lock);
  uint32_t raw[3];float geometry[3];for(unsigned i=0;i<3;i++)raw[i]=atomic_load(&fphv_grid_fields[i+2]);memcpy(geometry,raw,sizeof(geometry));
  snprintf(line,sizeof(line),"FP215H27 entry_grid uid=%llx stage=%u nonnull=%u nx=%u nz=%u step=%g ox=%g oz=%g flags_readable=%u matches_proof_grid=%u\r\n",(unsigned long long)atomic_load(&fphv_grid_uid),atomic_load(&fphv_grid_stage),atomic_load(&fphv_grid_nonnull),atomic_load(&fphv_grid_fields[0]),atomic_load(&fphv_grid_fields[1]),(double)geometry[0],(double)geometry[1],(double)geometry[2],atomic_load(&fphv_grid_flags_readable),atomic_load(&fphv_grid_matches_proof));ReleaseSRWLockShared(&fphv_grid_report_lock);startup_log_line(line);
  snprintf(line,sizeof(line),"FP215H9 native_region_checks=%u native_region_rejected=%u\r\n",atomic_load(&fphp_region_checks),atomic_load(&fphp_region_rejected));startup_log_line(line);
  snprintf(line,sizeof(line),"FP215H7 deck_ui_stage=%u (99=not-called,0=started,1=snapshot-error,2=no-valid-records,3=vector-api,4=physics-api,5=annotation)\r\n",atomic_load(&fphv_ui_stage));startup_log_line(line);
  FPHVProofSet *details=HeapAlloc(GetProcessHeap(),0,sizeof(*details));if(!details)return;
  AcquireSRWLockShared(&fphv_proof_lock);*details=fphv_proofs;ReleaseSRWLockShared(&fphv_proof_lock);
  snprintf(line,sizeof(line),"FP215H37 proof_cache valid=%u serial=%llu age_ms=%llu physical_native_revision=%u current_native_revision=%u query_cursor=%u work_budget=2 cadence_ms=20 background_refresh=%u\r\n",details->valid,(unsigned long long)details->serial,(unsigned long long)(details->valid&&FPHV_NOW()>=details->observed_at?FPHV_NOW()-details->observed_at:0),details->native_revision,atomic_load(&fphv_proof_native_revision),atomic_load(&fphv_query_cursor),atomic_load(&fphv_proof_background));startup_log_line(line);
  for(unsigned j=0;j<details->count;j++)if(details->proof[j].state==FPH_BLOCKED||details->failure[j].stage){FPHVFailure*f=&details->failure[j];FPSpan*p=&details->proof[j].span;
   snprintf(line,sizeof(line),"FP215H27 deck_failure serial=%llu row=%u stage=%u part=%u sample=%u phase=%u at=%.3f,%.3f,%.3f hits=%d distance=%.4f normalY=%.4f span=%.3f,%.3f,%.3f->%.3f,%.3f,%.3f\r\n",(unsigned long long)details->serial,j+1,f->stage,f->part,f->sample,f->phase,f->x,f->y,f->z,f->hits,f->distance,f->normal,p->ax,p->ay,p->az,p->bx,p->by,p->bz);startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H29 collision_detail serial=%llu row=%u detail=%u entity=%llu world_hit=%u contact=%.4f,%.4f,%.4f normalXZ=%.4f,%.4f terrain_hits=%d terrain_distance=%.4f\r\n",(unsigned long long)details->serial,j+1,f->detail,(unsigned long long)f->entity,f->world_hit,f->hx,f->hy,f->hz,f->nx,f->nz,f->terrain_hits,f->terrain_distance);startup_log_line(line);
  }
  for(unsigned j=0;j<details->count;j++)if(details->lane[j].state){snprintf(line,sizeof(line),"FP215H37 lane_proof serial=%llu row=%u state=%u offset=%.2f half_width=%.2f\r\n",(unsigned long long)details->serial,j+1,details->lane[j].state,details->lane[j].offset,details->proof[j].span.half_width);startup_log_line(line);}
  HeapFree(GetProcessHeap(),0,details);
  FPHVTaskTag tags[FPHV_ACTORS];unsigned tag_overflow=0,tag_current=0;
  AcquireSRWLockShared(&fphv_task_tag_lock);tag_current=fphv_task_tag_world==atomic_load(&guest_graph_world)&&fphv_task_tag_epoch==atomic_load(&nature_world_epoch);memcpy(tags,fphv_task_tag,sizeof(tags));tag_overflow=fphv_task_tag_overflow;ReleaseSRWLockShared(&fphv_task_tag_lock);
  if(tag_current)for(unsigned i=0;i<FPHV_ACTORS;i++)if(tags[i].uid){
   unsigned known=0;for(unsigned k=0;k<FPHV_ACTORS;k++)if(atomic_load(&fphv_actor[k].uid)==tags[i].uid&&fphv_actor[k].epoch==atomic_load(&nature_world_epoch)&&fphv_actor[k].world==atomic_load(&guest_graph_world)){known=1;break;}
   snprintf(line,sizeof(line),"FP215H30 vehicle_task uid=%llx kind=%u active=%u target=%llx actor_known=%u overflow=%u\r\n",(unsigned long long)tags[i].uid,tags[i].kind,tags[i].active,(unsigned long long)tags[i].target,known,tag_overflow);startup_log_line(line);
  }
  unsigned decks_approved=0,decks_blocked=0;AcquireSRWLockShared(&fphv_proof_lock);for(unsigned i=0;i<fphv_proofs.count;i++){decks_approved+=fphv_proofs.proof[i].state==FPH_APPROVED;decks_blocked+=fphv_proofs.proof[i].state==FPH_BLOCKED;}ReleaseSRWLockShared(&fphv_proof_lock);
  snprintf(line,sizeof(line),"FP215H6 saved_failure=%u ground_outcomes=%u arrival_candidate=%u deck_approved=%u deck_blocked=%u\r\n",atomic_load(&fphp_last_reason),atomic_load(&fphp_report_ground),atomic_load(&fphp_report_goal),decks_approved,decks_blocked);startup_log_line(line);
  snprintf(line,sizeof(line),"FP215H3 preflight state=%u last=%u reason=%u captures=%u ticks=%u waiting=%u\r\n",atomic_load(&fphp_status),atomic_load(&fphp_last_outcome),atomic_load(&fphp_report_reason),atomic_load(&fphp_captures),atomic_load(&fphp_ticks),atomic_load(&fphp_waiting));startup_log_line(line);
  snprintf(line,sizeof(line),"FP215H2 entry calls=%u context_misses=%u\r\n",atomic_load(&fphv_entries),atomic_load(&fphv_context_misses));startup_log_line(line);
  for(unsigned i=1;i<12;i++){snprintf(line,sizeof(line),"FP215H2 entry rejection=%u count=%u\r\n",i,atomic_load(&fphv_rejected[i]));startup_log_line(line);}
  for(unsigned i=0;i<FPHV_ACTORS;i++){FPHVActor*a=&fphv_actor[i];uint64_t uid=atomic_load(&a->uid);if(!uid)continue;
   snprintf(line,sizeof(line),"FP215 hybrid uid=%llx active=%u state=%u intent=%llu processed=%llu reason=%u proofs=%u plan=%u/%u decks=%u native_revision=%u\r\n",(unsigned long long)uid,atomic_load(&a->active),atomic_load(&a->phase),(unsigned long long)atomic_load(&a->published),(unsigned long long)atomic_load(&a->report_processed),atomic_load(&a->report_reason),atomic_load(&a->report_queries),atomic_load(&a->report_leg),atomic_load(&a->report_plan),atomic_load(&a->report_decks),atomic_load(&a->report_native_revision));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 handoff uid=%llx kind=%u token=%llu ack=%llu native_seen=%u native_state=%u queued=%llu idle_stops=%u notified_stops=%u\r\n",(unsigned long long)uid,atomic_load(&a->stop_kind),(unsigned long long)atomic_load(&a->stop_token),(unsigned long long)atomic_load(&a->stop_ack),atomic_load(&a->report_stop_seen),atomic_load(&a->report_stop_state),(unsigned long long)atomic_load(&a->report_stop_queue),atomic_load(&a->idle_stops),atomic_load(&a->stop_notifies));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 original_goal uid=%llx mode=%u xyz=%.6f,%.6f,%.6f native_failure=%u failure_command=%llu\r\n",(unsigned long long)uid,atomic_load(&a->report_request_mode),fphv_report_value(a->report_original_goal),fphv_report_value(a->report_original_goal+1),fphv_report_value(a->report_original_goal+2),atomic_load(&a->native_failure),(unsigned long long)atomic_load(&a->native_failure_command));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 traffic uid=%llx admitted=%u waiting=%u holds=%u blocker=%llx deferred=%u fault=%u\r\n",(unsigned long long)uid,atomic_load(&a->traffic_admitted),atomic_load(&a->traffic_waiting),atomic_load(&a->traffic_holds),(unsigned long long)atomic_load(&a->traffic_blocker),atomic_load(&a->traffic_deferred),atomic_load(&a->traffic_fault));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H37 planning uid=%llx initialized=%u planned=%u status=%u physical_wait=%u next_pair=%u\r\n",(unsigned long long)uid,atomic_load(&a->report_initialized),atomic_load(&a->report_planned),atomic_load(&a->report_session_status),atomic_load(&a->proof_waiting),atomic_load(&a->report_next_pair));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H37 continuity uid=%llx committed=%u entered=%u shifted_bridges=%u centre_fallback=%u pending_goal=%u coalesced=%llu\r\n",(unsigned long long)uid,atomic_load(&a->report_commit),atomic_load(&a->report_entered),atomic_load(&a->report_portals),atomic_load(&a->report_lane_fallback),atomic_load(&a->traffic_deferred),(unsigned long long)atomic_load(&a->coalesced_updates));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H37 flow uid=%llx flags=%u inputs=%u/%u authority=%.3f progress=%.3f group=%u:%u bay_state=%u bay_leg=%u bay_ready=%u bay_slot=%d bay_queries=%u\r\n",(unsigned long long)uid,atomic_load(&a->report_flow_flags),atomic_load(&a->report_flow_sent),atomic_load(&a->report_flow_count),fphv_report_value(a->report_flow_values),fphv_report_value(a->report_flow_values+1),atomic_load(&a->report_group_first),atomic_load(&a->report_group_end),atomic_load(&a->report_stage_state),atomic_load(&a->report_stage_leg),atomic_load(&a->report_stage_ready),atomic_load(&a->report_stage_slot),atomic_load(&a->report_stage_queries));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 restart_geometry uid=%llx splits=%u lateral=%.3f usable=%.3f along=%.3f\r\n",(unsigned long long)uid,atomic_load(&a->split_starts),fphv_report_value(a->restart_geometry),fphv_report_value(a->restart_geometry+1),fphv_report_value(a->restart_geometry+2));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 bank_timing uid=%llx idle_fast=%u queued=%u same_update=%u proof_waits=%u stop_at=%llu ack_at=%llu feed_at=%llu\r\n",(unsigned long long)uid,atomic_load(&a->fast_bank_stops),atomic_load(&a->queued_bank_stops),atomic_load(&a->same_update_feeds),atomic_load(&a->deck_proof_waits),(unsigned long long)atomic_load(&a->bank_stop_at),(unsigned long long)atomic_load(&a->bank_ack_at),(unsigned long long)atomic_load(&a->bank_feed_at));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 owned_cancel_cleanup uid=%llx notifications=%u other6=%u provider_clears=%u last_phase=%u last_kind=%u last_command=%llu last_event=%llu\r\n",(unsigned long long)uid,atomic_load(&a->cleanup_notifications),atomic_load(&a->unmatched_cleanup),atomic_load(&a->provider_clears),atomic_load(&a->cleanup_phase),atomic_load(&a->cleanup_kind),(unsigned long long)atomic_load(&a->cleanup_command),(unsigned long long)atomic_load(&a->cleanup_event));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 rolling_banks uid=%llx entries=%u exits=%u\r\n",(unsigned long long)uid,atomic_load(&a->early_entries),atomic_load(&a->early_exits));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215H27 transitions uid=%llx exit_clears=%u bank_positions=%u cells_known=%u source=%08x/%08x target=%08x/%08x\r\n",(unsigned long long)uid,atomic_load(&a->exit_clears),atomic_load(&a->bank_position_requests),atomic_load(&a->ground_cells_known),atomic_load(&a->ground_source_cell),atomic_load(&a->ground_source_flags),atomic_load(&a->ground_target_cell),atomic_load(&a->ground_target_flags));startup_log_line(line);
   snprintf(line,sizeof(line),"FP215 positions uid=%llx body=%.3f,%.3f,%.3f native_origin=%.3f,%.3f,%.3f leg_target=%.3f,%.3f,%.3f\r\n",(unsigned long long)uid,fphv_report_value(a->report_body),fphv_report_value(a->report_body+1),fphv_report_value(a->report_body+2),fphv_report_value(a->report_origin),fphv_report_value(a->report_origin+1),fphv_report_value(a->report_origin+2),fphv_report_value(a->report_target),fphv_report_value(a->report_target+1),fphv_report_value(a->report_target+2));startup_log_line(line);
  }
 }
}
__declspec(dllexport) int FP_HybridNeedsDeckProof(void*state){
 (void)state;if(!fphv_ready||!atomic_load(&water_world_active)||!atomic_load(&fphv_proof_needed))return 0;
 if(atomic_load(&fphv_proof_background)){
  AcquireSRWLockShared(&fphv_proof_lock);unsigned current=fphv_proofs.valid&&fphv_proofs.world==atomic_load(&guest_graph_world)&&fphv_proofs.epoch==atomic_load(&nature_world_epoch)&&fphv_proofs.revision==atomic_load(&bank_revision)&&fphv_proofs.grid==atomic_load(&fphv_proof_grid);ReleaseSRWLockShared(&fphv_proof_lock);
  if(current)return 1;atomic_store(&fphv_proof_background,0);
 }
 if(atomic_load(&fphp_waiting))return 1;
 for(unsigned i=0;i<FPHV_ACTORS;i++){FPHVActor*a=&fphv_actor[i];if(atomic_load_explicit(&a->uid,memory_order_acquire)&&atomic_load(&a->active)&&!atomic_load(&a->manual)&&atomic_load(&a->proof_waiting)&&a->epoch==atomic_load(&nature_world_epoch)&&a->world==atomic_load(&guest_graph_world))return 1;}
 atomic_store(&fphv_proof_needed,0);return 0;
}
