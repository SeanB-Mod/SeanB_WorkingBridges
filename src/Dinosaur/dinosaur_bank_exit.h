#ifndef FP_DINOSAUR_BANK_EXIT_H
#define FP_DINOSAUR_BANK_EXIT_H

#include "../Shared/bridge_math.h"

typedef float (*FPDinosaurGroundHeight)(void *context,float x,float z);
typedef struct {float x,y,z;} FPDinosaurBankExit;

/* Find the dry continuation at a specific end, preserving bank identity
   when just one end is usable. */
static int dinosaur_bank_at_end(const FPSpan *deck,unsigned end,FPDinosaurGroundHeight ground,
                                void *context,FPDinosaurBankExit *bank){
    float dx=deck->bx-deck->ax,dz=deck->bz-deck->az;
    float length=hypotf(dx,dz);
    if(end>1||!ground||!isfinite(length)||length<.5f||!isfinite(deck->half_width)||
       deck->half_width<=0.f||deck->half_width>20.f)return 0;
    float tip_x=end?deck->bx:deck->ax,tip_z=end?deck->bz:deck->az,deck_y=end?deck->by:deck->ay;
    if(!isfinite(deck_y))return 0;
    float side=(end?1.f:-1.f)/length;
    dx*=side;
    dz*=side;
    float x=tip_x+dx*(deck->half_width+.25f),z=tip_z+dz*(deck->half_width+.25f);
    float near_y=ground(context,x,z),far_y=ground(context,x+dx*.5f,z+dz*.5f);
    if(!isfinite(near_y)||!isfinite(far_y)||fabsf(deck_y-near_y)>.5f||
       fabsf(deck_y-far_y)>.5f)return 0;
    *bank=(FPDinosaurBankExit){x,near_y,z};
    return 1;
}

/* Enumerate independently for tasks that may use either dry bank. */
static unsigned dinosaur_bank_exits(const FPSpan *deck,FPDinosaurGroundHeight ground,void *context,
                                    FPDinosaurBankExit exits[2]){
    unsigned count=0;
    for(unsigned end=0;end<2;end++)
        count+=dinosaur_bank_at_end(deck,end,ground,context,&exits[count]);
    return count;
}

#endif
