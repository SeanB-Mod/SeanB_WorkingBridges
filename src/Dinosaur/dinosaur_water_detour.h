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

static int dinosaur_same_position(FPDinosaurBankExit actual,FPDinosaurBankExit target,float tolerance){
    return hypotf(actual.x-target.x,actual.z-target.z)<=tolerance&&
           fabsf(actual.y-target.y)<=tolerance;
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
