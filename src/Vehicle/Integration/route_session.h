/* Bounded orchestration of real portal queries and the pure selector. The
   caller supplies native revision and deck proofs. No synthetic permission is
   generated here. Tick submits at most one query; caller budgets across UIDs. */
#ifndef FP_ROUTE_SESSION_H
#define FP_ROUTE_SESSION_H
#include "ground_query_broker.h"
typedef struct {void*context;int(*current)(void*,void*);void(*release)(void*,void*);} FPSCertificates;
typedef struct {
 FPSCertificates certificates;void*certificate[FPH_GROUND_LIMIT];
 FPHIdentity identity;uint32_t revision;unsigned valid,node_count,bridge_count,ground_count,next_pair,dirty,status;
 FPHNode node[FPH_NODES];uint32_t cell[FPH_NODES];unsigned char ground_eligible[FPH_NODES];FPHBridge bridge[FPH_BRIDGES];
 FPHGround ground[FPH_GROUND_LIMIT];FPGBroker broker;int pending[FPG_SLOTS];
 FPHWork work;FPHPlan plan;
} FPSession;
static void fps_release_certificates(FPSession*s){
 for(unsigned i=0;i<s->ground_count;i++)if(s->certificate[i]){s->certificates.release(s->certificates.context,s->certificate[i]);s->certificate[i]=NULL;}
}
/* Revalidate retained native results using the engine's region-dependency rule.
   Invalid edges return to UNKNOWN and are queried again; no positive is assumed. */
static int fps_rebase(FPSession*s,FPHIdentity id,uint32_t revision,unsigned*dropped){
 if(dropped)*dropped=0;
 if(!s->valid||!fph_identity(s->identity,id))return 0;if(s->revision==revision)return 1;
 if(!s->certificates.current||!s->certificates.release)return 0;
 unsigned kept=0;
 for(unsigned i=0;i<s->ground_count;i++){
  int valid=!s->ground[i].native_request||(s->certificate[i]&&s->certificates.current(s->certificates.context,s->certificate[i]));
  if(!valid){if(s->certificate[i])s->certificates.release(s->certificates.context,s->certificate[i]);s->certificate[i]=NULL;if(dropped)(*dropped)++;s->dirty=1;continue;}
  if(kept!=i){s->ground[kept]=s->ground[i];s->certificate[kept]=s->certificate[i];s->certificate[i]=NULL;}kept++;
 }
 s->ground_count=kept;s->revision=revision;s->next_pair=0;return 1;
}
static void fps_abandon(FPSession*s){
 fps_release_certificates(s);s->valid=0;
 for(unsigned i=0;i<FPG_SLOTS;i++)if(s->pending[i]>=0){FPGSlot*slot=&s->broker.slot[i];unsigned old=atomic_exchange_explicit(&slot->state,FPG_CANCELLED,memory_order_acq_rel);if(old==FPG_COMPLETE&&slot->certificate){slot->api.release(slot->api.context,slot->certificate);slot->certificate=NULL;}s->pending[i]=-1;}
}
static int fps_begin(FPSession*s,FPHIdentity id,uint32_t revision,FPHNode start,FPHNode goal,const FPHBridge*bridges,unsigned count,double ox,double oz,double step,unsigned columns,unsigned rows){
 if(!s||start.id==goal.id||count>FPH_BRIDGES||(count&&!bridges))return 0;
 /* Broker storage has fixed lifetime. Do not memset outstanding native
    callbacks on reuse; caller cancels/drains through fps_cancel first. */
 for(unsigned i=0;i<FPG_SLOTS;i++)if(atomic_load(&s->broker.slot[i].state)!=FPG_FREE)return 0;
 fps_release_certificates(s);s->valid=0;s->node_count=0;s->bridge_count=count;s->ground_count=s->next_pair=0;s->dirty=1;s->status=FPH_WAIT_PROOFS;s->identity=id;s->revision=revision;
 if(fph_add(s->node,&s->node_count,start)<0||fph_add(s->node,&s->node_count,goal)<0)return 0;
 for(unsigned i=0;i<count;i++){
  s->bridge[i]=bridges[i];if(fph_add(s->node,&s->node_count,bridges[i].a)<0||fph_add(s->node,&s->node_count,bridges[i].b)<0)return 0;
 }
 for(unsigned i=0;i<s->node_count;i++){if(!fpg_cell(s->node[i].x,s->node[i].z,ox,oz,step,columns,rows,&s->cell[i]))return 0;s->ground_eligible[i]=1;}
 for(unsigned i=0;i<FPG_SLOTS;i++)s->pending[i]=-1;
 memset(&s->plan,0,sizeof(s->plan));s->valid=1;return 1;
}
static void fps_init(FPSession*s){memset(s,0,sizeof(*s));fpg_init(&s->broker);for(unsigned i=0;i<FPG_SLOTS;i++)s->pending[i]=-1;}
static void fps_cancel(FPSession*s){
 fps_release_certificates(s);s->valid=0;for(unsigned i=0;i<FPG_SLOTS;i++)if(s->pending[i]>=0){fpg_cancel(&s->broker,i);s->pending[i]=-1;}
}
/* Check the direct route first, then each portal's approach and exit.
   The remaining directed pairs retain their original traversal order. */
static unsigned fps_query_pair(unsigned count,unsigned cursor){
 if(cursor==0)return 1;
 if(cursor==1)return 0;
 if(cursor==2)return count+1;
 if(cursor<2*count-1){
  unsigned portal=2+(cursor-3)/2;
  return (cursor-3)%2?portal*count+1:portal;
 }
 cursor-=2*count-1;
 unsigned row=1+cursor/(count-1),column=cursor%(count-1);
 return row*count+column+(column>=1);
}
static unsigned fps_tick(FPSession*s,FPGAPI api,void*grid,FPHIdentity current,uint32_t revision,double radius,double margin,unsigned submit_budget){
 if(!s||!s->valid||!fph_identity(s->identity,current))return FPH_INVALID;
 if(s->revision!=revision&&!fps_rebase(s,current,revision,NULL))return FPH_INVALID;
 for(unsigned i=0;i<FPG_SLOTS;i++)if(s->pending[i]>=0){
  FPGSlot*slot=&s->broker.slot[i];if(atomic_load_explicit(&slot->state,memory_order_acquire)!=FPG_COMPLETE)continue;
  void*certificate=slot->certificate;slot->certificate=NULL;int stale=0;
  if(certificate&&s->certificates.current){
   if(s->certificates.current(s->certificates.context,certificate)){slot->revision=revision;slot->result.revision=revision;}
   else{slot->result.valid=0;stale=1;}
  }
  FPHGround proof;int result=fpg_take(&s->broker,i,current,revision,&proof);
  if(result<0){if(certificate)s->certificates.release(s->certificates.context,certificate);if(stale){s->next_pair=0;s->pending[i]=-1;s->dirty=1;continue;}s->valid=0;return FPH_INVALID;}
  if(result>0){if(s->ground_count>=FPH_GROUND_LIMIT){if(certificate)s->certificates.release(s->certificates.context,certificate);s->valid=0;return FPH_INVALID;}s->certificate[s->ground_count]=certificate;s->ground[s->ground_count++]=proof;s->pending[i]=-1;s->dirty=1;}

 }
 if(s->dirty){
  FPHRequest request={s->identity,s->node[0],s->node[1],radius,margin,s->bridge_count,s->ground_count,s->bridge,s->ground};
  s->status=fph_solve(&request,&s->work,&s->plan);s->dirty=0;
 }
 if(s->status!=FPH_WAIT_PROOFS||!submit_budget)return s->status;
 unsigned cursor=s->next_pair,limit=s->node_count*s->node_count;
 while(cursor<limit){unsigned pair=fps_query_pair(s->node_count,cursor);
  unsigned a=pair/s->node_count,b=pair%s->node_count;int known=a==b;
  for(unsigned i=0;!known&&i<FPG_SLOTS;i++)known=s->pending[i]==(int)pair;
  for(unsigned i=0;!known&&i<s->ground_count;i++)known=s->ground[i].from==s->node[a].id&&s->ground[i].to==s->node[b].id;
  if(!known)break;cursor++;
 }
 if(cursor==limit)return s->status;
 unsigned pair=fps_query_pair(s->node_count,cursor);
 unsigned a=pair/s->node_count,b=pair%s->node_count;
 if(!s->ground_eligible[a]||!s->ground_eligible[b]){
  /* A deck-height portal cannot be the endpoint of a ground leg merely
     because it shares XZ with a walkable cell far below. This adds a block;
     it never invents a positive native proof. */
  if(s->ground_count>=FPH_GROUND_LIMIT){s->valid=0;return FPH_INVALID;}
  s->ground[s->ground_count++]=(FPHGround){s->node[a].id,s->node[b].id,current,FPH_BLOCKED,FPH_STOCK_GROUND,0,0};s->next_pair=cursor+1;s->dirty=1;return s->status;
 }
 double estimate=hypot(hypot(s->node[b].x-s->node[a].x,s->node[b].z-s->node[a].z),s->node[b].y-s->node[a].y);
 /* Coincident graph portals still need stock-native permission. Positive
    scoring epsilon represents an attachment, not a reachability assumption. */
 if(estimate<.001)estimate=.001;
 int slot=fpg_submit(&s->broker,api,grid,current,revision,s->cell[a],s->cell[b],s->node[a].id,s->node[b].id,estimate,FPH_STOCK_GROUND);
 if(slot>=0){s->pending[slot]=(int)pair;s->next_pair=cursor+1;}
 return s->status;
}
static int fps_bridge_proof(FPSession*s,uint64_t bridge,FPHIdentity id,unsigned state){
 if(!s||!s->valid||!fph_identity(id,s->identity)||state>FPH_APPROVED)return 0;
 for(unsigned i=0;i<s->bridge_count;i++)if(s->bridge[i].id==bridge){s->bridge[i].state=state;s->bridge[i].identity=id;s->dirty=1;return 1;}return 0;
}
#endif
