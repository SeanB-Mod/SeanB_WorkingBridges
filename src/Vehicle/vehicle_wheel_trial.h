/* The native suspension query includes props only for eligible vehicle
   records. Deck colliders are props. Preserve the native control flags
   and use the result of the actual query. */
typedef unsigned char (*FPWheelQuery)(void *,uint32_t,const float *,const float *,const float *,uint32_t,float *,float *,float *,uint32_t *,void *);
static FPWheelQuery original_wheel_query;
static int wheel_bridge_scope(const float *origin,const float *direction,FPVehicleFootprint *out){
    if(!origin||!direction||!isfinite(origin[0])||!isfinite(origin[1])||!isfinite(origin[2])||
       !isfinite(direction[0])||!isfinite(direction[1])||!isfinite(direction[2])||direction[1]>=-.25f)return 0;
    const FPSpanSnapshot *s=cached_spans();
    for(unsigned i=0;i<s->count;i++){
        const FPSpan *p=&s->spans[i];
        /* Only the three registered bridge widths have matching native props.
           Styles and vehicle models share this width-based contract. */
        if(!isfinite(p->half_width)||!(fabsf(p->half_width-2.f)<.01f||
           fabsf(p->half_width-3.f)<.01f||fabsf(p->half_width-4.f)<.01f))continue;
        float radius=p->half_width+FP_GUEST_EDGE_ALLOWANCE;
        const FPSpanBounds *b=&s->bounds[i];
        if(origin[0]<b->minx||origin[0]>b->maxx||origin[2]<b->minz||origin[2]>b->maxz)continue;
        float dx=p->bx-p->ax,dz=p->bz-p->az,l2=dx*dx+dz*dz;
        if(!isfinite(l2)||l2<.25f)continue;
        float t=fminf(1.f,fmaxf(0.f,((origin[0]-p->ax)*dx+(origin[2]-p->az)*dz)/l2));
        float ex=origin[0]-p->ax-t*dx,ez=origin[2]-p->az-t*dz,d2=ex*ex+ez*ez;
        float deck=p->ay+t*(p->by-p->ay);
        if(!isfinite(deck)||d2>radius*radius||origin[1]<deck-.25f||origin[1]>deck+3.f)continue;
        *out=(FPVehicleFootprint){i,sqrtf(d2),deck,radius-sqrtf(d2)};return 1;
    }
    return 0;
}
#include "wheel_contact_capture.h"
static unsigned char bridge_wheel_query(void *manager,uint32_t key,const float *origin,const float *direction,const float *length,uint32_t mask,float *distance,float *normal,float *position,uint32_t *surface,void *body){
    FPVehicleFootprint footprint={0};int scoped=wheel_bridge_scope(origin,direction,&footprint);
    uint32_t extra=0,effective=mask;
    /* Manager is borrowed from this exact native call; no retained game pointer,
       scans or VirtualQuery calls. It reads394 immediately before the call. */
    if(scoped&&manager){memcpy(&extra,(const unsigned char*)manager+0x394,4);effective|=extra;}
    unsigned char hit=original_wheel_query(manager,key,origin,direction,length,effective,distance,normal,position,surface,body);
    wheel_capture_note((unsigned)scoped,footprint,origin,hit,position,distance,mask,effective,direction,length,normal,surface);
    wheel_prop_probe(manager,key,origin,(unsigned)scoped,footprint,hit,position);
    return hit;
}
