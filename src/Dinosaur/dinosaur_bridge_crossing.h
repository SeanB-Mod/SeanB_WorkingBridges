#ifndef FP_DINOSAUR_BRIDGE_CROSSING_H
#define FP_DINOSAUR_BRIDGE_CROSSING_H

#include "dinosaur_route_exit.h"

typedef struct {
    FPDinosaurBankExit bank[2],tip[2];
    float length,half_width;
} FPDinosaurBridgeCrossing;

/* Try other lanes at the same end when the centre landing is blocked. */
static int dinosaur_crossing_bank(const FPSpan *span,unsigned end,FPDinosaurGroundHeight ground,
                                  void *terrain,FPDinosaurBankExit *bank){
    if(dinosaur_bank_at_end(span,end,ground,terrain,bank))return 1;
    const float dx=span->bx-span->ax,dz=span->bz-span->az;
    const float length=hypotf(dx,dz);
    if(!isfinite(length)||length<.5f||span->half_width<=1.f)return 0;
    const float offset=fminf(span->half_width*.5f,span->half_width-1.f);
    for(int side=-1;side<=1;side+=2){
        FPSpan lane=*span;
        const float x=-dz/length*offset*(float)side,z=dx/length*offset*(float)side;
        lane.ax+=x;
        lane.bx+=x;
        lane.az+=z;
        lane.bz+=z;
        if(dinosaur_bank_at_end(&lane,end,ground,terrain,bank))return 1;
    }
    return 0;
}

/* A crossing is one directed span with two exterior dry banks. Candidate
   discovery never treats the sides or a low path beneath the deck as exits. */
static int dinosaur_bridge_crossing(const FPSpan *span,unsigned entry,
                                     FPDinosaurGroundHeight dry_bank,void *terrain,
                                     FPDinosaurBridgeCrossing *crossing){
    if(!span||entry>1||!crossing)return 0;
    FPDinosaurBridgeCrossing next;
    if(!dinosaur_crossing_bank(span,entry,dry_bank,terrain,&next.bank[0])||
       !dinosaur_crossing_bank(span,entry^1,dry_bank,terrain,&next.bank[1]))return 0;
    const FPDinosaurBankExit a={span->ax,span->ay,span->az},b={span->bx,span->by,span->bz};
    next.tip[0]=entry?b:a;
    next.tip[1]=entry?a:b;
    next.length=hypotf(span->bx-span->ax,span->bz-span->az);
    next.half_width=span->half_width;
    *crossing=next;
    return 1;
}

/* Consider a crossing only for a task on opposite banks. Do not redirect
   ordinary movement along one bank, under the bridge, or from mid-span. */
static int dinosaur_crossing_direction(const FPSpan *span,FPDinosaurBankExit from,
                                         FPDinosaurBankExit destination,unsigned *entry){
    float dx=span->bx-span->ax,dz=span->bz-span->az;
    float length=hypotf(dx,dz);
    if(!entry||!isfinite(length)||length<.5f)return 0;
    dx/=length;
    dz/=length;
    float from_along=(from.x-span->ax)*dx+(from.z-span->az)*dz;
    float goal_along=(destination.x-span->ax)*dx+(destination.z-span->az)*dz;
    if(!isfinite(from_along)||!isfinite(goal_along))return 0;
    if(from_along<=0.f&&goal_along>=length){
        *entry=0;
        return 1;
    }
    if(from_along>=length&&goal_along<=0.f){
        *entry=1;
        return 1;
    }
    return 0;
}

/* The two native ground queries stop at the dry banks. The intervening
   deck belongs to the bridge and is validated separately. */
static int dinosaur_crossing_ground_legs(const FPSpan *span,unsigned entry,
    FPDinosaurBankExit origin,FPDinosaurBankExit goal,FPDinosaurGroundHeight ground,
    void *terrain,FPDinosaurBridgeCrossing *crossing,FPDinosaurBankExit legs[2][2]){
    if(!isfinite(origin.y)||!isfinite(goal.y)||
       !dinosaur_bridge_crossing(span,entry,ground,terrain,crossing))return 0;
    float ground_y=ground(terrain,origin.x,origin.z);
    if(!isfinite(ground_y)||fabsf(origin.y-ground_y)>.5f)return 0;
    legs[0][0]=origin;
    legs[0][1]=crossing->bank[0];
    legs[1][0]=crossing->bank[1];
    legs[1][1]=goal;
    return 1;
}

enum { FP_DINO_BRIDGE_CROSSING_POINTS=6 };

/* Signed lane is relative to travel direction. Keep body clearance inside
   the deck and converge smoothly to the verified bank connections. */
static int dinosaur_crossing_points(FPDinosaurBridgeCrossing crossing,float lane,float clearance,
                                      FPDinosaurBankExit points[FP_DINO_BRIDGE_CROSSING_POINTS]){
    if(!isfinite(lane)||!isfinite(clearance)||clearance<=0.f||clearance>=crossing.half_width||
       !isfinite(crossing.length)||crossing.length<.5f)return 0;
    float dx=(crossing.tip[1].x-crossing.tip[0].x)/crossing.length;
    float dz=(crossing.tip[1].z-crossing.tip[0].z)/crossing.length;
    float usable=crossing.half_width-clearance;
    float offset=fmaxf(-usable,fminf(usable,lane));
    float taper=fminf(fmaxf(crossing.half_width,fabsf(offset)*2.f),crossing.length/3.f);
    FPDinosaurBankExit a=dinosaur_segment_point(crossing.tip[0],crossing.tip[1],taper/crossing.length);
    FPDinosaurBankExit b=dinosaur_segment_point(crossing.tip[0],crossing.tip[1],1.f-taper/crossing.length);
    a.x-=dz*offset;
    a.z+=dx*offset;
    b.x-=dz*offset;
    b.z+=dx*offset;
    points[0]=crossing.bank[0];
    points[1]=crossing.tip[0];
    points[2]=a;
    points[3]=b;
    points[4]=crossing.tip[1];
    points[5]=crossing.bank[1];
    return 1;
}

/* Only the designated bank is a legal end, even if ground at a side is
   close enough for ordinary movement to step down. */
static int dinosaur_crossing_exit(const FPSpan *span,FPDinosaurBridgeCrossing crossing,
                                  FPDinosaurBankExit from,const void *points,size_t count,
                                  FPDinosaurGroundHeight dry_bank,void *terrain){
    FPDinosaurBankExit edge={NAN,NAN,NAN};
    FPDinosaurExitResult result=dinosaur_route_exit_from(span,1,0,from,points,count,
        FP_DINOSAUR_WAYPOINT_BYTES,dry_bank,terrain,&edge,NULL,NULL,NULL);
    if(result==FP_DINOSAUR_EXIT_SUPPORTED)return 1;
    if(result!=FP_DINOSAUR_EXIT_BANK)return 0;
    FPDinosaurBankExit bank=crossing.bank[1];
    float dx=crossing.tip[1].x-crossing.tip[0].x;
    float dz=crossing.tip[1].z-crossing.tip[0].z;
    float side=fabsf((edge.x-bank.x)*dz-(edge.z-bank.z)*dx)/crossing.length;
    float along=fabsf(((edge.x-bank.x)*dx+(edge.z-bank.z)*dz)/crossing.length);
    return side<=.25f&&along<=.35f&&fabsf(edge.y-bank.y)<=.5f;
}
typedef struct {
    FPDinosaurBankExit from;
    const void *records;
    size_t bytes,count;
} FPDinoGroundRoute;

typedef struct {
    FPDinosaurBankExit deck[FP_DINO_BRIDGE_CROSSING_POINTS];
    FPDinoGroundRoute approach,onward;
} FPDinoCrossingRoute;

/* Keep the native ground records intact. Deck poses have no ground-region
   key and are kept separate for the bridge movement handoff. Borrow the
   ground records only while their completed proof buffers remain owned. */
static int dinosaur_crossing_route(const FPSpan *span,FPDinosaurBridgeCrossing crossing,
                                    float lane,float clearance,FPDinoGroundRoute approach,
                                    FPDinoGroundRoute onward,FPDinosaurBankExit destination,
                                    FPDinosaurGroundHeight dry_bank,void *terrain,
                                    FPDinoCrossingRoute *out){
    if(!out||hypotf(onward.from.x-crossing.bank[1].x,onward.from.z-crossing.bank[1].z)>.25f||
       fabsf(onward.from.y-crossing.bank[1].y)>.25f||
       !isfinite(onward.from.x)||!isfinite(onward.from.y)||!isfinite(onward.from.z)||
       !dinosaur_route_reaches(approach.records,approach.bytes,approach.count,
         crossing.bank[0],.25f)||
       !dinosaur_route_reaches(onward.records,onward.bytes,onward.count,destination,.25f))return 0;
    FPDinoCrossingRoute route={.approach=approach,.onward=onward};
    if(!dinosaur_crossing_points(crossing,lane,clearance,route.deck))return 0;
    float rows[FP_DINO_BRIDGE_CROSSING_POINTS-2][8]={0};
    for(unsigned i=0;i<FP_DINO_BRIDGE_CROSSING_POINTS-2;i++)
        memcpy(rows[i],&route.deck[i+2],sizeof(route.deck[0]));
    if(!dinosaur_crossing_exit(span,crossing,route.deck[1],rows,
                               FP_DINO_BRIDGE_CROSSING_POINTS-2,dry_bank,terrain))return 0;
    *out=route;
    return 1;
}
typedef enum {
    FP_DINO_CROSSING_IDLE,
    FP_DINO_CROSSING_APPROACH,
    FP_DINO_CROSSING_DECK,
    FP_DINO_CROSSING_ONWARD
} FPDinoCrossingPhase;

typedef struct {
    uint64_t actor,task;
    unsigned world,bridge_revision,grid_revision;
} FPDinoCrossingOwner;

typedef struct {
    FPDinoCrossingOwner owner;
    FPDinoCrossingRoute route;
    FPDinoCrossingPhase phase;
} FPDinoCrossingTrip;

typedef struct {
    void *context;
    int (*ground)(void *,FPDinoCrossingOwner,const FPDinoGroundRoute *);
    int (*deck)(void *,FPDinoCrossingOwner,const FPDinosaurBankExit *,unsigned);
} FPDinoCrossingMovement;

static int dinosaur_crossing_same_owner(FPDinoCrossingOwner a,FPDinoCrossingOwner b){
    return a.actor&&a.task&&a.actor==b.actor&&a.task==b.task&&a.world==b.world&&
           a.bridge_revision==b.bridge_revision&&a.grid_revision==b.grid_revision;
}

/* Native motion consumes a four-float position and a separate region key.
   Resolve every key in the same navigation revision before feeding anything. */
typedef struct {
    _Alignas(16) float position[4];
    uint64_t key;
} FPDinoCrossingWaypoint;

typedef struct {
    FPDinoCrossingOwner owner;
    FPDinoCrossingWaypoint points[FP_DINO_BRIDGE_CROSSING_POINTS-1];
    unsigned count,cursor;
} FPDinoCrossingWaypoints;

typedef int (*FPDinoCrossingKey)(void *,FPDinoCrossingOwner,FPDinosaurBankExit,uint64_t *);
typedef int (*FPDinoCrossingFeed)(void *,FPDinoCrossingOwner,const float[4],uint64_t);

static int dinosaur_prepare_crossing_waypoints(FPDinoCrossingWaypoints *waypoints,
    FPDinoCrossingOwner owner,const FPDinoCrossingRoute *route,float position_w,
    FPDinoCrossingKey resolve,void *context){
    if(!waypoints||!owner.actor||!owner.task||!route||!resolve||!isfinite(position_w))return 0;
    FPDinoCrossingWaypoints next={.owner=owner,.count=FP_DINO_BRIDGE_CROSSING_POINTS-1};
    /* The entry bank is already reached. The last waypoint is the far bank. */
    for(unsigned i=0;i<next.count;i++){
        FPDinosaurBankExit point=route->deck[i+1];
        FPDinoCrossingWaypoint *waypoint=&next.points[i];
        if(!isfinite(point.x)||!isfinite(point.y)||!isfinite(point.z)||
           !resolve(context,owner,point,&waypoint->key)||waypoint->key==UINT64_MAX)return 0;
        waypoint->position[0]=point.x;
        waypoint->position[1]=point.y;
        waypoint->position[2]=point.z;
        waypoint->position[3]=position_w;
    }
    *waypoints=next;
    return 1;
}

#endif
