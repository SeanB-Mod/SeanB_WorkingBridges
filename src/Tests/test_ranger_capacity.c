#include "../Vehicle/hybrid_route_plan.h"
#include <assert.h>
#include <stdio.h>
static FPHWork work;
static FPHBridge b[FPH_BRIDGES];
static FPHPlan plan;
int main(void){
 FPHIdentity id={1,2,3,4,5,6,7};
 for(unsigned n=1;n<=FPH_BRIDGES;n++){
  for(unsigned i=0;i<n;i++)b[i]=(FPHBridge){100+i,{3+i,i*4,0,0},{4+i,i*4+4,0,0},2,FPH_APPROVED,3,id};
  FPHGround g[3]={{1,3,id,FPH_APPROVED,FPH_STOCK_GROUND,1,10},{3+n,2,id,FPH_APPROVED,FPH_STOCK_GROUND,1,11},{1,2,id,FPH_BLOCKED,FPH_STOCK_GROUND,0,0}};
  FPHRequest r={id,{1,-1,0,0},{2,n*4+1,0,0},1.2,.35,n,3,b,g};
  assert(fph_solve(&r,&work,&plan)==FPH_ROUTE && plan.count==n+2);
  assert(plan.leg[0].native_request==10&&plan.leg[n+1].native_request==11);
  for(unsigned i=0;i<n;i++)assert(plan.leg[1+i].bridge==100+i);
  b[n-1].state=FPH_BLOCKED;assert(fph_solve(&r,&work,&plan)!=FPH_ROUTE);
  b[n-1].state=FPH_APPROVED;g[2]=g[1];assert(fph_solve(&r,&work,&plan)==FPH_INVALID);
  r.ground_count=FPH_GROUND_LIMIT+1;assert(fph_solve(&r,&work,&plan)==FPH_INVALID);
 }
 puts("PASS 1-512 bridge chains, extra split edge, blocked span, duplicate and excess results");
}
