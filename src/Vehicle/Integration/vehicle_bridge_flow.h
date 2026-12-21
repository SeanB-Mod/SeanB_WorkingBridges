/* Directional sharing and movement authority layered over physical holds.
   Pure bounded model. Caller serializes both registries and supplies samples.
   Legacy/manual/unmatched holds remain exclusive. No engine calls. */
#ifndef FP_VEHICLE_BRIDGE_FLOW_H
#define FP_VEHICLE_BRIDGE_FLOW_H
#include "vehicle_bridge_traffic.h"
#define FPF_GAP 24.0
#define FPF_END 8.0
#define FPF_BRAKE 12.0
#define FPF_FRESH 300u
#define FPF_LANE 1.8
#define FPF_WIDE 3.6
#define FPF_MIN_LENGTH 48.0

typedef struct {
 FPTSpan span;int direction;unsigned dual,entry,exit;
} FPFItem;
typedef struct {
 uint64_t uid,observed;double body[3];unsigned valid,count,wants;
 FPFItem item[FPT_HELD],want[FPH_BRIDGES];
} FPFActor;
typedef struct {uint64_t world,epoch;FPFActor actor[FPT_ACTORS];
 /* Temporary reservation copies share the caller's traffic lock. */
 FPTSpan pending[FPT_HELD];FPFItem metadata[FPT_HELD];} FPFlow;
static void fpf_world(FPFlow*f,const FPTraffic*t){
 if(f->world!=t->world||f->epoch!=t->epoch){memset(f,0,sizeof(*f));f->world=t->world;f->epoch=t->epoch;}
}
static int fpf_orientation(FPTSpan a,FPTSpan b){return (a.bx-a.ax)*(b.bx-b.ax)+(a.bz-a.az)*(b.bz-b.az)>=0?1:-1;}
static FPFItem*fpf_item(FPFActor*a,FPTSpan s){for(unsigned i=0;i<a->count;i++)if(fpt_same(a->item[i].span,s))return &a->item[i];return NULL;}
static int fpf_fresh(const FPFActor*a,uint64_t now){return a->uid&&a->valid&&now>=a->observed&&now-a->observed<=FPF_FRESH;}
static int fpf_sample(FPFlow*f,unsigned i,uint64_t uid,const double p[3],uint64_t now){
 if(i>=FPT_ACTORS||!uid||!p)return 0;FPFActor*a=&f->actor[i];
 if(a->uid!=uid){memset(a,0,sizeof(*a));a->uid=uid;}
 a->valid=0;for(unsigned k=0;k<3;k++)if(!isfinite(p[k])||fabs(p[k])>100000)return 0;
 memcpy(a->body,p,sizeof(a->body));a->observed=now;a->valid=1;return 1;
}
static double fpf_along(FPTSpan s,const double p[3]){double dx=s.bx-s.ax,dz=s.bz-s.az;return ((p[0]-s.ax)*dx+(p[2]-s.az)*dz)/hypot(dx,dz);}
/* Tickets and access exist only at the next physical entrance. An actor
   elsewhere in the park cannot close a convoy or own a future bridge. */
#define FPF_APPROACH 24.0
static int fpf_near_point(const double *body,const FPFItem*m){
 if(!body||!m)return 0;
 if(!fpt_clear_of(m->span,body))return 1;
 double x=m->direction<0?m->span.bx:m->span.ax,z=m->direction<0?m->span.bz:m->span.az,y=m->direction<0?m->span.by:m->span.ay;
 if(!m->direction&&hypot(body[0]-m->span.bx,body[2]-m->span.bz)<hypot(body[0]-x,body[2]-z)){x=m->span.bx;z=m->span.bz;y=m->span.by;}
 double d=hypot(body[0]-x,body[2]-z);
 return d<=FPF_APPROACH&&fabs(body[1]-y)<=fmax(3.5,.7*d+1.5);
}
static int fpf_near(const FPFActor*a,const FPFItem*m){
 return a&&a->valid&&fpf_near_point(a->body,m);
}
static int fpf_offer(FPTraffic*t,FPFlow*f,unsigned i,uint64_t uid,const FPFItem*items,unsigned n){
 if(i>=FPT_ACTORS||n>1||(n&&!items))return 0;
 FPTSpan spans[1];for(unsigned j=0;j<n;j++){
  if(!fpt_valid(items[j].span)||items[j].direction < -1||items[j].direction>1||items[j].entry||items[j].exit||items[j].dual>1)return 0;
  double len=hypot(items[j].span.bx-items[j].span.ax,items[j].span.bz-items[j].span.az);
  if(items[j].dual&&(!items[j].direction||items[j].span.half_width<FPF_WIDE||len<FPF_MIN_LENGTH))return 0;
  spans[j]=items[j].span;
 }
 if(!fpt_offer(t,i,uid,spans,n))return 0;FPFActor*a=&f->actor[i];if(a->uid!=uid){memset(a,0,sizeof(*a));a->uid=uid;}
 a->wants=0;
 for(unsigned j=0;j<n;j++){
  unsigned k=0;for(;k<a->wants;k++)if(fpt_same(a->want[k].span,items[j].span))break;
  if(k==a->wants)a->want[a->wants++]=items[j];
  else {int d=items[j].direction*fpf_orientation(items[j].span,a->want[k].span);if(d!=a->want[k].direction){a->want[k].direction=0;a->want[k].dual=0;}a->want[k].dual&=items[j].dual;}
 }
 if(a->wants&&!fpf_near(a,&a->want[0]))t->actor[i].ticket=0;
 return 1;
}
static int fpf_share(FPFItem a,FPFItem b){
 if(hypot(a.span.bx-a.span.ax,a.span.bz-a.span.az)<FPF_MIN_LENGTH)return 0;
 if(!fpt_same(a.span,b.span)||fabs(a.span.half_width-b.span.half_width)>.02||!a.direction||!b.direction)return 0;
 int direction=b.direction*fpf_orientation(b.span,a.span);
 return direction==a.direction||(a.dual&&b.dual);
}
static int fpf_try(FPTraffic*t,FPFlow*f,unsigned i,uint64_t now){
 if(i>=FPT_ACTORS)return -1;FPTActor*a=&t->actor[i];FPFActor*flow=&f->actor[i];
 if(!a->uid||flow->uid!=a->uid)return -1;if(a->admitted)return 1;a->blocker=0;
 if(!a->wants){a->admitted=1;a->ticket=0;return 1;}
 if(!fpf_fresh(flow,now))return 0;
 if(!flow->wants||!fpf_near(flow,&flow->want[0])){a->ticket=0;return 0;}
 if(!a->ticket){if(t->next_ticket==UINT64_MAX)return -1;a->ticket=t->next_ticket++;}
 for(unsigned k=0;k<FPT_ACTORS;k++)if(t->actor[k].fault){a->blocker=t->actor[k].uid;return 0;}
 for(unsigned k=0;k<FPT_ACTORS;k++)if(k!=i){
  FPTActor*b=&t->actor[k];FPFActor*other=&f->actor[k];
  for(unsigned j=0;j<flow->wants;j++)for(unsigned q=0;q<b->holds;q++)if(fpt_conflict(flow->want[j].span,b->held[q])){
   FPFItem*m=other->uid==b->uid?fpf_item(other,b->held[q]):NULL;
   if(!b->admitted||!m||!fpf_fresh(other,now)||!fpf_share(flow->want[j],*m)){a->blocker=b->uid;return fpt_wait_cycle(t,a->uid,b->uid)?-2:0;}
  }
  if(!fpt_covered(a)&&!b->admitted&&b->ticket&&b->ticket<a->ticket&&other->wants&&fpf_fresh(other,now)&&fpf_near(other,&other->want[0])){
   for(unsigned j=0;j<flow->wants;j++)for(unsigned q=0;q<b->wants;q++)if(fpt_conflict(flow->want[j].span,b->want[q])){
    FPFItem*m=NULL;if(other->uid==b->uid)for(unsigned z=0;z<other->wants;z++)if(fpt_same(other->want[z].span,b->want[q])){m=&other->want[z];break;}
    if(!m||!fpf_share(flow->want[j],*m)){a->blocker=b->uid;return fpt_wait_cycle(t,a->uid,b->uid)?-2:0;}
   }
  }
 }
 FPTSpan *all=f->pending;unsigned count=a->holds;memcpy(all,a->held,count*sizeof(*all));
 for(unsigned j=0;j<flow->wants;j++)if(!fpt_append(all,&count,FPT_HELD,flow->want[j].span))return -1;
 FPFItem *meta=f->metadata;unsigned mn=0;
 for(unsigned j=0;j<flow->count;j++){unsigned held=0;for(unsigned k=0;k<a->holds;k++)held|=fpt_same(flow->item[j].span,a->held[k]);if(held)meta[mn++]=flow->item[j];}
 for(unsigned j=0;j<flow->wants;j++){
  unsigned k=0;for(;k<mn;k++)if(fpt_same(meta[k].span,flow->want[j].span))break;
  if(k==mn){if(mn==FPT_HELD)return -1;meta[mn++]=flow->want[j];}
  else {unsigned entry=meta[k].entry,exit=meta[k].exit;meta[k]=flow->want[j];meta[k].entry=entry;meta[k].exit=exit;}
 }
 memcpy(a->held,all,count*sizeof(*all));a->holds=count;memcpy(flow->item,meta,mn*sizeof(*meta));flow->count=mn;a->admitted=1;a->ticket=0;return 1;
}
/* End gates protect the centre-line entry/exit taper, even on a wide bridge.
   Directional followers share the bridge, not its active merge area. */
static int fpf_gate(FPTraffic*t,FPFlow*f,unsigned i,FPTSpan span,int direction,unsigned exiting,uint64_t now){
 if(i>=FPT_ACTORS||(direction!=1&&direction!=-1))return 0;
 FPFActor*a=&f->actor[i];FPFItem*own=fpf_item(a,span);if(!own||!t->actor[i].admitted||!fpf_fresh(a,now))return 0;
 unsigned end=exiting?(direction>0?1:0):(direction>0?0:1);double len=hypot(span.bx-span.ax,span.bz-span.az);
 for(unsigned k=0;k<FPT_ACTORS;k++)if(k!=i){FPTActor*b=&t->actor[k];FPFActor*o=&f->actor[k];
  for(unsigned j=0;j<b->holds;j++)if(fpt_conflict(span,b->held[j])){
   FPFItem*m=o->uid==b->uid?fpf_item(o,b->held[j]):NULL;
   if(!m||!fpf_fresh(o,now)||!fpf_share(*own,*m))return 0;
   double p=fpf_along(span,o->body),distance=end?len-p:p;
   unsigned m_entry=(m->direction*fpf_orientation(m->span,span)>0)?0:1;
   unsigned m_exit=1-m_entry;
   if((m->entry&&m_entry==end)||(m->exit&&m_exit==end)||(!fpt_clear_of(span,o->body)&&distance>=-8&&distance<=FPF_END))return 0;
  }
 }
 if(exiting)own->exit=1;else own->entry=1;return 1;
}
static void fpf_release_gates(FPFlow*f,unsigned i,uint64_t now){
 if(i>=FPT_ACTORS)return;FPFActor*a=&f->actor[i];if(!fpf_fresh(a,now))return;
 for(unsigned j=0;j<a->count;j++){FPFItem*m=&a->item[j];double len=hypot(m->span.bx-m->span.ax,m->span.bz-m->span.az),p=fpf_along(m->span,a->body);if(m->direction<0)p=len-p;
  if(p>FPF_END)m->entry=0;
  if(fpt_clear_of(m->span,a->body))m->exit=0;
 }
}
/* Safe distance from directed physical core start. Never authorizes beyond a
   last observed leader or into an unowned exit taper. Actual feeder may emit
   fewer points; it may not preload the rest of the bridge. */
static double fpf_authority(const FPTraffic*t,FPFlow*f,unsigned i,FPTSpan span,int direction,uint64_t now){
 if(i>=FPT_ACTORS||(direction!=1&&direction!=-1))return -INFINITY;
 FPFActor*a=&f->actor[i];FPFItem*own=fpf_item(a,span);if(!own||!t->actor[i].admitted||!fpf_fresh(a,now))return -INFINITY;
 double len=hypot(span.bx-span.ax,span.bz-span.az),progress=fpf_along(span,a->body);if(direction<0)progress=len-progress;
 double authority=own->exit?len+8:len-FPF_END-FPF_BRAKE;
 for(unsigned k=0;k<FPT_ACTORS;k++)if(k!=i){const FPTActor*b=&t->actor[k];FPFActor*o=&f->actor[k];
  for(unsigned j=0;j<b->holds;j++)if(fpt_conflict(span,b->held[j])){
   FPFItem*m=o->uid==b->uid?fpf_item(o,b->held[j]):NULL;
   if(!m||!b->admitted||!fpf_fresh(o,now)||!fpf_share(*own,*m))return -INFINITY;
   int other_direction=m->direction*fpf_orientation(m->span,span);double p=fpf_along(span,o->body);if(direction<0)p=len-p;
   if(!fpt_clear_of(span,o->body)&&other_direction==direction&&p>=progress-.25)authority=fmin(authority,p-FPF_GAP);
  }
 }
 return authority;
}
static void fpf_cancel(FPFlow*f,unsigned i){if(i>=FPT_ACTORS)return;FPFActor*a=&f->actor[i];a->wants=0;for(unsigned j=0;j<a->count;j++){a->item[j].direction=0;a->item[j].dual=a->item[j].entry=a->item[j].exit=0;}}
#endif
