#ifndef FP_DINOSAUR_NATIVE_QUERY_H
#define FP_DINOSAUR_NATIVE_QUERY_H

#include "../Vehicle/Integration/ground_query_broker.h"
#include "dinosaur_route_exit.h"

enum { FP_DINO_FULL_ROUTE_MODE=1, FP_DINO_NATIVE_NODE_BYTES=12 };

/* Match the full-route request constructed for an animal. Keep its profile and
   options, and give the verification query its own endpoints and callback. */
static int dino_prepare_path_query(FPGNativeRequest *query,const FPGNativeRequest *stock,
                                   const uint32_t *source,const uint32_t *destination,
                                   void *callback,uint64_t cookie){
    if(!query||!stock||stock->mode!=FP_DINO_FULL_ROUTE_MODE||!source||!destination||
       !callback||callback==stock->callback||!cookie||cookie==stock->cookie||
       !isfinite(stock->limit)||stock->limit<=0)return 0;
    *query=(FPGNativeRequest){
        .profile=stock->profile,.limit=stock->limit,
        .source={1,source,1},.destination={1,destination,1},
        .callback=callback,.mode=FP_DINO_FULL_ROUTE_MODE,.option=stock->option,.cookie=cookie
    };
    return 1;
}

/* The engine's full-route result points to a vector of 12-byte navigation
   records at +0x60. Copy while the callback owns its result reference.
   These records still need stock waypoint conversion before deck validation. */
static size_t dino_copy_path_nodes(const void *result,uintptr_t vtable,uint64_t cookie,
                                   uint64_t handle,unsigned revision,void *out,size_t bytes){
    if(!result||!vtable||!cookie||handle==UINT64_MAX||!out||!readable(result,0x88)||
       read_pointer(result,0)!=vtable||read_pointer(result,0x78)!=cookie||
       read_pointer(result,0x80)!=handle||read_u32(result,0x54)!=revision||
       *((const unsigned char *)result+0x50))return 0;
    const unsigned char *outcome=(const unsigned char *)read_pointer(result,0x18);
    if(!readable(outcome,1)||!*outcome)return 0;
    const void *nodes=(const void *)read_pointer(result,0x60);
    if(!readable(nodes,16))return 0;
    size_t count=read_pointer(nodes,0);
    const void *data=(const void *)read_pointer(nodes,8);
    if(!count||count>bytes/FP_DINO_NATIVE_NODE_BYTES||
       !readable(data,count*FP_DINO_NATIVE_NODE_BYTES))return 0;
    memcpy(out,data,count*FP_DINO_NATIVE_NODE_BYTES);
    return count;
}

typedef struct FPDinoProofQuery FPDinoProofQuery;
typedef void (*FPDinoPathNotify)(FPDinoProofQuery *,void **);
typedef enum {
    FP_DINO_QUERY_IDLE,FP_DINO_QUERY_SUBMITTING,FP_DINO_QUERY_PENDING,
    FP_DINO_QUERY_COMPLETE,FP_DINO_QUERY_CANCELLED
} FPDinoQueryState;

struct FPDinoProofQuery {
    const FPDinoPathNotify *vtable;
    FPGAPI api;
    void *grid,*nodes;
    size_t bytes,count;
    uintptr_t result_vtable;
    uint64_t cookie,handle,reported_handle;
    unsigned world,revision;
    uint32_t source,destination;
    int native_status,native_reachable,empty_local_route;
    _Atomic unsigned state;
};

/* The navigation dispatcher supplies one result reference. The callback
   only copies data and releases that reference, even for error results. */
static void dino_proof_path_ready(FPDinoProofQuery *query,void **parameter){
    void *result=parameter?*parameter:NULL;
    unsigned state=atomic_load_explicit(&query->state,memory_order_acquire);
    int publish=state==FP_DINO_QUERY_PENDING||state==FP_DINO_QUERY_SUBMITTING;
    if(publish){
        query->reported_handle=readable(result,0x88)?read_pointer(result,0x80):UINT64_MAX;
        query->native_status=-1;
        query->native_reachable=-1;
        if(readable(result,0x88)&&read_pointer(result,0)==query->result_vtable){
            query->native_status=((const unsigned char *)result)[0x50];
            const unsigned char *outcome=(const unsigned char *)read_pointer(result,0x18);
            if(readable(outcome,1))query->native_reachable=*outcome;
            const void *nodes=(const void *)read_pointer(result,0x60);
            query->empty_local_route=query->native_status==0&&query->native_reachable>0&&
                query->source>>8==query->destination>>8&&
                read_pointer(result,0x78)==query->cookie&&read_u32(result,0x54)==query->revision&&
                readable(nodes,16)&&read_pointer(nodes,0)==0;
        }
        query->count=dino_copy_path_nodes(result,query->result_vtable,query->cookie,
            query->reported_handle,query->revision,query->nodes,query->bytes);
    }
    if(result)query->api.release(query->api.context,result);
    if(parameter)*parameter=NULL;
    if(publish){
        state=atomic_load_explicit(&query->state,memory_order_acquire);
        while(state==FP_DINO_QUERY_PENDING||state==FP_DINO_QUERY_SUBMITTING)
            if(atomic_compare_exchange_weak_explicit(&query->state,&state,FP_DINO_QUERY_COMPLETE,
                memory_order_release,memory_order_relaxed))break;
    }
}

static const FPDinoPathNotify dino_proof_query_vtable[]={dino_proof_path_ready};

/* The caller retains the slot and output storage through cancellation.
   The native submitter copies the request and its cell lists. */
static int dino_submit_proof_query(FPDinoProofQuery *query,FPGAPI api,void *grid,
                                    uintptr_t vtable,const FPGNativeRequest *stock,uint64_t cookie,
                                    unsigned world,unsigned revision,uint32_t source,
                                    uint32_t destination,void *nodes,size_t bytes){
    if(!query||atomic_load(&query->state)!=FP_DINO_QUERY_IDLE||!grid||!vtable||!nodes||
       bytes<FP_DINO_NATIVE_NODE_BYTES||!api.submit||!api.cancel||!api.release)return 0;
    query->source=source;
    query->destination=destination;
    FPGNativeRequest request;
    if(!dino_prepare_path_query(&request,stock,&query->source,&query->destination,query,cookie))
        return 0;
    query->vtable=dino_proof_query_vtable;
    query->api=api;
    query->grid=grid;
    query->nodes=nodes;
    query->bytes=bytes;
    query->count=0;
    query->empty_local_route=0;
    query->native_status=query->native_reachable=-1;
    query->result_vtable=vtable;
    query->cookie=cookie;
    query->world=world;
    query->revision=revision;
    query->handle=query->reported_handle=UINT64_MAX;
    atomic_store_explicit(&query->state,FP_DINO_QUERY_SUBMITTING,memory_order_release);
    uint64_t *out=api.submit(api.context,grid,&query->handle,&request);
    if(out!=&query->handle||query->handle==UINT64_MAX){
        /* Unknown ownership cannot justify immediate slot reuse. */
        atomic_store(&query->state,FP_DINO_QUERY_CANCELLED);
        return 0;
    }
    unsigned expected=FP_DINO_QUERY_SUBMITTING;
    atomic_compare_exchange_strong_explicit(&query->state,&expected,FP_DINO_QUERY_PENDING,
        memory_order_release,memory_order_relaxed);
    return 1;
}

static int dino_take_proof_query(FPDinoProofQuery *query,unsigned world,unsigned revision,
                                 size_t *count,int allow_local){
    if(atomic_load_explicit(&query->state,memory_order_acquire)!=FP_DINO_QUERY_COMPLETE)return 0;
    *count=query->count;
    int valid=world==query->world&&revision==query->revision&&
              query->reported_handle==query->handle&&(*count||(allow_local&&query->empty_local_route));
    if(!valid)*count=0;
    atomic_store(&query->state,FP_DINO_QUERY_IDLE);
    return valid?1:-1;
}

static void dino_cancel_proof_query(FPDinoProofQuery *query){
    unsigned old=atomic_exchange(&query->state,FP_DINO_QUERY_CANCELLED);
    if(old!=FP_DINO_QUERY_IDLE&&old!=FP_DINO_QUERY_COMPLETE){
        if(query->handle==UINT64_MAX)return;
        query->api.cancel(query->api.context,query->grid,query->handle);
    }
    atomic_store(&query->state,FP_DINO_QUERY_IDLE);
}

typedef unsigned char (*FPDinoNativeConvert)(void *,const void *,const float *,const float *,
                                             const float *,FPGVector *,unsigned char *);
typedef void (*FPDinoNativeFreeVector)(FPGVector *);
typedef struct {
    FPDinoNativeConvert convert;
    FPDinoNativeFreeVector release;
} FPDinoWaypointConverter;

typedef struct {
    uint64_t reserved;
    void *data;
    uint64_t capacity,start,count;
} FPDinoNativeCorridor;
_Static_assert(offsetof(FPDinoNativeCorridor,count)==0x20,"native corridor ring layout");

typedef struct {
    void (*expand)(void *,unsigned char,void *,const FPGVector *,uint32_t,
                   unsigned char,FPDinoNativeCorridor *);
    void (*release_regions)(void *,FPDinoNativeCorridor *);
    void (*release_memory)(void *);
} FPDinoCorridorMethods;

/* The ring owns regional references until conversion finishes or is abandoned.
   Begin, poll and release on the navigation scheduler while its owner lives. */
static void dino_release_corridor(FPDinoCorridorMethods api,void *navigation,
                                  FPDinoNativeCorridor *corridor){
    if(corridor->count)api.release_regions(navigation,corridor);
    if(corridor->data)api.release_memory(corridor);
    *corridor=(FPDinoNativeCorridor){0};
}

static int dino_expand_corridor(FPDinoCorridorMethods api,void *navigation,unsigned char profile,
                                uint32_t destination,const void *nodes,size_t bytes,size_t count,
                                FPDinoNativeCorridor *corridor){
    if(!api.expand||!api.release_regions||!api.release_memory||!navigation||!nodes||
       !count||count>=UINT32_MAX||count>bytes/FP_DINO_NATIVE_NODE_BYTES||
       !corridor||corridor->data||corridor->count)return 0;
    FPGVector input={count,nodes,count};
    api.expand(navigation,profile,NULL,&input,destination>>8,(unsigned char)destination,corridor);
    if(corridor->data&&corridor->count==count+1&&corridor->count<=corridor->capacity&&
       corridor->start<corridor->capacity)return 1;
    dino_release_corridor(api,navigation,corridor);
    return 0;
}

typedef unsigned char (*FPDinoRegionReady)(void *,const FPDinoNativeCorridor *);

/* The stock corridor constructor always adds a destination reference.
   An empty node vector requests only that reference, without asking the
   ground planner to find a walkable path to this cell. */
static int dino_pin_destination_region(FPDinoCorridorMethods api,void *navigation,
                                       unsigned char profile,uint32_t cell,
                                       FPDinoNativeCorridor *corridor){
    if(!navigation||!api.expand||!api.release_regions||!api.release_memory||
       !corridor||corridor->data||corridor->count||cell==UINT32_MAX)return 0;
    const FPGVector empty={0};
    api.expand(navigation,profile,NULL,&empty,cell>>8,(unsigned char)cell,corridor);
    if(corridor->data&&corridor->count==1&&corridor->start<corridor->capacity)return 1;
    dino_release_corridor(api,navigation,corridor);
    return 0;
}

static int dino_destination_region_key(FPDinoRegionReady ready,void *navigation,
                                       const FPDinoNativeCorridor *corridor,uint64_t *key){
    if(!ready||!navigation||!key||!corridor||corridor->count!=1||
       corridor->capacity>SIZE_MAX/sizeof(uint64_t)||corridor->start>=corridor->capacity||
       !readable(corridor->data,corridor->capacity*sizeof(uint64_t))||
       !ready(navigation,corridor))return 0;
    uint64_t value=read_pointer(corridor->data,corridor->start*sizeof(uint64_t));
    if(value==UINT64_MAX)return 0;
    *key=value;
    return 1;
}

/* The input is the engine's expanded corridor, not the raw query nodes.
   Call during a navigation job that owns the corridor and its provider.
   The stock converter can grow its output with the game allocator. */
static size_t dino_convert_corridor(FPDinoWaypointConverter api,void *navigation,
                                    const void *corridor,const float origin[4],
                                    const float goal[4],const float conversion_limit[4],
                                    void *out,size_t bytes){
    if(!api.convert||!api.release||!navigation||!corridor||!origin||!goal||
       !conversion_limit||!out||bytes<FP_DINOSAUR_WAYPOINT_BYTES)return 0;
    _Alignas(16) float start[4],target[4],limit[4];
    memcpy(start,origin,sizeof(start));
    memcpy(target,goal,sizeof(target));
    memcpy(limit,conversion_limit,sizeof(limit));
    FPGVector rows={0};
    unsigned char status=0;
    unsigned char converted=api.convert(navigation,corridor,start,target,limit,&rows,&status);
    size_t count=0;
    if(converted&&status&&rows.count&&rows.count<=rows.capacity&&
       rows.count<=bytes/FP_DINOSAUR_WAYPOINT_BYTES&&
       readable(rows.data,(size_t)rows.count*FP_DINOSAUR_WAYPOINT_BYTES)){
        count=(size_t)rows.count;
        const unsigned char *points=rows.data;
        for(size_t i=0;i<count;i++){
            FPDinosaurBankExit point;
            memcpy(&point,points+i*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(point));
            if(!isfinite(point.x)||!isfinite(point.y)||!isfinite(point.z)){
                count=0;
                break;
            }
        }
        if(count)memcpy(out,points,count*FP_DINOSAUR_WAYPOINT_BYTES);
    }
    api.release(&rows);
    return count;
}

typedef enum {
    FP_DINO_LEG_WAITING,FP_DINO_LEG_READY,FP_DINO_LEG_REJECTED
} FPDinoLegStatus;

/* Owned by the scheduler until the private navigation job has completed.
   Keep both endpoint transforms, since the conversion uses more than XYZ. */
typedef struct {
    FPDinoProofQuery query;
    FPDinoNativeCorridor corridor;
    _Alignas(16) float from[4],to[4],conversion_limit[4];
    void *navigation;
    unsigned world,revision;
    unsigned char profile;
    size_t node_count;
} FPDinoLegBuild;

/* Invoke only with the same live native navigation owner used to expand
   the corridor. Cancelling a queued request must precede slot reuse. */
static void dino_cancel_leg(FPDinoLegBuild *leg,FPDinoCorridorMethods corridors){
    dino_cancel_proof_query(&leg->query);
    if(leg->corridor.data)
        dino_release_corridor(corridors,leg->navigation,&leg->corridor);
    leg->navigation=NULL;
}

static FPDinoLegStatus dino_poll_native_leg(FPDinoLegBuild *leg,FPDinoCorridorMethods corridors,
                                            FPDinoWaypointConverter converter,void *navigation,
                                            unsigned world,unsigned revision,void *out,
                                            size_t bytes,size_t *waypoints){
    *waypoints=0;
    if(!navigation||navigation!=leg->navigation)return FP_DINO_LEG_REJECTED;
    if(world!=leg->world||revision!=leg->revision){
        dino_cancel_leg(leg,corridors);
        return FP_DINO_LEG_REJECTED;
    }
    if(!leg->corridor.data){
        size_t nodes=leg->node_count;
        if(!nodes){
            int result=dino_take_proof_query(&leg->query,world,revision,&nodes,1);
            if(!result)return FP_DINO_LEG_WAITING;
            if(result<0)return FP_DINO_LEG_REJECTED;
        }
        const int expanded=nodes?dino_expand_corridor(corridors,navigation,leg->profile,
            leg->query.destination,leg->query.nodes,leg->query.bytes,nodes,&leg->corridor):
            dino_pin_destination_region(corridors,navigation,leg->profile,leg->query.destination,&leg->corridor);
        if(!expanded)
            return FP_DINO_LEG_REJECTED;
        leg->node_count=nodes;
    }
    *waypoints=dino_convert_corridor(converter,navigation,&leg->corridor,leg->from,leg->to,
                                     leg->conversion_limit,out,bytes);
    if(!*waypoints)return FP_DINO_LEG_WAITING;
    dino_release_corridor(corridors,navigation,&leg->corridor);
    leg->navigation=NULL;
    return FP_DINO_LEG_READY;
}

typedef struct {
    FPDinoLegBuild to_bank,onward;
    size_t bank_points,onward_points;
} FPDinoPairedBuild;

typedef struct {
    FPGAPI queries;
    void *grid,*navigation;
    uintptr_t result_vtable;
    const FPGNativeRequest *stock;
    unsigned world,revision;
    float position_w;
} FPDinoProofProvider;

/* The two private requests are separate from the actor's movement task. If
   either submit fails, the pair cannot be used to stop or retarget the actor. */
static int dino_start_paired_legs(FPDinoPairedBuild *pair,const FPDinoProofProvider *provider,
                                  const FPDinosaurBankExit points[2][2],const uint32_t cells[2][2],
                                  const uint64_t cookies[2],void *bank_nodes,void *onward_nodes,
                                  size_t bytes){
    if(!provider||!provider->stock||!provider->navigation||!isfinite(provider->position_w)||
       !cookies[0]||!cookies[1]||cookies[0]==cookies[1]||
       atomic_load(&pair->to_bank.query.state)!=FP_DINO_QUERY_IDLE||
       atomic_load(&pair->onward.query.state)!=FP_DINO_QUERY_IDLE||
       pair->to_bank.corridor.data||pair->onward.corridor.data)return 0;
    for(unsigned i=0;i<2;i++){
        const FPDinosaurBankExit a=points[i][0],b=points[i][1];
        if(!isfinite(a.x)||!isfinite(a.y)||!isfinite(a.z)||
           !isfinite(b.x)||!isfinite(b.y)||!isfinite(b.z))return 0;
    }
    FPDinoLegBuild *legs[2]={&pair->to_bank,&pair->onward};
    pair->bank_points=pair->onward_points=0;
    for(unsigned i=0;i<2;i++){
        FPDinoLegBuild *leg=legs[i];
        leg->navigation=provider->navigation;
        leg->world=provider->world;
        leg->revision=provider->revision;
        leg->profile=provider->stock->profile;
        leg->node_count=0;
        const FPDinosaurBankExit a=points[i][0],b=points[i][1];
        const float from[4]={a.x,a.y,a.z,provider->position_w};
        const float to[4]={b.x,b.y,b.z,provider->position_w};
        memcpy(leg->from,from,sizeof(from));
        memcpy(leg->to,to,sizeof(to));
        leg->conversion_limit[0]=FLT_MAX;
        if(!dino_submit_proof_query(&leg->query,provider->queries,provider->grid,
             provider->result_vtable,provider->stock,cookies[i],provider->world,provider->revision,
             cells[i][0],cells[i][1],i?onward_nodes:bank_nodes,bytes)){
            if(i)dino_cancel_proof_query(&legs[0]->query);
            return 0;
        }
    }
    return 1;
}

/* Once either proof completes, keep its copied waypoints while the other
   finishes. An old or rejected leg invalidates the whole pair. */
static FPDinoLegStatus dino_poll_paired_legs(FPDinoPairedBuild *pair,
                                             FPDinoCorridorMethods corridors,
                                             FPDinoWaypointConverter converter,void *navigation,
                                             unsigned world,unsigned revision,
                                             void *bank,size_t bank_bytes,
                                             void *onward,size_t onward_bytes){
    FPDinoLegStatus bank_status=FP_DINO_LEG_READY,onward_status=FP_DINO_LEG_READY;
    if(pair->to_bank.world!=world||pair->onward.world!=world||
       pair->to_bank.revision!=revision||pair->onward.revision!=revision){
        bank_status=FP_DINO_LEG_REJECTED;
    }else{
        if(!pair->bank_points)
            bank_status=dino_poll_native_leg(&pair->to_bank,corridors,converter,navigation,
                world,revision,bank,bank_bytes,&pair->bank_points);
        if(bank_status!=FP_DINO_LEG_REJECTED&&!pair->onward_points)
            onward_status=dino_poll_native_leg(&pair->onward,corridors,converter,navigation,
                world,revision,onward,onward_bytes,&pair->onward_points);
    }
    if(bank_status==FP_DINO_LEG_REJECTED||onward_status==FP_DINO_LEG_REJECTED){
        /* Do not call a different or unloaded navigation owner. Its
           pending native work must be retired by that owner's scheduler. */
        if(pair->to_bank.navigation==navigation)dino_cancel_leg(&pair->to_bank,corridors);
        if(pair->onward.navigation==navigation)dino_cancel_leg(&pair->onward,corridors);
        pair->bank_points=pair->onward_points=0;
        return FP_DINO_LEG_REJECTED;
    }
    return pair->bank_points&&pair->onward_points?FP_DINO_LEG_READY:FP_DINO_LEG_WAITING;
}

#endif
