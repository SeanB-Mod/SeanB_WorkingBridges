/* Bounded bridge-portal ground queries. Engine bindings are supplied by the
   runtime after version guards pass. No actor request or task is changed here.
   Scheduler calls are serialized; the completion may run on another thread.
   Callback copies only: never call submit/cancel while the grid dispatch lock
   is held. Native result references are released through the supplied adapter. */
#ifndef FP_GROUND_QUERY_BROKER_H
#define FP_GROUND_QUERY_BROKER_H
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include "../hybrid_route_plan.h"
#define FPG_SLOTS 8u
typedef struct {uint64_t count;const void *data;uint64_t capacity;} FPGVector;
typedef struct {
 uint8_t profile,pad[3];float limit;FPGVector source,destination;
 void *callback;uint32_t mode;uint8_t option,pad2[3];uint64_t cookie;
 uint64_t queued_handle;FPGVector dependencies;uint32_t internal_flags,pad3;
} FPGNativeRequest;
_Static_assert(sizeof(FPGNativeRequest)==120&&offsetof(FPGNativeRequest,callback)==56&&offsetof(FPGNativeRequest,cookie)==72,"full native queue-copy request ABI");
_Static_assert(offsetof(FPGNativeRequest,queued_handle)==0x50&&offsetof(FPGNativeRequest,dependencies)==0x58&&offsetof(FPGNativeRequest,internal_flags)==0x70,"native trailing fields");
enum {FPG_FREE,FPG_SUBMITTING,FPG_PENDING,FPG_COMPLETE,FPG_CANCELLED};
typedef struct {uint64_t cookie,handle;uint32_t revision;unsigned valid,reachable;} FPGResult;
struct FPGSlot;
_Static_assert(offsetof(FPGNativeRequest,queued_handle)==0x50&&offsetof(FPGNativeRequest,dependencies)==0x58&&offsetof(FPGNativeRequest,internal_flags)==0x70,"native trailing fields");
typedef void (*FPGNotify)(struct FPGSlot*,void**);
typedef struct {
 void *context;
 uint64_t *(*submit)(void*,void*,uint64_t*,const FPGNativeRequest*);
 void (*cancel)(void*,void*,uint64_t);
 /* Copy must validate result layout, exactly one outcome and native revision.
    Release consumes exactly the callback's parameter-copy reference. */
 int (*copy)(void*,const void*,FPGResult*);
 void (*release)(void*,void*);
} FPGAPI;
typedef struct FPGSlot {
 const FPGNotify *vtable; /* native callback interface, slot zero */
 FPGAPI api;void *grid;FPHGround proof;uint32_t source,destination,revision;
 uint64_t cookie,handle;_Atomic unsigned state;FPGResult result;void*certificate;
} FPGSlot;
typedef struct {FPGSlot slot[FPG_SLOTS];uint64_t next_cookie;} FPGBroker;
static void fpg_notify(FPGSlot*s,void**parameter){
 unsigned state=atomic_load_explicit(&s->state,memory_order_acquire);
 void *result=parameter?*parameter:NULL;FPGResult value={0};FPGAPI api=s->api;
 int copied=result&&api.copy(api.context,result,&value);
 /* Cancellation is serialized against native delivery by the grid dispatch
    lock. State publication still uses acquire/release for scheduler readers. */
 /* A malformed current completion must fail the query, not strand it in
    PENDING forever. It can only produce a negative/invalid outcome. A copied
    callback with the wrong cookie remains stale and is ignored. */
 unsigned publish=(state==FPG_PENDING||state==FPG_SUBMITTING)&&(!copied||value.cookie==s->cookie);
 if(publish)s->result=value;
 if(result)api.release(api.context,result);
 if(parameter)*parameter=NULL;
 /* COMPLETE permits immediate slot reuse. Publish it only after reference
    release and all other callback work; touch no slot fields afterwards. */
 if(publish){
  unsigned expected=atomic_load_explicit(&s->state,memory_order_acquire);
  while(expected==FPG_PENDING||expected==FPG_SUBMITTING)if(atomic_compare_exchange_weak_explicit(&s->state,&expected,FPG_COMPLETE,memory_order_release,memory_order_acquire))return;
  /* An old-world abandonment can revoke delivery without calling a dead grid.
     Such a slot is quarantined; release a certificate retained during copy. */
  if(s->certificate){api.release(api.context,s->certificate);s->certificate=NULL;}
 }
}
static const FPGNotify fpg_vtable[]={fpg_notify};
static void fpg_init(FPGBroker*b){memset(b,0,sizeof(*b));for(unsigned i=0;i<FPG_SLOTS;i++){b->slot[i].vtable=fpg_vtable;atomic_init(&b->slot[i].state,FPG_FREE);}}
/* Fine cell encoding is tile-major, not a row-major world-cell offset. */
static int fpg_cell(double x,double z,double ox,double oz,double step,unsigned columns,unsigned rows,uint32_t*out){
 if(!out||!columns||!rows||columns>4096||rows>4096||!isfinite(x)||!isfinite(z)||!isfinite(ox)||!isfinite(oz)||!isfinite(step)||step<=0)return 0;
 double xx=floor((x-ox)/step),zz=floor((z-oz)/step);
 if(xx<0||zz<0||xx>=columns*16.0||zz>=rows*16.0)return 0;
 unsigned cx=(unsigned)xx,cz=(unsigned)zz;uint64_t cell=(((uint64_t)(cz>>4)*columns+(cx>>4))<<8)+(cz&15)*16+(cx&15);
 if(cell>UINT32_MAX)return 0;*out=(uint32_t)cell;return 1;
}
/* Ground permission must already be stock-only before calling this function.
   Never label outcomes stock if shared bridge exceptions remain enabled. */
static int fpg_submit(FPGBroker*b,FPGAPI api,void*grid,FPHIdentity identity,uint32_t revision,uint32_t source,uint32_t destination,uint64_t from,uint64_t to,double estimate,unsigned stock_policy){
 if(!b||!grid||!api.submit||!api.cancel||!api.copy||!api.release||stock_policy!=FPH_STOCK_GROUND||!from||!to||from==to||!identity.uid||!identity.intent||identity.profile>255||!identity.profile||!isfinite(estimate)||estimate<=0||b->next_cookie==UINT64_MAX)return -1;
 unsigned i;for(i=0;i<FPG_SLOTS;i++)if(atomic_load(&b->slot[i].state)==FPG_FREE)break;if(i==FPG_SLOTS)return -1;
 FPGSlot*s=&b->slot[i];if(s->certificate){s->api.release(s->api.context,s->certificate);s->certificate=NULL;}s->api=api;s->grid=grid;s->revision=revision;s->source=source;s->destination=destination;s->cookie=++b->next_cookie;s->handle=UINT64_MAX;memset(&s->result,0,sizeof(s->result));
 s->proof=(FPHGround){from,to,identity,FPH_UNKNOWN,FPH_STOCK_GROUND,estimate,0};
 FPGNativeRequest request={0};request.profile=(uint8_t)identity.profile;request.limit=FLT_MAX;request.mode=0;request.source=(FPGVector){1,&s->source,1};request.destination=(FPGVector){1,&s->destination,1};request.callback=s;request.cookie=s->cookie;
 atomic_store_explicit(&s->state,FPG_SUBMITTING,memory_order_release);
 uint64_t*out=api.submit(api.context,grid,&s->handle,&request);
 if(out!=&s->handle||s->handle==UINT64_MAX){
  /* An unexpected return cannot justify reusing a potentially queued callback.
     Quarantine this fixed-lifetime slot rather than guessing ownership. */
  unsigned old=atomic_exchange(&s->state,FPG_CANCELLED);if(old==FPG_COMPLETE&&s->certificate){s->api.release(s->api.context,s->certificate);s->certificate=NULL;}return -1;
 }
 unsigned expected=FPG_SUBMITTING;atomic_compare_exchange_strong_explicit(&s->state,&expected,FPG_PENDING,memory_order_release,memory_order_acquire);return(int)i;
}
static int fpg_take(FPGBroker*b,unsigned slot,FPHIdentity current,uint32_t revision,FPHGround*out){
 if(!b||slot>=FPG_SLOTS||!out)return 0;FPGSlot*s=&b->slot[slot];if(atomic_load_explicit(&s->state,memory_order_acquire)!=FPG_COMPLETE)return 0;
 FPGResult value=s->result;int valid=value.valid&&value.cookie==s->cookie&&value.handle==s->handle&&value.revision==revision&&s->revision==revision&&fph_identity(s->proof.identity,current);
 if(valid){*out=s->proof;out->native_request=s->cookie;out->state=value.reachable?FPH_APPROVED:FPH_BLOCKED;}
 atomic_store_explicit(&s->state,FPG_FREE,memory_order_release);return valid?1:-1;
}
static void fpg_cancel(FPGBroker*b,unsigned slot){
 if(!b||slot>=FPG_SLOTS)return;FPGSlot*s=&b->slot[slot];unsigned old=atomic_exchange_explicit(&s->state,FPG_CANCELLED,memory_order_acq_rel);if(old==FPG_FREE){atomic_store(&s->state,FPG_FREE);return;}
 /* Native cancel takes the dispatcher lock, so a callback cannot still be
    using this slot when it returns. Unknown submit ownership stays quarantined. */
 if(old==FPG_COMPLETE&&s->certificate){s->api.release(s->api.context,s->certificate);s->certificate=NULL;}
 if(s->handle==UINT64_MAX)return;s->api.cancel(s->api.context,s->grid,s->handle);if(s->certificate){s->api.release(s->api.context,s->certificate);s->certificate=NULL;}atomic_store_explicit(&s->state,FPG_FREE,memory_order_release);
}
#endif
