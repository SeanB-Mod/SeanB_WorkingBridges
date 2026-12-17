#ifndef FP_DINOSAUR_WATER_DETOUR_H
#define FP_DINOSAUR_WATER_DETOUR_H

#include <stdint.h>
#include "dinosaur_route_exit.h"

typedef enum {
    FP_DINO_DETOUR_IDLE,
    FP_DINO_DETOUR_PLAN,
    FP_DINO_DETOUR_WAIT_STOP,
    FP_DINO_DETOUR_TO_BANK,
    FP_DINO_DETOUR_TO_WATER,
    FP_DINO_DETOUR_RETRY,
    FP_DINO_DETOUR_DRINK
} FPDinoDetourPhase;

typedef struct {
    uint64_t claim;
    uint64_t bank_request,water_request;
    uint64_t stop_request;
    uint64_t bank_geometry;
    size_t bank_points;
    unsigned world,bridge_revision;
    unsigned span,end,bank_available,first_span;
    FPDinoDetourPhase phase;
    FPDinosaurBankExit water,bank,bank_origin;
    float retry_left;
} FPDinoWaterDetour;

typedef struct {
    FPDinosaurBankExit start;
    const void *records;
    size_t bytes,count;
} FPDinoPlannedLeg;

/* Both replies must belong to the current candidate and stock request.
   Coordinates can be identical after cancellation or a park reload. */
static int dinosaur_detour_expect(FPDinoWaterDetour *trip,uint64_t bank_request,
                                 uint64_t water_request){
    if(trip->phase!=FP_DINO_DETOUR_PLAN||!trip->bank_available||
       trip->bank_request||trip->water_request||
       !bank_request||!water_request||bank_request==water_request)return 0;
    trip->bank_request=bank_request;
    trip->water_request=water_request;
    return 1;
}

static int dinosaur_same_position(FPDinosaurBankExit actual,FPDinosaurBankExit target,float tolerance){
    return hypotf(actual.x-target.x,actual.z-target.z)<=tolerance&&
           fabsf(actual.y-target.y)<=tolerance;
}

static void dinosaur_detour_begin(FPDinoWaterDetour *trip,uint64_t claim,
                                 unsigned world,unsigned bridge_revision,FPDinosaurBankExit water){
    if(trip->claim==claim&&trip->world==world&&trip->bridge_revision==bridge_revision)
        return;
    *trip=(FPDinoWaterDetour){.claim=claim,.world=world,.bridge_revision=bridge_revision,
        .phase=claim?FP_DINO_DETOUR_PLAN:FP_DINO_DETOUR_IDLE,.water=water};
}

/* Enumerate independently of the current occupancy. The stock planner must
   prove that the selected bank is reachable over connected decks. */
static int dinosaur_detour_next_bank(FPDinoWaterDetour *trip,const FPSpan *decks,
                                   unsigned count,FPDinosaurGroundHeight ground,void *context){
    if(trip->phase!=FP_DINO_DETOUR_PLAN||!ground||!decks)return 0;
    trip->bank_available=0;
    trip->bank_request=trip->water_request=0;
    trip->bank_geometry=0;
    trip->bank_points=0;
    for(;trip->span<count;trip->span++,trip->end=0){
        FPDinosaurBankExit banks[2];
        /* Start on the occupied span. Wrap once to include adjoining
           decks. Prefer the available bank closer to the original goal. */
        unsigned index=(trip->first_span+trip->span)%count;
        unsigned available=dinosaur_bank_exits(&decks[index],ground,context,banks);
        if(available==2&&hypotf(banks[1].x-trip->water.x,banks[1].z-trip->water.z)<
                         hypotf(banks[0].x-trip->water.x,banks[0].z-trip->water.z)){
            FPDinosaurBankExit tmp=banks[0];banks[0]=banks[1];banks[1]=tmp;
        }
        while(trip->end<available){
            FPDinosaurBankExit candidate=banks[trip->end++];
            unsigned cover=0;
            for(;cover<count;cover++){
                float height;
                if(fp_span_height_with_padding(&decks[cover],candidate.x,candidate.z,
                    -1000000.f,0.f,&height)&&
                    fabsf(height-candidate.y)<=FP_DINOSAUR_SUPPORT_TOLERANCE)break;
            }
            if(cover<count)continue;
            trip->bank=candidate;
            trip->bank_available=1;
            return 1;
        }
    }
    trip->phase=FP_DINO_DETOUR_RETRY;
    trip->retry_left=2.f;
    return 0;
}

/* Only accept complete stock results for both legs. In particular a stock
   result reaching the bank after cutting across a cliff is still invalid. */
static int dinosaur_detour_accept(FPDinoWaterDetour *trip,const FPSpan *decks,unsigned count,
                                unsigned support,FPDinosaurBankExit origin,
                                uint64_t bank_request,FPDinoPlannedLeg to_bank,
                                uint64_t water_request,FPDinoPlannedLeg to_water,
                                FPDinosaurGroundHeight ground,void *context){
    if(trip->phase!=FP_DINO_DETOUR_PLAN||!trip->bank_available||
       !bank_request||bank_request!=trip->bank_request||
       !water_request||water_request!=trip->water_request||
       !dinosaur_same_position(to_bank.start,origin,.25f)||
       !dinosaur_same_position(to_water.start,trip->bank,.25f)||
       !dinosaur_route_reaches(to_bank.records,to_bank.bytes,to_bank.count,trip->bank,.25f)||
       !dinosaur_route_reaches(to_water.records,to_water.bytes,to_water.count,trip->water,.25f))
        return 0;
    FPDinosaurBankExit edge;
    if(dinosaur_route_exit_from(decks,count,support,origin,to_bank.records,to_bank.count,
        FP_DINOSAUR_WAYPOINT_BYTES,ground,context,&edge,NULL,NULL,NULL)!=FP_DINOSAUR_EXIT_BANK||
       !dinosaur_same_position(edge,trip->bank,.5f))
        return 0;
    trip->bank_origin=origin;
    trip->bank_geometry=dinosaur_route_geometry(to_bank.records,to_bank.bytes,to_bank.count);
    trip->bank_points=to_bank.count;
    trip->phase=FP_DINO_DETOUR_WAIT_STOP;
    return 1;
}

/* The stock stop is queued. Its submission alone cannot hand movement
   over to the bank route. Wait for the matching command to be consumed. */
static int dinosaur_detour_expect_stop(FPDinoWaterDetour *trip,uint64_t request){
    if(trip->phase!=FP_DINO_DETOUR_WAIT_STOP||trip->stop_request||!request)return 0;
    trip->stop_request=request;
    return 1;
}

static int dinosaur_detour_stop_consumed(FPDinoWaterDetour *trip,uint64_t claim,
                                        unsigned world,unsigned bridge_revision,uint64_t request){
    if(trip->claim!=claim||trip->world!=world||trip->bridge_revision!=bridge_revision||
       trip->phase!=FP_DINO_DETOUR_WAIT_STOP||!request||trip->stop_request!=request)
        return 0;
    trip->stop_request=0;
    trip->phase=FP_DINO_DETOUR_TO_BANK;
    return 1;
}

static int dinosaur_detour_arrived(FPDinoWaterDetour *trip,FPDinosaurBankExit position,int on_deck){
    if(on_deck)return 0;
    int at_bank=trip->phase==FP_DINO_DETOUR_TO_BANK;
    if(!at_bank&&trip->phase!=FP_DINO_DETOUR_TO_WATER)return 0;
    FPDinosaurBankExit target=at_bank?trip->bank:trip->water;
    if(!dinosaur_same_position(position,target,.5f))return 0;
    trip->phase=at_bank?FP_DINO_DETOUR_TO_WATER:FP_DINO_DETOUR_DRINK;
    return 1;
}

static void dinosaur_detour_route_failed(FPDinoWaterDetour *trip,int on_deck){
    if(trip->phase!=FP_DINO_DETOUR_WAIT_STOP&&trip->phase!=FP_DINO_DETOUR_TO_BANK&&
       trip->phase!=FP_DINO_DETOUR_TO_WATER)return;
    trip->bank_available=0;
    trip->bank_request=trip->water_request=0;
    trip->bank_geometry=0;
    trip->bank_points=0;
    trip->stop_request=0;
    trip->phase=on_deck?FP_DINO_DETOUR_PLAN:FP_DINO_DETOUR_RETRY;
    trip->retry_left=on_deck?0.f:2.f;
}

#endif
