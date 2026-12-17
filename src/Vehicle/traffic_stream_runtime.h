/* Private deck streams share physical direction/authority, never raw curves.
   Native cancellation is used only when real traffic/proof conditions require
   a stop. Stable free-flow inputs are appended without rebuilding the curve. */
static double fphv_stream_shift(FPHVBridge*b,const FPHLeg*leg,const FPHNode*start){
 FPTSpan span=fphv_traffic_span(&b->span);double dx=span.bx-span.ax,dz=span.bz-span.az,len=hypot(dx,dz);int direction=leg->from==b->edge.a.id?1:-1;
 double p=((start->x-span.ax)*dx+(start->z-span.az)*dz)/len;return direction>0?p:len-p;
}
static double fphv_stream_limit(FPHVActor*a,FPHVBridge*b,const FPHLeg*leg,uint64_t now){
 float body[3];if(!fphv_body(a,body))return -INFINITY;double point[3]={body[0],body[1],body[2]};FPTSpan span=fphv_traffic_span(&b->span);int direction=fphv_flow_direction(a,leg,b);double len=hypot(span.bx-span.ax,span.bz-span.az),progress=fpf_along(span,point);if(direction<0)progress=len-progress;
 unsigned index=fphv_traffic_index(a);AcquireSRWLockExclusive(&fphv_traffic_lock);
 /* Reuse the common100ms position snapshot for all peers; our current point
    may be refreshed here without a native/physics query. */
 fpf_sample(&fphv_flow,index,a->identity.uid,point,now);fpf_release_gates(&fphv_flow,index,now);
 if(progress>=len-50)fpf_gate(&fphv_traffic,&fphv_flow,index,span,direction,1,now);
 double limit=fpf_authority(&fphv_traffic,&fphv_flow,index,span,direction,now);ReleaseSRWLockExclusive(&fphv_traffic_lock);return limit;
}
static int fphv_stream_pause(FPHVActor*a,uint64_t now){
 if(a->stream_paused||a->owner.state!=FPO_DECK)return 1;
 if(!fpo_next_command(&a->owner))return 0;a->owner.state=FPO_WAIT_STOP;a->owner.event=0;a->stream_paused=1;a->stream.opened=0;a->stream_pause_at=now;
 return fphv_stop(a,a->identity,a->owner.command);
}
static int fphv_stream_update(FPHVActor*a,uint64_t now){
 if(!a->streaming||a->owner.state!=FPO_DECK||a->owner.index>=a->owner.plan.count)return 1;
 const FPHLeg*leg=&a->owner.plan.leg[a->owner.index];FPHVBridge*b=fphv_bridge(a,leg->bridge);if(!b||!a->stream.valid)return 0;
 if(b->edge.state==FPH_BLOCKED){a->reason=90;return 0;}
 unsigned proof_current=0,lane_ok=0;uint64_t serial=0;
 AcquireSRWLockShared(&fphv_proof_lock);FPHVProofSet*p=&fphv_proofs;
 if(p->valid&&p->grid==a->grid&&p->native_revision==a->native_revision&&p->epoch==a->epoch&&p->world==a->world&&p->revision==a->identity.revision){
  serial=p->serial;for(unsigned j=0;j<p->count;j++)if(fphv_span_equal(&b->span,&p->proof[j].span)&&p->proof[j].state==FPH_APPROVED){proof_current=1;lane_ok=p->lane[j].state==2;}
 }
 ReleaseSRWLockShared(&fphv_proof_lock);
 /* A stable committed scene does not stop merely because its periodic proof
    age crossed5s. A new revision or new lane rejection revokes continuation. */
 if((a->stream_revision!=a->native_revision&&!proof_current)||(a->stream.lane&&serial!=a->stream_proof_serial&&!lane_ok))return fphv_stream_pause(a,now);
 if(proof_current){a->stream_revision=a->native_revision;a->stream_proof_serial=serial;}
 float raw[3];if(!fphv_body(a,raw))return 0;double body[3]={raw[0],raw[1],raw[2]},progress,distance;
 if(!fpds_position(&a->stream,body,&progress,&distance)){a->reason=95;return 0;}
 double authority=fphv_stream_limit(a,b,leg,now)-fphv_stream_shift(b,leg,&a->stream.request.a);
 if(!isfinite(authority)||(!a->stream.finished&&authority<a->stream.length-.001&&authority-progress<=8))return fphv_stream_pause(a,now);
 void*local=(void*)read_pointer(a->service,0x338);if(!readable(local,0x2d0))return 0;void*owner=(void*)read_pointer(local,0x2c8);
 FPDNative binding={fphv_input,fphv_terminal,fphv_clear_input,owner,a->identity.uid,a->owner.command,a->owner.command-1,a->identity,fphv_input_current,a,fphv_alive,local,1};
 return fpds_emit(&a->stream,fpd_native_api(&binding),authority,progress);
}
