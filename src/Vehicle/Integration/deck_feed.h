/* Private deck input adapter. These tokens are private progress identifiers,
   never retained flow-field keys. They may be used ONLY after native status5
   acknowledges cancellation/removal of that UID's original path feeder.
   No trajectory-buffer edits, distance resets, pose/body writes or per-frame
   curve replacement. Native input APIs own construction and allocation. */
#ifndef FP_DECK_FEED_H
#define FP_DECK_FEED_H
#include "native_route_abi.h"
#include "../hybrid_route_plan.h"
typedef struct {
 FPHIdentity identity;uint64_t command,stop_acknowledged;
 FPHNode a,b;double half_width,radius,margin;
 double body[3],curve_origin[3];unsigned deck_proof_current;
 FPHNode core_a,core_b;unsigned banks; /* optional validated bank connectors */
 unsigned position_end; /* intermediate portal: stock position waypoint, no parking heading */
 unsigned bank_prefix_ground; /* stock-supported existing ground prefix */
} FPDRequest;
typedef struct {
 void *context;
 int (*current)(void*,FPHIdentity,uint64_t);
 int (*begin)(void*,FPHIdentity,uint64_t); /* validates native owner/UID/node */
 int (*point)(void*,const float[4],uint64_t); /* native100D70 fifth argument */
 int (*terminal)(void*,const FPNativePose32*,uint64_t);
 void (*abort)(void*); /* native pending-input clear, not a body teleport */
} FPDAPI;
enum {FPD_INVALID,FPD_WAIT_ALIGNMENT,FPD_SUBMITTED,FPD_ABORTED};
static unsigned fpd_submit(const FPDRequest*r,FPDAPI api){
 if(!r||!api.current||!api.begin||!api.point||!api.terminal||!api.abort||!r->command||r->stop_acknowledged+1!=r->command||!r->stop_acknowledged||!r->deck_proof_current||!fph_node_valid(r->a)||!fph_node_valid(r->b)||!isfinite(r->radius)||r->radius<=0||!isfinite(r->margin)||r->margin<0||!isfinite(r->half_width)||r->half_width<r->radius+r->margin)return FPD_INVALID;
 double dx=r->b.x-r->a.x,dy=r->b.y-r->a.y,dz=r->b.z-r->a.z,length=hypot(dx,dz);
 if(!isfinite(length)||length<.5||length>2048||fabs(dy)>length)return FPD_INVALID;
 for(unsigned k=0;k<3;k++)if(!isfinite(r->body[k])||!isfinite(r->curve_origin[k]))return FPD_INVALID;
 double ux=dx/length,uz=dz/length,bx=r->body[0]-r->a.x,bz=r->body[2]-r->a.z;
 double along=bx*ux+bz*uz,side=-bx*uz+bz*ux,usable=r->half_width-r->radius-r->margin;
 unsigned prefix=r->bank_prefix_ground&&along<=.5&&along>=-8&&hypot(bx,bz)<=8&&hypot(r->curve_origin[0]-r->a.x,r->curve_origin[2]-r->a.z)<=.3;
 if(!prefix&&(fabs(side)>usable||along<-.5||along>2.5))return FPD_WAIT_ALIGNMENT;
 double support=r->a.y+fmax(0,along)/length*dy;
 if(!prefix&&(r->body[1]<support-.25||r->body[1]>support+3))return FPD_WAIT_ALIGNMENT;
 /* A stale trajectory origin must never create a long connector from the
    station or a previous target. Y may be planar in stock locomotion. */
 if(hypot(r->curve_origin[0]-r->body[0],r->curve_origin[2]-r->body[2])>(prefix?8:2))return FPD_WAIT_ALIGNMENT;
 if(!api.current(api.context,r->identity,r->command)||!api.begin(api.context,r->identity,r->command))return FPD_INVALID;
 FPHNode path[4]={r->a,r->b};unsigned nodes=2;
 if(r->banks){
  if(!fph_node_valid(r->core_a)||!fph_node_valid(r->core_b)){api.abort(api.context);return FPD_ABORTED;}
  if(hypot(r->core_a.x-r->a.x,r->core_a.z-r->a.z)>4||hypot(r->core_b.x-r->b.x,r->core_b.z-r->b.z)>4){api.abort(api.context);return FPD_ABORTED;}
  path[1]=r->core_a;path[2]=r->core_b;path[3]=r->b;nodes=4;
 }
 uint64_t token=0;double yaw=atan2(dx,dz),total=0;
 for(unsigned segment=1;segment<nodes;segment++){
  FPHNode a=path[segment-1],b=path[segment];double sx=b.x-a.x,sy=b.y-a.y,sz=b.z-a.z,span=hypot(sx,sz);total+=span;
  if(!isfinite(span)||!isfinite(total)||total>2054||fabs(sy)>span+.001){api.abort(api.context);return FPD_ABORTED;}
  if(span<.001)continue;
  /* Bank connectors must stay in this bridge's projected corridor. They
     cannot be arbitrary extra waypoints through a crossing or across air. */
  double a_side=-(a.x-r->a.x)*uz+(a.z-r->a.z)*ux,b_side=-(b.x-r->a.x)*uz+(b.z-r->a.z)*ux;
  double along_a=(a.x-r->a.x)*ux+(a.z-r->a.z)*uz,along_b=(b.x-r->a.x)*ux+(b.z-r->a.z)*uz;
  if(fabs(a_side)>.02||fabs(b_side)>.02||along_a<-.001||along_b>length+.001||along_b<along_a){api.abort(api.context);return FPD_ABORTED;}
  unsigned count=(unsigned)ceil(span/3.0);yaw=atan2(sx,sz);
  for(unsigned i=1;i<=count;i++){
   if(segment==nodes-1&&i==count)break;
   double t=(double)i/count;float p[4]={(float)(a.x+sx*t),(float)(a.y+sy*t),(float)(a.z+sz*t),0};
   if(++token>700||!api.current(api.context,r->identity,r->command)||!api.point(api.context,p,token)){api.abort(api.context);return FPD_ABORTED;}
  }
 }
 FPNativePose32 end={0};end.q[1]=(float)sin(yaw*.5);end.q[3]=(float)cos(yaw*.5);end.p[0]=(float)r->b.x;end.p[1]=(float)r->b.y;end.p[2]=(float)r->b.z;
 if(++token>701||!api.current(api.context,r->identity,r->command)){api.abort(api.context);return FPD_ABORTED;}
 int accepted=r->position_end?api.point(api.context,end.p,token):api.terminal(api.context,&end,token);
 if(!accepted){api.abort(api.context);return FPD_ABORTED;}
 return FPD_SUBMITTED;
}
#endif
