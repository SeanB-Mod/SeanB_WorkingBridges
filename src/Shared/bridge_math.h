#ifndef FP_BRIDGE_MATH_H
#define FP_BRIDGE_MATH_H
#include <math.h>
#include "span_limits.h"
typedef struct { float ax,ay,az,bx,by,bz,half_width; } FPSpan;
#define FP_GUEST_EDGE_ALLOWANCE 0.75f
/* Allow small pose variation at deck level, never a lift from a lower route. */
#define FP_DINOSAUR_SUPPORT_TOLERANCE 0.20f
/* Rounded XZ footprint for height support. Native route ownership and the
   caller select the appropriate span when decks overlap. */
static int fp_span_height_with_padding(const FPSpan *s,float x,float z,float ground,float padding,float *height) {
    float dx=s->bx-s->ax,dz=s->bz-s->az,l2=dx*dx+dz*dz;
    if (!isfinite(l2)||l2<0.25f||!isfinite(x)||!isfinite(z)||
        !isfinite(ground)||!isfinite(s->ay)||!isfinite(s->by)||
        !isfinite(s->half_width)||s->half_width<=0||s->half_width>20) return 0;
    float t=((x-s->ax)*dx+(z-s->az)*dz)/l2;
    /* Clamping makes circular end caps, closing gaps between adjoining spans. */
    if(t<0)t=0;else if(t>1)t=1;
    float ex=x-(s->ax+t*dx),ez=z-(s->az+t*dz);
    float radius=s->half_width+padding;
    if(ex*ex+ez*ez>radius*radius) return 0;
    float y=s->ay+t*(s->by-s->ay);
    if(!isfinite(y)||y<=ground+0.02f) return 0;
    *height=y;
    return 1;
}
static int fp_span_height(const FPSpan *s,float x,float z,float ground,float *height) {
    return fp_span_height_with_padding(s,x,z,ground,FP_GUEST_EDGE_ALLOWANCE,height);
}
/* Guest route clearance is separate from physical/height support. Keep the
   .75m support allowance intact for vehicles, water and edge recovery. */
#define FP_GUEST_WALK_INSET 0.35f
/* Keep a short sideways reaction on the source deck. Endpoints are left
   to the normal route handoff, including intentional departures. */
static inline int fp_guest_reaction_edge(const FPSpan *span,const float *source,
                                         float *target){
    float source_deck;
    if(!fp_span_height(span,source[0],source[2],-1000000.f,&source_deck)||
       fabsf(source[1]-source_deck)>=.25f)return 0;
    float dx=span->bx-span->ax,dz=span->bz-span->az;
    float length=hypotf(dx,dz);
    dx/=length;
    dz/=length;
    float along=(target[0]-span->ax)*dx+(target[2]-span->az)*dz;
    float lateral=-(target[0]-span->ax)*dz+(target[2]-span->az)*dx;
    float width=span->half_width;
    float move=hypotf(target[0]-source[0],target[2]-source[2]);
    if(!isfinite(move)||move>5.f||along<.35f||along>length-.35f||
       fabsf(lateral)<=width||fabsf(lateral)>width+3.f)return 0;
    float deck=span->ay+(along/length)*(span->by-span->ay);
    if(!isfinite(target[1])||deck-target[1]<.35f)return 0;
    lateral=copysignf(fmaxf(0.f,width-FP_GUEST_WALK_INSET),lateral);
    target[0]=span->ax+along*dx-lateral*dz;
    target[1]=deck;
    target[2]=span->az+along*dz+lateral*dx;
    return 1;
}

/* Support normal of a linear deck, with no terrain sampling.  A horizontal
   deck returns (0,1,0), while a sloping deck uses the gradient of its
   interpolated height.  Clamped end caps retain the same plane normal. */
static inline int fp_span_surface(const FPSpan *s,float x,float z,float *height,float normal[3]){
    if(!fp_span_height(s,x,z,-1000000.f,height))return 0;
    float dx=s->bx-s->ax,dz=s->bz-s->az,dy=s->by-s->ay;
    float l2=dx*dx+dz*dz;
    if(!isfinite(dy)||!isfinite(l2)||l2<.25f)return 0;
    float gx=-dy*dx/l2,gz=-dy*dz/l2;
    float magnitude=sqrtf(gx*gx+1.f+gz*gz);
    if(!isfinite(magnitude)||magnitude<=0.f)return 0;
    normal[0]=gx/magnitude;normal[1]=1.f/magnitude;normal[2]=gz/magnitude;
    return 1;
}
#endif
