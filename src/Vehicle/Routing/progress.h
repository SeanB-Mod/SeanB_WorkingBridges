/* Poll bank and deck legs, release pending queries and handle rejected endpoints. */
#include "../lane_portal_runtime.h"
/* An intermediate bank is a handoff portal, not a parking destination.
   This window only accepts the existing straight, terrain-supported prefix.
   Native cancellation acknowledgement is still required before deck inputs. */
static int fphv_bank_window(FPHVActor*a,const FPHVBridge*b,const FPHNode*from,const FPHNode*to,int entry){
 float body[3];double origin[3];void*owner;
 if(!b||b->edge.state!=FPH_APPROVED||!from||!to||!fphv_current(a,a->identity)||!fphv_origin(a,body,origin,&owner,8))return 0;
 double dx=to->x-from->x,dz=to->z-from->z,len=hypot(dx,dz);if(len<.5)return 0;
 const FPHNode*bank=entry?from:to;double bx=body[0]-bank->x,bz=body[2]-bank->z;
 double along=(bx*dx+bz*dz)/len,side=(-bx*dz+bz*dx)/len,usable=b->edge.half_width-1.2-.35;
 if(usable<=0||hypot(bx,bz)>3||fabs(side)>usable||along < -3||along>.5||fabs(body[1]-bank->y)>3)return 0;
 /* The native origin must already be at this exact portal. A stale origin,
    another layer, cliff or unsupported connector must retain normal arrival. */
 if(hypot(origin[0]-bank->x,origin[2]-bank->z)>.3||!fphv_stock_prefix(a,body,origin))return 0;
 return 1;
}
static void fphv_poll_bank(FPHVActor*a){
 if(a->staging_ground==1||a->staging_ground==2)return;
 if(a->owner.event||a->owner.index+1>=a->owner.plan.count)return;
 const FPHLeg*ground=&a->owner.plan.leg[a->owner.index],*deck=&a->owner.plan.leg[a->owner.index+1];
 if(ground->kind!=FPH_GROUND||deck->kind!=FPH_DECK||ground->to!=deck->from)return;
 FPHVBridge*b=fphv_bridge(a,deck->bridge);FPHNode*from=fphv_node(a,deck->from),*to=fphv_node(a,deck->to);
 unsigned approach=fphv_bank_window(a,b,from,to,1)?1:0;
 if(!approach&&b&&from&&to&&fphv_current(a,a->identity)){
  const FPHNode *core_start=&b->core_a,*core_end=&b->core_b;
  if(from->id!=b->edge.a.id){core_start=&b->core_b;core_end=&b->core_a;}
  float body[3];double origin[3];void *owner;FPHNode join;
  if(fphv_origin(a,body,origin,&owner,2)&&fphv_deck_join(b,core_start,core_end,body,origin,&join))approach=2;
 }
 if(approach&&fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_ARRIVED)){
  a->bank_approach=approach;atomic_fetch_add(&a->early_entries,1);
 }
}
static void fphv_poll_deck(FPHVActor*a){
 const FPHLeg*leg=&a->owner.plan.leg[a->owner.index];FPHVBridge*b=fphv_bridge(a,leg->bridge);FPHNode*from=fphv_node(a,leg->from),*to=fphv_node(a,leg->to);float body[3];
 if(!b||b->edge.state==FPH_BLOCKED||!from||!to||!fphv_body(a,body)){a->reason=40;fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_FAILED);return;}
 if(a->deck_prefix){double dx=to->x-from->x,dz=to->z-from->z,along=(body[0]-from->x)*dx+(body[2]-from->z)*dz;
  if(along<0){double bank[3]={from->x,0,from->z};if(hypot(body[0]-from->x,body[2]-from->z)<=8&&fphv_stock_prefix(a,body,bank))return;a->reason=42;fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_FAILED);return;}
  a->deck_prefix=0;
 }
 FPHNode p[4]={*from,b->core_a,b->core_b,*to};if(from->id!=b->edge.a.id){p[1]=b->core_b;p[2]=b->core_a;}
 double best=INFINITY,support=NAN;
 for(unsigned i=1;i<4;i++){
  double dx=p[i].x-p[i-1].x,dz=p[i].z-p[i-1].z,l=dx*dx+dz*dz;if(l<.0001)continue;double t=fmin(1,fmax(0,((body[0]-p[i-1].x)*dx+(body[2]-p[i-1].z)*dz)/l));double ex=body[0]-p[i-1].x-t*dx,ez=body[2]-p[i-1].z-t*dz,d=ex*ex+ez*ez;
  if(d<best){best=d;support=p[i-1].y+t*(p[i].y-p[i-1].y);}
 }
 if(a->lane_portals[(unsigned)(b-a->bridge)]){
  double px=b->span.bx-b->span.ax,pz=b->span.bz-b->span.az,pl=hypot(px,pz);
  double side=(-(body[0]-b->span.ax)*pz+(body[2]-b->span.az)*px)/pl;
  if(fabs(side)>b->span.half_width-1.2-.35){
   /* Deck edge clearance starts on the deck. Until its near end, the
      stock-approved bank connector may still carry the chassis. */
   double x=p[1].x-from->x,z=p[1].z-from->z,length2=x*x+z*z;
   double progress=length2>0?((body[0]-from->x)*x+(body[2]-from->z)*z)/length2:-1;
   double bank[3]={from->x,0,from->z};
   if(b->edge.state!=FPH_APPROVED||length2<.01||length2>16||progress<0||progress>=1||
      !fphv_stock_prefix(a,body,bank)){
    a->reason=43;fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_FAILED);return;
   }
  }
 }
 double usable=b->edge.half_width-1.2-.35+.25;
 if(!isfinite(support)||best>usable*usable){a->reason=44;fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_FAILED);return;}
 if(body[1]<support-.5||body[1]>support+3.5){a->reason=41;fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_FAILED);return;}
 if(a->owner.index+1<a->owner.plan.count&&a->owner.plan.leg[a->owner.index+1].kind==FPH_GROUND&&fphv_bank_window(a,b,from,to,0)){
  if(fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_ARRIVED))atomic_fetch_add(&a->early_exits,1);return;
 }
 if(hypot(body[0]-to->x,body[2]-to->z)<=1&&fabs(body[1]-to->y)<=3.5)fpo_event(&a->owner,a->identity,a->owner.command,FPO_EVENT_ARRIVED);
}
static void fphv_cancel_queries(FPHVActor*a){
 unsigned same=a->grid&&readable(a->service,0x530)&&read_pointer(a->service,0x328)==a->grid&&readable((void*)a->grid,0x828);
 if(same)fps_cancel(&a->session);else fps_abandon(&a->session);
 fphv_staging_discard(a,same);
}
#include "../preflight_runtime.h"
/* When stock has rejected the exact endpoint and the current grid marks
   that cell non-traversable, no bridge can make it a valid terminal cell.
   Report failure so the stock visit task can try its next authored approach. */
static int fphv_rejected_terminal_cell(const FPHVActor *actor){
 const FPSession *session=&actor->session;
 unsigned direct_blocked=0;
 for(unsigned i=0;i<session->ground_count;i++){
  const FPHGround *edge=&session->ground[i];
  if(edge->from==session->node[0].id&&edge->to==session->node[1].id){
   direct_blocked=edge->state==FPH_BLOCKED;
   break;
  }
 }
 if(!direct_blocked)return 0;
 FPSurveyGrid grid;
 uint32_t cell=session->cell[1];
 if(!survey_grid((void*)actor->grid,&grid)||cell>(UINTPTR_MAX-grid.flags)/4)return 0;
 const void *word=(const void*)(grid.flags+(size_t)cell*4);
 return readable(word,4)&&!(read_u32(word,0)&1u);
}
