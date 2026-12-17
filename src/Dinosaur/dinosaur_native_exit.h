#ifndef FP_DINO_NATIVE_EXIT_H
#define FP_DINO_NATIVE_EXIT_H
#include "dinosaur_route_exit.h"

/* A bank is only a destination for the normal pathfinder. A dry point across
   a gap is insufficient. Follow the connected surface to its first boundary,
   then sample the entire remaining walk out onto dry ground. */
static int dino_exit_on_span(const FPSpan *s,unsigned count,FPDinosaurBankExit p){
    float y;
    for(unsigned i=0;i<count;i++)
        if(fp_span_height_with_padding(s+i,p.x,p.z,-1000000.f,0,&y))return 1;
    return 0;
}
static int dino_choose_native_bank(const FPSpan *s,unsigned count,unsigned source,
        FPDinosaurBankExit origin,FPDinosaurBankExit goal,FPDinosaurGroundHeight dry,
        void *context,const FPDinosaurBankExit *avoid,FPDinosaurBankExit *bank){
    if(source>=count||!dry||dino_exit_on_span(s,count,goal))return 0;
    float best=INFINITY;
    unsigned tested=0;
    int best_rank=2;
    for(unsigned j=0;j<count&&tested<24;j++){
        unsigned i=(source+j)%count;
        float dx=s[i].bx-s[i].ax,dz=s[i].bz-s[i].az,len=hypotf(dx,dz),w=s[i].half_width;
        if(!(len>=.5f&&isfinite(len)&&w>0&&w<=20))continue;
        dx/=len;dz/=len;
        for(unsigned end=0;end<2&&tested<24;end++){
            float x=end?s[i].bx:s[i].ax,z=end?s[i].bz:s[i].az,y=end?s[i].by:s[i].ay;
            if(!isfinite(y)||!(hypotf(x-origin.x,z-origin.z)<=150.f))continue;
            for(int lane=0;lane<3&&tested<24;lane++){
                float side=lane==0?0:(lane==1?.55f:-.55f)*w;
                float out=(end?1:-1)*(sqrtf(w*w-side*side)+1.25f);
                FPDinosaurBankExit b={x+dx*out-dz*side,y,z+dz*out+dx*side},edge;
                float score=hypotf(b.x-origin.x,b.z-origin.z)+hypotf(b.x-goal.x,b.z-goal.z);
                /* A second lane at the blocked end often returns the same
                   unsafe native route. Prefer the other direction on retry,
                   keeping same-end lanes only as a fallback. */
                int rank=avoid&&((b.x-origin.x)*(avoid->x-origin.x)+
                                 (b.z-origin.z)*(avoid->z-origin.z)>=0.f);
                if(!isfinite(score)||rank>best_rank||(rank==best_rank&&score>=best)||
                   (avoid&&hypotf(b.x-avoid->x,b.z-avoid->z)<1.f)||
                   dino_exit_on_span(s,count,b))continue;
                tested++;
                b.y=dry(context,b.x,b.z);
                if(!isfinite(b.y)||fabsf(y-b.y)>.5f)continue;
                if(dinosaur_route_exit_from(s,count,source,origin,(const unsigned char *)&b,
                    1,sizeof(b),dry,context,&edge,NULL,NULL,NULL)!=FP_DINOSAUR_EXIT_BANK)continue;
                float walk=hypotf(edge.x-b.x,edge.z-b.z);
                if(!(walk>0&&walk<=2.5f))continue;
                int ok=1;
                for(float d=.02f;d<walk;d+=.1f){
                    FPDinosaurBankExit p=dinosaur_segment_point(edge,b,d/walk);
                    float h=dry(context,p.x,p.z);
                    if(!isfinite(h)||fabsf(h-edge.y)>.5f){ok=0;break;}
                }
                if(ok){best_rank=rank;best=score;*bank=b;}
            }
        }
    }
    return isfinite(best);
}
#endif
