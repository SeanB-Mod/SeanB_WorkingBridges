#ifndef FP_DINOSAUR_ORIENTATION_H
#define FP_DINOSAUR_ORIENTATION_H
#include <math.h>
/* Converts the known-good FP164 yaw-only correction into an actual deck-normal
   correction.  Keep the movement heading while tilting the UP axis to the
   span plane.  The parent/local reconstruction uses the existing convention. */
static void rotate_dinosaur_delta(const float *q,const float *v,float *out,int inverse){
    float x=q[0],y=q[1],z=q[2],w=q[3];
    if(inverse){x=-x;y=-y;z=-z;}
    float tx=2*(y*v[2]-z*v[1]),ty=2*(z*v[0]-x*v[2]),tz=2*(x*v[1]-y*v[0]);
    out[0]=v[0]+w*tx+y*tz-z*ty;
    out[1]=v[1]+w*ty+z*tx-x*tz;
    out[2]=v[2]+w*tz+x*ty-y*tx;
}
static void dinosaur_quaternion_product(const float *a,const float *b,float *out){
    out[0]=a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1];
    out[1]=a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0];
    out[2]=a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3];
    out[3]=a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2];
}
static int bridge_dinosaur_rotation_normal(const float *world,const float *local,
                                          const float *normal,float *corrected){
    if(!isfinite(normal[0])||!isfinite(normal[1])||!isfinite(normal[2])||normal[1]<=0.f)return 0;
    float forward[3]={0,0,1},heading[3];
    rotate_dinosaur_delta(world,forward,heading,0);
    if(!isfinite(heading[0]) || !isfinite(heading[2]) ||
       heading[0]*heading[0]+heading[2]*heading[2]<.0001f)return 0;
    float half_yaw=.5f*atan2f(heading[0],heading[2]);
    float yaw[4]={0,sinf(half_yaw),0,cosf(half_yaw)};
    /* Minimal rotation from world up to a shallow/sloped bridge normal. */
    float tilt[4]={normal[2],0,-normal[0],1.f+normal[1]};
    float len=sqrtf(tilt[0]*tilt[0]+tilt[2]*tilt[2]+tilt[3]*tilt[3]);
    if(!isfinite(len)||len<.0001f)return 0;
    for(unsigned i=0;i<4;i++)tilt[i]/=len;
    float desired[4],inverse_world[4]={-world[0],-world[1],-world[2],world[3]},inverse_parent[4];
    dinosaur_quaternion_product(tilt,yaw,desired);
    dinosaur_quaternion_product(local,inverse_world,inverse_parent);
    dinosaur_quaternion_product(inverse_parent,desired,corrected);
    float norm=0,dot=0;
    for(unsigned i=0;i<4;i++){norm+=corrected[i]*corrected[i];dot+=world[i]*desired[i];}
    if(!isfinite(norm) || norm<.0001f || fabsf(dot)>.999999f)return 0;
    norm=sqrtf(norm);
    for(unsigned i=0;i<4;i++)corrected[i]/=norm;
    return 1;
}
#endif
