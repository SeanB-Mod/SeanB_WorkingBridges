/* Numeric reachability only. No task acceptance without the same complete
   native-ground + physically approved-deck route used by driving. */
#ifndef FP_PREFLIGHT_ROUTE_H
#define FP_PREFLIGHT_ROUTE_H
#include "route_session.h"
typedef struct {FPSession session;FPHGround saved[FPH_GROUND_LIMIT];unsigned saved_count,goal,count;uint32_t goals[64],source;FPHIdentity identity;uint32_t revision;double ox,oz,step;unsigned nx,nz;FPHBridge bridges[FPH_BRIDGES];unsigned bridge_count;unsigned char eligible[FPH_NODES];} FPHPRoute;
static int fphp_cell_node(uint32_t cell,uint64_t id,const FPHPRoute*r,FPHNode*out){
 uint64_t tile=cell>>8;if(!r->nx||tile>=(uint64_t)r->nx*r->nz)return 0;unsigned local=cell&255;
 *out=(FPHNode){id,r->ox+((tile%r->nx)*16+(local&15)+.5)*r->step,0,r->oz+((tile/r->nx)*16+(local>>4)+.5)*r->step};return 1;
}
static int fphp_route_goal(FPHPRoute*r){
 FPHNode start,goal;if(r->goal>=r->count||!fphp_cell_node(r->source,1,r,&start)||!fphp_cell_node(r->goals[r->goal],2,r,&goal))return 0;
 if(!fps_begin(&r->session,r->identity,r->revision,start,goal,r->bridges,r->bridge_count,r->ox,r->oz,r->step,r->nx,r->nz))return 0;
 for(unsigned i=0;i<r->session.node_count;i++)r->session.ground_eligible[i]=i<2?1:r->eligible[i];
 for(unsigned i=0;i<r->saved_count;i++)r->session.ground[r->session.ground_count++]=r->saved[i];return 1;
}
static int fphp_route_begin(FPHPRoute*r,FPHIdentity id,unsigned revision,uint32_t source,const uint32_t*goals,unsigned count,const FPHBridge*b,unsigned bridges,const unsigned char*eligible,double ox,double oz,double step,unsigned nx,unsigned nz){
 if(!count||count>64||bridges>FPH_BRIDGES)return 0;r->identity=id;r->revision=revision;r->source=source;r->count=count;r->goal=r->saved_count=0;r->ox=ox;r->oz=oz;r->step=step;r->nx=nx;r->nz=nz;r->bridge_count=bridges;
 memcpy(r->goals,goals,count*4);memcpy(r->bridges,b,bridges*sizeof(*b));memcpy(r->eligible,eligible,FPH_NODES);return fphp_route_goal(r);
}
static unsigned fphp_route_tick(FPHPRoute*r,FPGAPI api,void*grid,FPHIdentity current,unsigned revision,unsigned budget){
 unsigned status=fps_tick(&r->session,api,grid,current,revision,1.2,.35,budget);
 if(status!=FPH_NO_ROUTE)return status;
 if(++r->goal==r->count)return FPH_NO_ROUTE;
 r->saved_count=0;for(unsigned i=0;i<r->session.ground_count;i++){FPHGround*p=&r->session.ground[i];if(p->from!=2&&p->to!=2)r->saved[r->saved_count++]=*p;}
 fps_cancel(&r->session);if(!fphp_route_goal(r))return FPH_INVALID;return FPH_WAIT_PROOFS;
}
#endif
