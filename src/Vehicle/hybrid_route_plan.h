/* Hybrid route selection. Pure bounded numeric work; no engine/native calls.
   Native ground proofs must use STOCK ground restrictions, not mod bridge-
   relaxed source flags. This module neither creates proofs nor moves cars. */
#ifndef FP_HYBRID_ROUTE_PLAN_H
#define FP_HYBRID_ROUTE_PLAN_H
#include <stdint.h>
#include <math.h>
#include <string.h>
/* One extra internal edge for restarting a vehicle already on a span.
   Keep the existing ground evidence budget independent of park size. */
#include "../Shared/span_limits.h"
#define FPH_SPANS WB_MAX_SPANS
#define FPH_BRIDGES (FPH_SPANS+1u)
#define FPH_GROUND_LIMIT 4356u
#define FPH_NODES (FPH_BRIDGES*2u+2u)
#define FPH_LEGS (FPH_NODES-1u)
enum {FPH_UNKNOWN,FPH_BLOCKED,FPH_APPROVED};
enum {FPH_INVALID,FPH_WAIT_PROOFS,FPH_NO_ROUTE,FPH_ROUTE};
enum {FPH_GROUND=1,FPH_DECK=2};
enum {FPH_STOCK_GROUND=1,FPH_SHARED_BRIDGE_RELAXED=2};
typedef struct {uint64_t world,epoch,revision,surface,intent,profile,uid;} FPHIdentity;
typedef struct {uint64_t id;double x,y,z;} FPHNode;
typedef struct {
 uint64_t id;FPHNode a,b;double half_width;unsigned state,directions;
 FPHIdentity identity;
} FPHBridge;
typedef struct {
 uint64_t from,to;FPHIdentity identity;unsigned state,policy;
 double cost;uint64_t native_request; /* identity token, never a pointer */
} FPHGround;
typedef struct {
 FPHIdentity identity;FPHNode start,goal;double vehicle_radius,edge_margin;
 unsigned bridges,ground_count;const FPHBridge*bridge;const FPHGround*ground;
} FPHRequest;
typedef struct {
 unsigned kind;uint64_t from,to,bridge,native_request;double cost;
} FPHLeg;
typedef struct {unsigned status,count;double cost;FPHIdentity identity;FPHNode goal;FPHLeg leg[FPH_LEGS];} FPHPlan;
static int fph_identity(FPHIdentity a,FPHIdentity b){return a.world==b.world&&a.epoch==b.epoch&&a.revision==b.revision&&a.surface==b.surface&&a.intent==b.intent&&a.profile==b.profile&&a.uid==b.uid;}
static int fph_node_valid(FPHNode p){return p.id&&isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z)&&fabs(p.x)<=100000&&fabs(p.y)<=100000&&fabs(p.z)<=100000;}
static int fph_add(FPHNode*n,unsigned*count,FPHNode p){
 if(!fph_node_valid(p))return -1;for(unsigned i=0;i<*count;i++)if(n[i].id==p.id){if(fabs(n[i].x-p.x)>1e-6||fabs(n[i].y-p.y)>1e-6||fabs(n[i].z-p.z)>1e-6)return -1;return(int)i;}
 if(*count==FPH_NODES)return -1;n[*count]=p;return(int)(*count)++;
}
/* Store only directed pairs actually supplied by the caller. The number
   of entries is bounded by ground results plus two directions per span.
   No per-actor square matrix or allocation in the routing tick. */
#define FPH_PAIRS (FPH_GROUND_LIMIT+2*FPH_BRIDGES)
typedef struct {uint16_t to,next,slot;unsigned char state;} FPHPair;
typedef struct {
 FPHNode node[FPH_NODES];uint16_t head[FPH_NODES];unsigned used;
 FPHPair pair[1+FPH_PAIRS];FPHLeg edges[1+FPH_PAIRS];
} FPHWork;
_Static_assert(FPH_PAIRS<=UINT16_MAX && FPH_NODES<=UINT16_MAX,"route index overflow");
static FPHPair *fph_pair(FPHWork*w,unsigned from,unsigned to){
 for(unsigned i=w->head[from];i;i=w->pair[i].next)
  if(w->pair[i].to==to)return &w->pair[i];
 if(w->used>=FPH_PAIRS)return NULL;
 FPHPair *p=&w->pair[++w->used];
 *p=(FPHPair){(uint16_t)to,w->head[from],0,FPH_UNKNOWN};
 w->head[from]=(uint16_t)w->used;return p;
}
static unsigned fph_solve(const FPHRequest*r,FPHWork*w,FPHPlan*out){
 if(!out)return FPH_INVALID;memset(out,0,sizeof(*out));out->status=FPH_INVALID;
 if(!r||!w||!r->identity.world||!r->identity.epoch||!r->identity.intent||!r->identity.profile||!r->identity.uid||r->bridges>FPH_BRIDGES||r->ground_count>FPH_GROUND_LIMIT||
   (r->bridges&&!r->bridge)||(r->ground_count&&!r->ground)||!isfinite(r->vehicle_radius)||r->vehicle_radius<=0||!isfinite(r->edge_margin)||r->edge_margin<0)return out->status;
 w->used=0;memset(w->head,0,sizeof(w->head));unsigned count=0;int start=fph_add(w->node,&count,r->start),goal=fph_add(w->node,&count,r->goal);if(start<0||goal<0)return out->status;
 out->identity=r->identity;out->goal=r->goal;
 for(unsigned i=0;i<r->bridges;i++){
  const FPHBridge*b=&r->bridge[i];if(!b->id||b->a.id==b->b.id||b->state>FPH_APPROVED||b->directions>3||!isfinite(b->half_width)||b->half_width<=0)return out->status;
  for(unsigned j=0;j<i;j++)if(r->bridge[j].id==b->id)return out->status;
  int a=fph_add(w->node,&count,b->a),z=fph_add(w->node,&count,b->b);if(a<0||z<0)return out->status;
 }
 /* Explicit native ground outcomes are directed. A missing outcome is UNKNOWN,
    never straight-line reachability. Duplicate outcomes fail closed. */
 for(unsigned i=0;i<r->ground_count;i++){
  const FPHGround*g=&r->ground[i];int a=-1,b=-1;
  if(g->state>FPH_APPROVED||!g->from||!g->to||g->from==g->to)return out->status;
  for(unsigned j=0;j<count;j++){if(w->node[j].id==g->from)a=(int)j;if(w->node[j].id==g->to)b=(int)j;}
  if(a<0||b<0)return out->status;FPHPair *pair=fph_pair(w,a,b);if(!pair||pair->slot)return out->status;
  pair->slot=(uint16_t)(1+i);
  if(!fph_identity(g->identity,r->identity)||g->policy!=FPH_STOCK_GROUND)continue;
  pair->state=g->state;
  if(g->state==FPH_APPROVED){if(!g->native_request||!isfinite(g->cost)||g->cost<=0)return out->status;w->edges[1+i]=(FPHLeg){FPH_GROUND,g->from,g->to,0,g->native_request,g->cost};}
 }
 for(unsigned i=0;i<r->bridges;i++){
  const FPHBridge*b=&r->bridge[i];int a=-1,z=-1;for(unsigned j=0;j<count;j++){if(w->node[j].id==b->a.id)a=(int)j;if(w->node[j].id==b->b.id)z=(int)j;}
  if(!fph_identity(b->identity,r->identity)||b->state==FPH_UNKNOWN){unsigned directions=b->directions?b->directions:3;
   for(unsigned d=0;d<2;d++)if(directions&(1u<<d)){
    FPHPair *pair=fph_pair(w,d?z:a,d?a:z);if(!pair)return out->status;
    if(pair->state!=FPH_APPROVED)pair->state=FPH_UNKNOWN;
   }
   continue;
  }
  if(b->state!=FPH_APPROVED||b->half_width<r->vehicle_radius+r->edge_margin)continue;
  double cost=hypot(hypot(b->b.x-b->a.x,b->b.z-b->a.z),b->b.y-b->a.y);if(!isfinite(cost)||cost<.01)return out->status;
  for(unsigned direction=0;direction<2;direction++)if(b->directions&(1u<<direction)){
   unsigned from=(unsigned)(direction?z:a),to=(unsigned)(direction?a:z);FPHLeg leg={FPH_DECK,w->node[from].id,w->node[to].id,b->id,0,cost};
   FPHPair *pair=fph_pair(w,from,to);if(!pair)return out->status;
   if(pair->state!=FPH_APPROVED||cost<w->edges[pair->slot].cost){
    unsigned slot=1+FPH_GROUND_LIMIT+2*i+direction;
    pair->state=FPH_APPROVED;pair->slot=(uint16_t)slot;w->edges[slot]=leg;}
  }
 }
 double dist[FPH_NODES];unsigned previous[FPH_NODES],leg_slot[FPH_NODES],used[FPH_NODES]={0};for(unsigned i=0;i<count;i++){dist[i]=INFINITY;previous[i]=FPH_NODES;}dist[start]=0;
 for(unsigned step=0;step<count;step++){
  unsigned u=FPH_NODES;double best=INFINITY;for(unsigned i=0;i<count;i++)if(!used[i]&&dist[i]<best){best=dist[i];u=i;}
  if(u==FPH_NODES)break;if(u==(unsigned)goal)break;used[u]=1;
  for(unsigned i=w->head[u];i;i=w->pair[i].next){
   FPHPair *p=&w->pair[i];unsigned v=p->to;
   if(!used[v]&&p->state==FPH_APPROVED){
    double next=dist[u]+w->edges[p->slot].cost;
    if(next<dist[v]){dist[v]=next;previous[v]=u;leg_slot[v]=p->slot;}
   }
  }
 }
 if(!isfinite(dist[goal])){
  /* An approved route can be chosen without querying every alternative. To
     declare NO_ROUTE, however, all reachable ground alternatives must be known. */
  unsigned unresolved=0;for(unsigned i=0;i<count;i++)if(isfinite(dist[i])){
   unsigned known=0;
   for(unsigned k=w->head[i];k;k=w->pair[k].next)if(w->pair[k].state!=FPH_UNKNOWN)known++;
   if(known<count-1){unresolved=1;break;}
  }
  out->status=unresolved?FPH_WAIT_PROOFS:FPH_NO_ROUTE;return out->status;
 }
 unsigned back[FPH_NODES],n=0,at=(unsigned)goal;while(at!=(unsigned)start){if(n==FPH_LEGS||previous[at]>=count)return out->status;back[n++]=at;at=previous[at];}
 for(unsigned i=0;i<n;i++){unsigned to=back[n-1-i];out->leg[i]=w->edges[leg_slot[to]];}out->count=n;out->cost=dist[goal];out->status=FPH_ROUTE;return out->status;
}
#endif
