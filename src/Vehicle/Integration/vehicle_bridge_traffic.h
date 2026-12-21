/* Pure, bounded per-bridge itinerary reservations. Caller serializes access.
   No engine calls, movement permissions, steering or native status writes. */
#ifndef FP_VEHICLE_BRIDGE_TRAFFIC_H
#define FP_VEHICLE_BRIDGE_TRAFFIC_H
#include "../hybrid_route_plan.h"
#define FPT_ACTORS 32u
#define FPT_HELD (FPH_BRIDGES*2u)
typedef struct {double ax,ay,az,bx,by,bz,half_width;} FPTSpan;
typedef struct {
 uint64_t uid,ticket,blocker;unsigned wants,holds,admitted,fault;
 FPTSpan want[FPH_BRIDGES],held[FPT_HELD];
} FPTActor;
typedef struct {uint64_t world,epoch,next_ticket;FPTActor actor[FPT_ACTORS];FPTSpan pending[FPH_BRIDGES];} FPTraffic;
static int fpt_valid(FPTSpan s){
 const double v[]={s.ax,s.ay,s.az,s.bx,s.by,s.bz,s.half_width};
 for(unsigned i=0;i<7;i++)if(!isfinite(v[i])||fabs(v[i])>100000)return 0;
 return s.half_width>0&&hypot(s.bx-s.ax,s.bz-s.az)>=.5;
}
/* Conservative physical envelopes. Width edits/partial rebuilds still conflict;
   an XZ crossing with separated vertical envelopes is a different resource. */
static int fpt_conflict(FPTSpan a,FPTSpan b){
 double r=a.half_width+b.half_width;
 return !(fmax(a.ax,a.bx)+r<fmin(b.ax,b.bx)||fmax(b.ax,b.bx)+r<fmin(a.ax,a.bx)||
          fmax(a.az,a.bz)+r<fmin(b.az,b.bz)||fmax(b.az,b.bz)+r<fmin(a.az,a.bz)||
          fmax(a.ay,a.by)+3.5<fmin(b.ay,b.by)||fmax(b.ay,b.by)+3.5<fmin(a.ay,a.by));
}
static int fpt_same(FPTSpan a,FPTSpan b){
 return (hypot(a.ax-b.ax,a.az-b.az)<.02&&hypot(a.bx-b.bx,a.bz-b.bz)<.02&&fabs(a.ay-b.ay)<.02&&fabs(a.by-b.by)<.02)||
        (hypot(a.ax-b.bx,a.az-b.bz)<.02&&hypot(a.bx-b.ax,a.bz-b.az)<.02&&fabs(a.ay-b.by)<.02&&fabs(a.by-b.ay)<.02);
}
static int fpt_append(FPTSpan*out,unsigned*count,unsigned cap,FPTSpan s){
 if(!fpt_valid(s))return 0;
 for(unsigned i=0;i<*count;i++)if(fpt_same(out[i],s)){out[i].half_width=fmax(out[i].half_width,s.half_width);return 1;}
 if(*count==cap)return 0;out[(*count)++]=s;return 1;
}
static void fpt_world(FPTraffic*t,uint64_t world,uint64_t epoch){
 if(t->world==world&&t->epoch==epoch)return;
 memset(t,0,sizeof(*t));t->world=world;t->epoch=epoch;t->next_ticket=1;
}
static int fpt_offer(FPTraffic*t,unsigned index,uint64_t uid,const FPTSpan*spans,unsigned count){
 if(index>=FPT_ACTORS||!uid||count>FPH_BRIDGES||(count&&!spans))return 0;
 FPTSpan *clean=t->pending;unsigned n=0;for(unsigned i=0;i<count;i++)if(!fpt_append(clean,&n,FPH_BRIDGES,spans[i]))return 0;
 FPTActor*a=&t->actor[index];if(a->uid&&a->uid!=uid)return 0;
 if(n&&!a->ticket&&t->next_ticket==UINT64_MAX)return 0;
 a->uid=uid;a->wants=n;a->admitted=0;a->blocker=0;memcpy(a->want,clean,n*sizeof(*clean));
 if(n&&!a->ticket)a->ticket=t->next_ticket++;return 1;
}
/* All requested bridges are acquired together: no partial reservation while
   waiting. Retargeting with existing holds must be deferred by the owner until
   physically clear; this model never steals a hold from a moving vehicle. */
static int fpt_covered(const FPTActor*a){
 for(unsigned j=0;j<a->wants;j++){unsigned found=0;for(unsigned k=0;k<a->holds;k++)found|=fpt_same(a->want[j],a->held[k]);if(!found)return 0;}return 1;
}
static int fpt_wait_cycle(const FPTraffic*t,uint64_t start,uint64_t next){
 for(unsigned step=0;step<FPT_ACTORS&&next;step++){
  if(next==start)return 1;uint64_t follow=0;for(unsigned j=0;j<FPT_ACTORS;j++)if(t->actor[j].uid==next){follow=t->actor[j].blocker;break;}next=follow;
 }return 0;
}
static int fpt_clear_of(FPTSpan s,const double p[3]){
 if(!isfinite(p[0])||!isfinite(p[1])||!isfinite(p[2]))return 0;
 double dx=s.bx-s.ax,dz=s.bz-s.az,l=dx*dx+dz*dz;if(l<.25)return 0;
 double length=sqrt(l),along=((p[0]-s.ax)*dx+(p[2]-s.az)*dz)/length,side=(-(p[0]-s.ax)*dz+(p[2]-s.az)*dx)/length;
 double t=fmin(1,fmax(0,along/length)),y=s.ay+t*(s.by-s.ay);
 return fabs(p[1]-y)>3.5||along < -8||along>length+8||fabs(side)>s.half_width+1.55;
}
static int fpt_observe(FPTraffic*t,unsigned i,uint64_t uid,FPTSpan span){
 if(i>=FPT_ACTORS||!uid)return 0;FPTActor*a=&t->actor[i];if(a->uid&&a->uid!=uid)return 0;
 if(!fpt_append(a->held,&a->holds,FPT_HELD,span)){a->uid=uid;a->fault=1;return 0;}a->uid=uid;return 1;
}
/* Only when the old itinerary is no longer executing. Physical holds remain;
   unused future reservations must not survive cancellation or completion. */
static void fpt_prune_clear(FPTraffic*t,unsigned i,const double p[3]){
 if(i>=FPT_ACTORS)return;FPTActor*a=&t->actor[i];unsigned n=0;
 for(unsigned j=0;j<a->holds;j++)if(!fpt_clear_of(a->held[j],p))a->held[n++]=a->held[j];a->holds=n;
}
static void fpt_release_passed(FPTraffic*t,unsigned i,const FPTSpan*future,unsigned count,const double p[3]){
 if(i>=FPT_ACTORS||count>FPH_BRIDGES)return;FPTActor*a=&t->actor[i];unsigned n=0;
 for(unsigned j=0;j<a->holds;j++){
  unsigned needed=0;for(unsigned k=0;k<count;k++)needed|=fpt_same(a->held[j],future[k]);
  if(needed||!fpt_clear_of(a->held[j],p))a->held[n++]=a->held[j];
 }a->holds=n;
}
static int fpt_clear_all(const FPTActor*a,const double p[3]){for(unsigned i=0;i<a->holds;i++)if(!fpt_clear_of(a->held[i],p))return 0;return 1;}
static void fpt_cancel_wait(FPTraffic*t,unsigned i){if(i<FPT_ACTORS){FPTActor*a=&t->actor[i];a->wants=0;a->ticket=0;a->admitted=0;a->blocker=0;}}
/* Completion/cancellation alone never frees occupied bridge space. */
static int fpt_release_clear(FPTraffic*t,unsigned i,const double p[3]){
 if(i>=FPT_ACTORS)return 0;FPTActor*a=&t->actor[i];if(!fpt_clear_all(a,p))return 0;
 a->holds=0;a->admitted=0;return 1;
}
#endif
