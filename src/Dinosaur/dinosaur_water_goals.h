#ifndef FP_DINOSAUR_WATER_GOALS_H
#define FP_DINOSAUR_WATER_GOALS_H

#include <stddef.h>
#include <stdint.h>
#include "../Shared/bridge_math.h"

typedef int (*FPWaterGoalPosition)(void *context,uint64_t goal,float position[3]);

/* Only filter a dinosaur already on a deck. Check every registered span
   because the nearest water point can sit beneath a neighbouring bridge. */
typedef struct {size_t count;uint64_t *ids;size_t capacity;} FPWaterGoalList;

/* Read the stock results only after a Water query has completed. */
static FPWaterGoalList *dinosaur_water_results(const void *node,const void *frame,
                                              unsigned char status){
    if(!node||!frame||status!=1)return NULL;
    const char *action=node;
    const char *data=*(const char *const *)frame;
    if(!data)return NULL;
    const unsigned char *type;
    if(*(const void *const *)(action+0x38))
        type=(const unsigned char *)data+*(const unsigned *)(action+0x40);
    else
        type=*(const unsigned char *const *)(action+0x28);
    if(!type||*type!=9)return NULL;
    FPWaterGoalList *result=(FPWaterGoalList *)(data+*(const unsigned *)(action+0x20));
    return result->ids&&result->count<=result->capacity?result:NULL;
}

/* Claim-Goal-Point saves the claimed point at the start of its frame state.
   The stock child starts only after that state has been populated. */
static uint64_t dinosaur_claimed_water(const void *claim,const void *frame,
                                      const FPWaterGoalList *water){
    if(!claim||!frame||!water||!water->ids||water->count>water->capacity)return 0;
    const char *data=*(const char *const *)frame;
    unsigned offset=*(const unsigned *)((const char *)claim+0x18);
    if(!data||offset==UINT32_MAX)return 0;
    uint64_t id=*(const uint64_t *)(data+offset);
    if(!id)return 0;
    for(size_t i=0;i<water->count;i++)
        if(water->ids[i]==id)return id;
    return 0;
}

static size_t dinosaur_filter_water_goals(const FPSpan *decks,unsigned deck_count,
                                          uint64_t *candidates,size_t count,
                                          FPWaterGoalPosition position,void *context){
    size_t remaining=0;
    for(size_t i=0;i<count;i++){
        float goal[3];
        int below_deck=0;
        if(position(context,candidates[i],goal)&&isfinite(goal[1])){
            for(unsigned n=0;n<deck_count;n++){
                float height;
                if(fp_span_height_with_padding(&decks[n],goal[0],goal[2],-1000000.f,0,&height)&&
                   height>goal[1]){
                    below_deck=1;
                    break;
                }
            }
        }
        if(!below_deck)candidates[remaining++]=candidates[i];
    }
    return remaining;
}
/* Get-Nearby-Goals returns 1 only when the result list is ready. Type 9 is
   Water in MovementTargetType. Other types and pending results stay native. */
static unsigned char dinosaur_filter_water_query(const FPSpan *decks,unsigned deck_count,const void *node,
                                                  const void *frame,unsigned char status,
                                                  FPWaterGoalPosition position,void *context,size_t *removed){
    *removed=0;
    if(!decks||!deck_count)return status;
    FPWaterGoalList *result=dinosaur_water_results(node,frame,status);
    if(!result)return status;
    size_t before=result->count;
    result->count=dinosaur_filter_water_goals(decks,deck_count,result->ids,before,position,context);
    *removed=before-result->count;
    return result->count?1:2;
}
#endif
