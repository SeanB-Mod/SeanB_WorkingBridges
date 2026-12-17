#ifndef FP_GUEST_CONTEXT_MATH_H
#define FP_GUEST_CONTEXT_MATH_H
/* Audited November caller: local vector XMM2,parent position XMM6,parent
   quaternion XMM11 at c314d5;root vector XMM6 at c315fe. Observation only. */
typedef struct {float local[4],parent[4],rotation[4];uintptr_t owner,row;} FPGuestContext;
static inline float fp_guest_context_y(const FPGuestContext*c,int parented){
 if(!parented)return c->parent[1];
 float x=c->rotation[0],y=c->rotation[1],z=c->rotation[2],w=c->rotation[3];
 float tx=2*(y*c->local[2]-z*c->local[1]);
 float tz=2*(x*c->local[1]-y*c->local[0]);
 float ty=2*(z*c->local[0]-x*c->local[2]);
 return c->local[1]+w*ty+z*tx-x*tz+c->parent[1];
}
static inline void fp_guest_context_xz(const FPGuestContext*c,int parented,float*x,float*z){
 *x=c->parent[0];*z=c->parent[2];
 if(!parented)return;
 float qx=c->rotation[0],qy=c->rotation[1],qz=c->rotation[2],qw=c->rotation[3];
 float tx=2*(qy*c->local[2]-qz*c->local[1]);
 float ty=2*(qz*c->local[0]-qx*c->local[2]);
 float tz=2*(qx*c->local[1]-qy*c->local[0]);
 *x+=c->local[0]+qw*tx+qy*tz-qz*ty;
 *z+=c->local[2]+qw*tz+qx*ty-qy*tx;
}
#endif
