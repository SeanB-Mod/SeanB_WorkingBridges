/* Refresh connected spans and join a supported deck from the current position. */
static int fphv_span_equal(const FPSpan*,const FPSpan*);
static int fphv_refresh_locked(FPHVActor*a,const FPHVProofSet *proof){
 if(!proof->valid||proof->grid!=a->grid||proof->native_revision!=a->native_revision||proof->epoch!=a->epoch||proof->world!=a->world||proof->revision!=a->identity.revision){
  for(unsigned i=0;i<a->bridges;i++)if(a->bridge[i].edge.state!=FPH_UNKNOWN){a->bridge[i].edge.state=FPH_UNKNOWN;fps_bridge_proof(&a->session,a->bridge[i].edge.id,a->identity,FPH_UNKNOWN);}
  /* Let the first stock start-to-goal check answer before requesting costly
     bridge physics for a trip which may never need any bridge. */
  unsigned needed=a->session.node_count&&!a->session.ground_eligible[0];
  if(a->planned)for(unsigned j=a->owner.index;j<a->owner.plan.count;j++)if(a->owner.plan.leg[j].kind==FPH_DECK){needed=1;break;}
  for(unsigned i=0;!needed&&i<a->session.ground_count;i++)if(a->session.ground[i].from==1&&a->session.ground[i].to==2&&a->session.ground[i].state==FPH_BLOCKED)needed=1;
  atomic_store(&a->proof_waiting,needed);if(needed)atomic_store(&fphv_proof_needed,1);return 0;
 }
 for(unsigned i=0;i<a->bridges;i++){
  FPHVBridge*b=&a->bridge[i];const FPHVProof*p=NULL;
  for(unsigned j=0;j<proof->count;j++)if(fphv_span_equal(&b->span,&proof->proof[j].span)){if(p)return -1;p=&proof->proof[j];}
  if(!p)return -1;
  /* Split-on-deck starts share the same physical span; any changed bank
     height will fail the ordinary body/connector support guard before input. */
  unsigned state=p->state;unsigned bi=(unsigned)(b-a->bridge);const FPHVBridge*shape=a->lane_portals[bi]?&a->lane_original[bi]:b;
  if(a->lane_portals[bi]){unsigned pi=(unsigned)(p-proof->proof);if(proof->lane[pi].state!=2||!proof->lane[pi].continuous)state=FPH_BLOCKED;}
  const FPSpan*sp=&b->span;double dx=sp->bx-sp->ax,dz=sp->bz-sp->az,len=hypot(dx,dz);if(len<.5)return -1;
  double x[2]={sp->ax-p->extend[0]*2.5*dx/len,sp->bx+p->extend[1]*2.5*dx/len},z[2]={sp->az-p->extend[0]*2.5*dz/len,sp->bz+p->extend[1]*2.5*dz/len};
  FPHNode ends[2]={shape->edge.a,shape->edge.b};
  for(unsigned k=0;k<2;k++)for(unsigned j=0;j<2;j++)if(hypot(ends[k].x-x[j],ends[k].z-z[j])<.02&&fabs(ends[k].y-p->bank_y[j])>.2)state=FPH_BLOCKED;
  if(b->edge.state!=state){b->edge.state=state;fps_bridge_proof(&a->session,b->edge.id,a->identity,state);}
 }
 unsigned needed=a->session.node_count&&!a->session.ground_eligible[0];
 if(a->planned)for(unsigned j=a->owner.index;j<a->owner.plan.count;j++)if(a->owner.plan.leg[j].kind==FPH_DECK){needed=1;break;}
 for(unsigned i=0;!needed&&i<a->session.ground_count;i++)if(a->session.ground[i].from==1&&a->session.ground[i].to==2&&a->session.ground[i].state==FPH_BLOCKED)needed=1;
 if(needed&&proof->observed_at&&FPHV_NOW()>proof->observed_at+5000){
  atomic_store(&fphv_proof_background,1);atomic_store(&fphv_proof_needed,1);
 }
 atomic_store(&a->proof_waiting,0);return 1;
}
/* Only numeric comparisons and atomic flags run under this read lock. */
static int fphv_refresh_decks(FPHVActor*a){
 AcquireSRWLockShared(&fphv_proof_lock);
 int result=fphv_refresh_locked(a,&fphv_proofs);
 ReleaseSRWLockShared(&fphv_proof_lock);
 return result;
}
#include "../traffic_stream_runtime.h"
/* Resume only on the supported core and within the already approved
   direction's lane. The stock curve origin stays the feeder's origin. */
static int fphv_deck_join(const FPHVBridge *bridge,const FPHNode *core_start,
                         const FPHNode *core_end,const float body[3],
                         const double origin[3],FPHNode *join){
 double dx=core_end->x-core_start->x,dz=core_end->z-core_start->z,length=hypot(dx,dz);
 if(bridge->edge.state!=FPH_APPROVED||length<2||fabs(origin[1])>.001)return 0;
 double ux=dx/length,uz=dz/length;
 double ox=origin[0]-core_start->x,oz=origin[2]-core_start->z;
 double along=ox*ux+oz*uz;
 if(along<.5||along>length-1||fabs(-ox*uz+oz*ux)>.45)return 0;
 FPHNode candidate={core_start->id,core_start->x+along*ux,core_start->y+(core_end->y-core_start->y)*along/length,core_start->z+along*uz};
 double bx=body[0]-candidate.x,bz=body[2]-candidate.z;
 double advance=bx*ux+bz*uz;
 if(advance<-.45||advance>1.5||fabs(-bx*uz+bz*ux)>.75||
    hypot(body[0]-origin[0],body[2]-origin[2])>1.9)return 0;
 double px=bridge->span.bx-bridge->span.ax,pz=bridge->span.bz-bridge->span.az;
 double span_length=hypot(px,pz),usable=bridge->span.half_width-1.2-.35;
 if(span_length<.5||usable<=0||
    fabs((-(body[0]-bridge->span.ax)*pz+(body[2]-bridge->span.az)*px)/span_length)>usable)return 0;
 double support=candidate.y+(core_end->y-core_start->y)*advance/length;
 if(body[1]<support-.25||body[1]>support+3)return 0;
 *join=candidate;
 return 1;
}
static int fphv_deck(void*c,FPHIdentity id,uint64_t command,const FPHLeg*leg){
 FPHVActor*a=c;a->staging_ground=0;int fresh=fphv_refresh_decks(a);if(!fresh){atomic_fetch_add(&a->deck_proof_waits,1);return 2;}if(fresh<0)return 0;
 FPHVBridge*b=fphv_bridge(a,leg->bridge);FPHNode*from=fphv_node(a,leg->from),*to=fphv_node(a,leg->to);float body[3];double origin[3];void*owner;
 if(!b||b->edge.state!=FPH_APPROVED||!from||!to||!fphv_current(c,id)||!fphv_origin(a,body,origin,&owner,8)||fabs(origin[1])>.001){a->reason=20;return 0;}
 FPDRequest request={0};request.identity=id;request.command=command;request.stop_acknowledged=command-1;request.a=*from;request.b=*to;request.half_width=b->edge.half_width;request.radius=1.2;request.margin=.35;request.deck_proof_current=b->edge.state==FPH_APPROVED;request.banks=1;
 float target[3]={(float)to->x,(float)to->y,(float)to->z};fphv_report_point(a->report_target,target);
 if(from->id==b->edge.a.id){request.core_a=b->core_a;request.core_b=b->core_b;}else{request.core_a=b->core_b;request.core_b=b->core_a;}
 for(unsigned k=0;k<3;k++){request.body[k]=body[k];request.curve_origin[k]=origin[k];}
 if(a->bank_approach==2){
  FPHNode join;
  if(!fphv_deck_join(b,&request.core_a,&request.core_b,body,origin,&join)){
   a->reason=45;
   return 0;
  }
  request.a=request.core_a=join;
 }
 if(a->bank_approach!=2&&a->owner.index&&(a->last_ground_arrival||a->bank_approach)&&a->owner.plan.leg[a->owner.index-1].kind==FPH_GROUND&&a->owner.plan.leg[a->owner.index-1].to==from->id&&fphv_stock_prefix(a,body,origin))request.bank_prefix_ground=1;
 a->deck_prefix=request.bank_prefix_ground;
 request.position_end=a->owner.index+1<a->owner.plan.count&&a->owner.plan.leg[a->owner.index+1].kind==FPH_GROUND;
 FPDNative binding={fphv_input,fphv_terminal,fphv_clear_input,owner,id.uid,command,command-1,id,fphv_input_current,a,fphv_alive,fpd_prepare_service,1};
 atomic_store(&a->phase,FPO_DECK);atomic_store(&a->command,command);
 /* Fully submit the crossing once; no partial traffic-authority refill.
    Use a side lane only when both physical lanes were actually approved. */
 a->streaming=a->stream_paused=0;unsigned result;
 result=fpd_submit(&request,fpd_native_api(&binding));

if(result!=FPD_SUBMITTED){a->reason=21+result;return 0;}if(!a->crossing_committed){a->committed_span=fphv_traffic_span(&b->span);a->crossing_committed=1;a->crossing_entered=1;}a->last_ground_arrival=0;a->bank_approach=0;a->reason=0;a->deck_inputs++;a->legs++;a->phase_started=FPHV_NOW();atomic_store(&a->bank_feed_at,a->phase_started);return 1;
}
static FPOAPI fphv_owner_api(FPHVActor*a){return(FPOAPI){a,fphv_ground,fphv_stop,fphv_deck,fphv_current,fphv_finish};}
