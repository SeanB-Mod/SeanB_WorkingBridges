#ifndef FP_DINOSAUR_ROUTE_EXIT_H
#define FP_DINOSAUR_ROUTE_EXIT_H

#include <string.h>
#include <stdint.h>
#include "dinosaur_bank_exit.h"

enum { FP_DINOSAUR_WAYPOINT_BYTES = 32 };

typedef enum {
    FP_DINOSAUR_EXIT_UNVERIFIED,
    FP_DINOSAUR_EXIT_SUPPORTED,
    FP_DINOSAUR_EXIT_BANK,
    FP_DINOSAUR_EXIT_DROP
} FPDinosaurExitResult;

static FPDinosaurBankExit dinosaur_segment_point(FPDinosaurBankExit a,FPDinosaurBankExit b,float t){
    return (FPDinosaurBankExit){a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
}

#ifdef FP_DINO_REGION_DECK
#include "dino_region_deck.h"
#endif
/* Keep normal full-width deck contact. Only a verified internal seam
   can extend the route beyond a span, never a lone outer edge. */
static int dinosaur_route_surface(const FPSpan *spans,unsigned count,unsigned i,
                                   float x,float z,float *height){
    if(fp_span_height_with_padding(spans+i,x,z,-1000000.f,0,height))return 1;
#ifdef FP_DINO_REGION_DECK
    return dino_region_connected(spans,count,i,x,z,height);
#else
    (void)count;return 0;
#endif
}

/* Follow the forward edge of the supported deck along a planned route leg.
   Bisect to find where the leg leaves the supporting span or seam. */
static float dinosaur_span_route_exit(const FPSpan *spans,unsigned count,unsigned index,FPDinosaurBankExit start,
                                      FPDinosaurBankExit end,float lower,float *edge_height){
    FPDinosaurBankExit point=dinosaur_segment_point(start,end,lower);
    if(!dinosaur_route_surface(spans,count,index,point.x,point.z,edge_height))
        return -1.f;
    float height;
    if(dinosaur_route_surface(spans,count,index,end.x,end.z,&height)){
        *edge_height=height;
        return 1.f;
    }
    float upper=1.f;
    for(unsigned i=0;i<20;i++){
        float middle=(lower+upper)*.5f;
        point=dinosaur_segment_point(start,end,middle);
        if(dinosaur_route_surface(spans,count,index,point.x,point.z,&height)){
            *edge_height=height;
            lower=middle;
        }else upper=middle;
    }
    return lower;
}

/* Look past closely spaced route points so a short step onto a narrow shelf
   does not hide the drop immediately after it. */
static FPDinosaurExitResult dinosaur_route_landing(
    FPDinosaurBankExit edge,float edge_y,const unsigned char *waypoints,size_t points,
    size_t stride,FPDinosaurGroundHeight ground,void *context){
    float remaining=.5f;
    FPDinosaurBankExit from=edge;
    for(size_t i=0;i<points&&remaining>0.f;i++){
        FPDinosaurBankExit to;
        memcpy(&to,waypoints+i*stride,sizeof(to));
        float length=hypotf(to.x-from.x,to.z-from.z);
        if(!isfinite(length))return FP_DINOSAUR_EXIT_UNVERIFIED;
        if(length==0.f)continue;
        float distance=fminf(length,remaining),start_distance=fminf(distance,.02f);
        unsigned samples=1+(unsigned)ceilf((distance-start_distance)/.12f);
        for(unsigned sample=0;sample<samples;sample++){
            float offset=sample+1==samples?distance:start_distance+.12f*(float)sample;
            FPDinosaurBankExit landing=dinosaur_segment_point(from,to,offset/length);
            float height=ground(context,landing.x,landing.z);
            if(!isfinite(height))return FP_DINOSAUR_EXIT_UNVERIFIED;
            if(edge_y-height>.5f)return FP_DINOSAUR_EXIT_DROP;
        }
        from=to;
        remaining-=distance;
    }
    return remaining<.5f?FP_DINOSAUR_EXIT_BANK:FP_DINOSAUR_EXIT_UNVERIFIED;
}

/* Follow only spans that actually join the current deck at the crossing.
   Return at the first verified exit, before the controller starts the route. */
static FPDinosaurExitResult dinosaur_route_exit_from(
    const FPSpan *spans,unsigned span_count,unsigned source,FPDinosaurBankExit from,
    const unsigned char *waypoints,size_t points,size_t stride,FPDinosaurGroundHeight ground,
    void *context,FPDinosaurBankExit *first_exit,FPDinosaurBankExit *next_point,
    unsigned *exit_span,size_t *exit_index){
    if(!spans||source>=span_count||!ground)return FP_DINOSAUR_EXIT_UNVERIFIED;
    float start_y;
    if(!isfinite(from.x)||!isfinite(from.z)||
       !dinosaur_route_surface(spans,span_count,source,from.x,from.z,&start_y))
        return FP_DINOSAUR_EXIT_UNVERIFIED;
    for(size_t i=0;i<points;i++){
        FPDinosaurBankExit to;
        memcpy(&to,waypoints+i*stride,sizeof(to));
        float length=hypotf(to.x-from.x,to.z-from.z);
        if(!isfinite(length))return FP_DINOSAUR_EXIT_UNVERIFIED;
        float edge_y,progress=dinosaur_span_route_exit(spans,span_count,source,from,to,0,&edge_y);
        if(progress<0.f)return FP_DINOSAUR_EXIT_UNVERIFIED;
        unsigned handoffs=0;
        while(progress<1.f){
            if(handoffs++>=span_count)return FP_DINOSAUR_EXIT_UNVERIFIED;
            FPDinosaurBankExit edge=dinosaur_segment_point(from,to,progress);
            unsigned next=span_count;
            float next_exit=progress,next_y=edge_y;
            for(unsigned n=0;n<span_count;n++){
                float height;
                if(n==source||!fp_span_height_with_padding(&spans[n],edge.x,edge.z,-1000000.f,0,&height)||
                   fabsf(height-edge_y)>FP_DINOSAUR_SUPPORT_TOLERANCE)continue;
                float candidate_y;
                float candidate=dinosaur_span_route_exit(spans,span_count,n,from,to,progress,&candidate_y);
                if(candidate<=next_exit)continue;
                next=n;
                next_exit=candidate;
                next_y=candidate_y;
            }
            if(next<span_count){
                source=next;
                progress=next_exit;
                edge_y=next_y;
                continue;
            }

            if(first_exit)*first_exit=(FPDinosaurBankExit){edge.x,edge_y,edge.z};
            if(next_point)*next_point=to;
            if(exit_span)*exit_span=source;
            if(exit_index)*exit_index=i;
            return dinosaur_route_landing(edge,edge_y,waypoints+i*stride,points-i,
                                          stride,ground,context);
        }
        from=to;
    }
    return FP_DINOSAUR_EXIT_SUPPORTED;
}

/* In the route we give to the stock movement controller, the bank must finish
   the first leg. Only the second leg can finish at the claimed water goal. */
static int dinosaur_route_reaches(const void *records,size_t bytes,size_t count,
                                  FPDinosaurBankExit goal,float tolerance){
    if(!records||!count||count>bytes/FP_DINOSAUR_WAYPOINT_BYTES||
       !isfinite(tolerance)||tolerance<0.f)return 0;
    const unsigned char *rows=records;
    FPDinosaurBankExit last;
    memcpy(&last,rows+(count-1)*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(last));
    return hypotf(last.x-goal.x,last.z-goal.z)<=tolerance&&
           fabsf(last.y-goal.y)<=tolerance;
}

/* Retain the geometry certified by the terrain check without retaining the
   engine's waypoint storage. Ignore per-row metadata and require the same
   positions and order when the engine calculates the route again. */
static uint64_t dinosaur_route_geometry(const void *records,size_t bytes,size_t count){
    if(!records||!count||count>bytes/FP_DINOSAUR_WAYPOINT_BYTES)return 0;
    const unsigned char *rows=records;
    uint64_t hash=UINT64_C(14695981039346656037);
    for(size_t i=0;i<count;i++){
        const unsigned char *position=rows+i*FP_DINOSAUR_WAYPOINT_BYTES;
        for(size_t j=0;j<sizeof(FPDinosaurBankExit);j++){
            hash^=position[j];
            hash*=UINT64_C(1099511628211);
        }
    }
    return hash?hash:1;
}

#endif
