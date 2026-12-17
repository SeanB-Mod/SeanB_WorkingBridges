/* One serialized task owner. Native callbacks publish events; Tick performs
   commands only on the vehicle update thread. Never rebuild a moving curve.
   A deck cannot start until the native ground feeder acknowledges cancellation.
   No raw native pointer, native key, actor transform or steering value here. */
#ifndef FP_ROUTE_OWNER_H
#define FP_ROUTE_OWNER_H
#include "../hybrid_route_plan.h"
enum {FPO_IDLE,FPO_WAIT_PLAN,FPO_GROUND,FPO_WAIT_STOP,FPO_DECK,FPO_DONE,FPO_FAILED,FPO_CANCELLED,FPO_WAIT_DECK,FPO_WAIT_GROUND,FPO_WAIT_GROUND_STOP};
enum {FPO_EVENT_NONE,FPO_EVENT_ARRIVED,FPO_EVENT_FAILED,FPO_EVENT_STOPPED,FPO_EVENT_MANUAL};
typedef struct {
 unsigned state,index,event;uint64_t command,generation;
 FPHIdentity identity;FPHPlan plan;
} FPOwner;
typedef struct {
 void*context;
 int(*ground)(void*,FPHIdentity,uint64_t,const FPHLeg*);
 int(*stop)(void*,FPHIdentity,uint64_t);
 int(*deck)(void*,FPHIdentity,uint64_t,const FPHLeg*);
 /* A geometry/obstruction change invalidates the whole plan before movement.
    This is a snapshot check, not a permission bypass or a physics query. */
 int(*current)(void*,FPHIdentity);
 void(*finished)(void*,FPHIdentity,int);
} FPOAPI;
static void fpo_begin(FPOwner*o,FPHIdentity id){memset(o,0,sizeof(*o));o->identity=id;o->state=FPO_WAIT_PLAN;o->generation=1;}
static int fpo_plan(FPOwner*o,const FPHPlan*p){
 if(!o||!p||o->state!=FPO_WAIT_PLAN||p->status!=FPH_ROUTE||!p->count||p->count>FPH_LEGS||!fph_identity(p->identity,o->identity))return 0;
 /* Validate chain independently at the ownership boundary. */
 for(unsigned i=0;i<p->count;i++)if((p->leg[i].kind!=FPH_GROUND&&p->leg[i].kind!=FPH_DECK)||!p->leg[i].from||!p->leg[i].to||(i&&p->leg[i-1].to!=p->leg[i].from)||
   (p->leg[i].kind==FPH_GROUND&&!p->leg[i].native_request)||(p->leg[i].kind==FPH_DECK&&!p->leg[i].bridge))return 0;
 if(p->leg[p->count-1].to!=p->goal.id)return 0;
 o->plan=*p;o->index=0;return 1;
}
/* Call from scheduler after draining a native-event mailbox, not directly
   under native locks. Command generation prevents an old arrival advancing a
   later leg, destination or manually taken-over vehicle. */
static int fpo_event(FPOwner*o,FPHIdentity id,uint64_t command,unsigned event){
 if(!o||!fph_identity(o->identity,id)||o->command!=command||!command||event>FPO_EVENT_MANUAL||!event||o->state==FPO_CANCELLED||o->state==FPO_DONE||o->state==FPO_FAILED)return 0;
 if(event==FPO_EVENT_ARRIVED&&o->state!=FPO_GROUND&&o->state!=FPO_DECK)return 0;
 if(event==FPO_EVENT_STOPPED&&o->state!=FPO_WAIT_STOP&&o->state!=FPO_WAIT_GROUND_STOP)return 0;
 if(o->event&&o->event!=event)return 0;o->event=event;return 1;
}
static void fpo_finish(FPOwner*o,FPOAPI api,unsigned state){o->state=state;o->event=0;if(api.finished)api.finished(api.context,o->identity,state==FPO_DONE);}
static int fpo_next_command(FPOwner*o){if(o->command==UINT64_MAX)return 0;o->command++;return 1;}
static void fpo_fail(FPOwner*o,FPOAPI api){o->state=FPO_FAILED;o->event=0;if(fpo_next_command(o))api.stop(api.context,o->identity,o->command);if(api.finished)api.finished(api.context,o->identity,0);}
static unsigned fpo_tick(FPOwner*o,FPOAPI api){
 if(!o||!api.current||!api.stop||!api.ground||!api.deck)return FPO_FAILED;
 if(o->state==FPO_IDLE||o->state==FPO_DONE||o->state==FPO_FAILED||o->state==FPO_CANCELLED)return o->state;
 if(!api.current(api.context,o->identity)){o->state=FPO_CANCELLED;o->event=0;return o->state;}
 if(o->event==FPO_EVENT_MANUAL){
  o->event=0;/* revoke before requesting stop; a synchronous event is stale */
  unsigned state=FPO_CANCELLED;o->state=state;if(fpo_next_command(o))api.stop(api.context,o->identity,o->command);return state;
 }
 if(o->event==FPO_EVENT_FAILED){fpo_fail(o,api);return o->state;}
 if((o->state==FPO_GROUND||o->state==FPO_DECK)&&o->event==FPO_EVENT_ARRIVED){
  o->event=0;o->index++;if(o->index==o->plan.count){fpo_finish(o,api,FPO_DONE);return o->state;}o->state=FPO_WAIT_PLAN;
 }
 if(o->state==FPO_WAIT_GROUND_STOP&&o->event==FPO_EVENT_STOPPED){
  o->event=0;if(!fpo_next_command(o)){fpo_finish(o,api,FPO_FAILED);return o->state;}
  o->state=FPO_WAIT_GROUND;return o->state;
 }
 if(o->state==FPO_WAIT_STOP&&o->event==FPO_EVENT_STOPPED){
  o->event=0;if(!fpo_next_command(o)){fpo_finish(o,api,FPO_FAILED);return o->state;}
  o->state=FPO_WAIT_DECK;
 }
 if(o->state==FPO_WAIT_GROUND){
  o->state=FPO_GROUND;int accepted=api.ground(api.context,o->identity,o->command,&o->plan.leg[o->index]);
  if(accepted==2)o->state=FPO_WAIT_GROUND;else if(accepted!=1)fpo_fail(o,api);return o->state;
 }
 if(o->state==FPO_WAIT_DECK){
  int accepted=api.deck(api.context,o->identity,o->command,&o->plan.leg[o->index]);
  if(accepted==1)o->state=FPO_DECK;else if(accepted!=2)fpo_fail(o,api);return o->state;
 }
 if(o->state==FPO_WAIT_PLAN&&o->plan.count){
  const FPHLeg*leg=&o->plan.leg[o->index];if(!fpo_next_command(o)){fpo_finish(o,api,FPO_FAILED);return o->state;}
  int accepted;
  if(leg->kind==FPH_GROUND){o->state=FPO_GROUND;accepted=api.ground(api.context,o->identity,o->command,leg);if(accepted==2){o->state=FPO_WAIT_GROUND;return o->state;}}
  else{o->state=FPO_WAIT_STOP;accepted=api.stop(api.context,o->identity,o->command);}
  if(!accepted)fpo_fail(o,api);
 }
 return o->state;
}
#endif
