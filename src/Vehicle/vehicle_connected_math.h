/* Connected native path graph -> ordered vehicle waypoints. Numeric work only.
   Edge IDs/endpoints supply topology; XZ overlap never supplies a graph join. */
#define FP_VP_POINTS 8192u
typedef struct {float x,z,y;unsigned bridge;} FPVPPoint;
typedef struct {unsigned count,bridges,edges,samples;FPVPPoint point[FP_VP_POINTS];unsigned trace[FP_BANK_NODES];} FPVPPlan;
typedef struct {unsigned edge;float at,total,x,z;} FPVPAnchor;
typedef float (*FPVPHeight)(float,float,void*);
typedef int (*FPVPAllowed)(float,float,void*);
static int vp_bridge(const FPBankGraph*g,unsigned edge){
 const FPBankEdge*e=&g->edge[edge];uint64_t a=g->node[e->a].id,b=g->node[e->b].id;
 for(unsigned i=0;i<g->bridges;i++)if((g->bridge[i].a==a&&g->bridge[i].b==b)||(g->bridge[i].a==b&&g->bridge[i].b==a))return(int)i;
 return -1;
}
static int vp_anchor_bands(const FPBankGraph*g,const float*p,float band,float bank_band,float bank_lower,FPVPHeight height,void*ctx,FPVPAnchor*out){
 float best=1600.f;int found=0,ambiguous=0;uint64_t common=0;
 for(unsigned i=0;i<g->edges;i++){
  const FPBankCurve*c=&g->curve[i];if(c->count<2)continue;
  float total,lateral,at=bank_transit_project(c,p[0],p[2],&total,&lateral);if(!isfinite(lateral)||total<.001f||lateral*lateral>best+.01f)continue;
  float x,z;bank_transit_point(c,at,&x,&z);int bi=vp_bridge(g,i);float y;
  if(bi>=0){const FPSpan*s=&g->bridge[bi].span;float dx=s->bx-s->ax,dz=s->bz-s->az,l=dx*dx+dz*dz;if(l<.25f)continue;float t=fmaxf(0,fminf(1,((x-s->ax)*dx+(z-s->az)*dz)/l));y=s->ay+t*(s->by-s->ay);}
  else y=height(x,z,ctx);
  if(!isfinite(y)||p[1]-y<(bi>=0?-.25f:bank_lower)||p[1]-y>(bi>=0?band:bank_band))continue;
  const FPBankEdge*e=&g->edge[i];uint64_t junction=at<.05f?g->node[e->a].id:total-at<.05f?g->node[e->b].id:0;float d=lateral*lateral;
  if(d<best){if(found&&sqrtf(best)-lateral<.05f)ambiguous=!junction||junction!=common;else ambiguous=0;best=d;*out=(FPVPAnchor){i,at,total,x,z};found=1;common=junction;}
  else if(found&&lateral-sqrtf(best)<.05f&&(!junction||junction!=common))ambiguous=1;
 }
 return found&&!ambiguous&&isfinite(g->widths[out->edge])&&g->widths[out->edge]>=2&&g->widths[out->edge]<=40;
}
/* Legacy/start callers retain their original height bands. Ordinary goal
   attachments use the existing bank connector's one-metre floor tolerance;
   the complete connector still must pass source and cliff checks afterwards. */
static int vp_anchor(const FPBankGraph*g,const float*p,float band,FPVPHeight height,void*ctx,FPVPAnchor*out){return vp_anchor_bands(g,p,band,band,-.25f,height,ctx,out);}
static int vp_goal_anchor(const FPBankGraph*g,const float*p,FPVPHeight height,void*ctx,FPVPAnchor*out){return vp_anchor_bands(g,p,.25f,1.f,-1.f,height,ctx,out);}
static int vp_add(FPVPPlan*p,FPVPPoint q){
 if(!isfinite(q.x)||!isfinite(q.z)||!isfinite(q.y))return 0;
 if(p->count){FPVPPoint*a=&p->point[p->count-1];if(hypotf(q.x-a->x,q.z-a->z)<.001f){if(a->bridge&&q.bridge&&fabsf(a->y-q.y)>.05f)return 0;if(q.bridge)*a=q;return 1;}}
 if(p->count>1){FPVPPoint*a=&p->point[p->count-2],*b=&p->point[p->count-1];
  float dx=q.x-a->x,dz=q.z-a->z,l=dx*dx+dz*dz,at=l>.0001f?((b->x-a->x)*dx+(b->z-a->z)*dz)/l:-1;
  float cross=(b->x-a->x)*dz-(b->z-a->z)*dx;
  if(a->bridge==q.bridge&&b->bridge==q.bridge&&at>=0&&at<=1&&l>.0001f&&cross*cross/l<.000025f&&(!q.bridge||fabsf(b->y-(a->y+at*(q.y-a->y)))<.005f)){*b=q;return 1;}
 }
 if(p->count>=FP_VP_POINTS)return 0;p->point[p->count++]=q;return 1;
}
/* Rebuild-only corridor dynamic programming:25 quarter-metre choices.
   There is no allocation or work here on idle or ordinary movement frames. */
typedef struct {unsigned char parent[100001][25],chosen[100001];FPVPPlan plan;unsigned rows,exhausted;} FPVPWorkspace;
static int vp_emit_point(const FPBankGraph*g,int bi,float x,float z,float nx,float nz,float side,FPVPPlan*p){
 FPVPPoint q={x+nx*side,z+nz*side,0,bi>=0?(unsigned)bi+1:0};
 if(bi>=0){const FPSpan*span=&g->bridge[bi].span;float dx=span->bx-span->ax,dz=span->bz-span->az,l=dx*dx+dz*dz,t=fmaxf(0,fminf(1,((x-span->ax)*dx+(z-span->az)*dz)/l));q.y=span->ay+t*(span->by-span->ay);}
 return vp_add(p,q);
}
static int vp_leg(const FPBankGraph*g,unsigned edge,float from,float to,float total,FPVPAllowed allowed,void*ctx,FPVPPlan*p,FPVPWorkspace*work){
 if(p->edges>=FP_BANK_NODES)return 0;p->trace[p->edges++]=edge;
 const FPBankCurve*c=&g->curve[edge];int bi=vp_bridge(g,edge);float width=g->widths[edge];
 if(!isfinite(width)||width<2||width>40||total<.001f)return 0;
 if(bi>=0)p->bridges++;
 unsigned steps=(unsigned)ceilf(fabsf(to-from));if(!steps)steps=1;if(steps>100000||work->rows>1000000-steps-1){work->exhausted=1;return 0;}
 int centre_clear=1;
 for(unsigned j=0;j<=steps;j++){float at=from+(to-from)*(float)j/steps,x,z,nx,nz;if(!bank_transit_frame(c,at,total,&x,&z,&nx,&nz))return 0;work->rows++;p->samples++;if(!allowed(x,z,ctx)){centre_clear=0;break;}}
 if(centre_clear){for(unsigned j=0;j<=steps;j++){float at=from+(to-from)*(float)j/steps,x,z,nx,nz;if(!bank_transit_frame(c,at,total,&x,&z,&nx,&nz)||!vp_emit_point(g,bi,x,z,nx,nz,0,p))return 0;}return 1;}
 if(work->rows>1000000-steps-1){work->exhausted=1;return 0;}
 float radius=fminf(3,fmaxf(0,width*.5f-.9f));float previous[25],next[25];
 for(unsigned k=0;k<25;k++)previous[k]=INFINITY;
 for(unsigned j=0;j<=steps;j++){
  float at=from+(to-from)*(float)j/steps,x,z,nx,nz;if(!bank_transit_frame(c,at,total,&x,&z,&nx,&nz))return 0;
  unsigned live=0;
  for(unsigned k=0;k<25;k++){
   float side=((int)k-12)*.25f;next[k]=INFINITY;work->parent[j][k]=0;
   if(fabsf(side)>radius+.0001f||!allowed(x+nx*side,z+nz*side,ctx))continue;
   if(!j){float penalty=side*side;if(p->count){FPVPPoint*q=&p->point[p->count-1];penalty=(x+nx*side-q->x)*(x+nx*side-q->x)+(z+nz*side-q->z)*(z+nz*side-q->z);}next[k]=penalty;work->parent[j][k]=(unsigned char)(k+1);}
   else for(unsigned prev=0;prev<25;prev++)if(((int)prev-(int)k)<=4&&((int)k-(int)prev)<=4){float change=((int)prev-(int)k)*.25f,cost=previous[prev]+change*change+side*side*.01f;if(cost<next[k]){next[k]=cost;work->parent[j][k]=(unsigned char)(prev+1);}}
   if(isfinite(next[k]))live++;
  }
  p->samples++;work->rows++;if(!live)return 0;memcpy(previous,next,sizeof(previous));
 }
 unsigned choice=0;float best=INFINITY;
 for(unsigned k=0;k<25;k++){float side=((int)k-12)*.25f,cost=previous[k]+side*side;if(cost<best){best=cost;choice=k;}}
 for(unsigned j=steps;;j--){work->chosen[j]=(unsigned char)choice;choice=work->parent[j][choice]-1;if(!j)break;}
 for(unsigned j=0;j<=steps;j++){
  float at=from+(to-from)*(float)j/steps,x,z,nx,nz;if(!bank_transit_frame(c,at,total,&x,&z,&nx,&nz))return 0;
  float side=((int)work->chosen[j]-12)*.25f;if(!vp_emit_point(g,bi,x,z,nx,nz,side,p))return 0;
 }
 return 1;
}
static int vp_build(const FPBankGraph*g,const FPVPAnchor*start,const FPVPAnchor*goal,FPVPAllowed allowed,void*ctx,FPVPPlan*out,FPVPWorkspace*work){
 if(!g->valid||!g->curves_valid||!g->widths_valid||start->edge>=g->edges||goal->edge>=g->edges)return 0;
 work->rows=work->exhausted=0;
 unsigned char blocked[FP_BANK_EDGES]={0},start_closed[2]={0},goal_closed[2]={0};int direct_closed=0;
 for(unsigned retry=0;retry<g->edges+6;retry++){
  float distance[FP_BANK_NODES];unsigned next[FP_BANK_NODES];unsigned char visited[FP_BANK_NODES]={0};
  for(unsigned i=0;i<g->nodes;i++){distance[i]=INFINITY;next[i]=UINT32_MAX;}
  const FPBankEdge*ge=&g->edge[goal->edge];float f=goal->at/goal->total;
  distance[ge->a]=goal_closed[0]?INFINITY:f*ge->length;distance[ge->b]=goal_closed[1]?INFINITY:(1-f)*ge->length;next[ge->a]=next[ge->b]=goal->edge;
  for(unsigned pass=0;pass<g->nodes;pass++){
   int u=-1;float best=INFINITY;for(unsigned i=0;i<g->nodes;i++)if(!visited[i]&&distance[i]<best){best=distance[i];u=(int)i;}
   if(u<0)break;visited[u]=1;
   for(unsigned i=0;i<g->edges;i++)if(!blocked[i]&&i!=start->edge&&i!=goal->edge){const FPBankEdge*e=&g->edge[i];int v=e->a==(unsigned)u?(int)e->b:e->b==(unsigned)u?(int)e->a:-1;
    if(v>=0&&distance[u]+e->length<distance[v]){distance[v]=distance[u]+e->length;next[v]=i;}}
  }
  *out=(FPVPPlan){0};const FPBankEdge*se=&g->edge[start->edge];float sf=start->at/start->total,ca=start_closed[0]?INFINITY:sf*se->length+distance[se->a],cb=start_closed[1]?INFINITY:(1-sf)*se->length+distance[se->b];
  if(start->edge==goal->edge&&!direct_closed&&fabsf(start->at-goal->at)/start->total*se->length<=fminf(ca,cb)){if(vp_leg(g,start->edge,start->at,goal->at,start->total,allowed,ctx,out,work))return 1;direct_closed=1;if(work->exhausted)return 0;continue;}
  if(!isfinite(fminf(ca,cb)))return 0;
  unsigned node=cb<ca?se->b:se->a,failed=UINT32_MAX;float end=node==se->b?start->total:0;
  if(!vp_leg(g,start->edge,start->at,end,start->total,allowed,ctx,out,work)){start_closed[node==se->a?0:1]=1;if(work->exhausted)return 0;continue;}
  int done=0;
  for(unsigned hops=0;failed==UINT32_MAX&&hops<=g->nodes;hops++){
   unsigned edge=next[node];if(edge>=g->edges||blocked[edge])return 0;const FPBankEdge*e=&g->edge[edge];
   float total,lateral;bank_transit_project(&g->curve[edge],g->node[node].x,g->node[node].z,&total,&lateral);float from=e->a==node?0:total,to;
   if(edge==goal->edge){to=goal->at;done=1;}else to=e->a==node?total:0;
   if(!vp_leg(g,edge,from,to,total,allowed,ctx,out,work)){if(edge==goal->edge)goal_closed[node==ge->a?0:1]=1;else failed=edge;done=0;break;}
   if(done)break;node=e->a==node?e->b:e->a;
  }
  if(work->exhausted)return 0;if(done&&failed==UINT32_MAX)return 1;if(failed!=UINT32_MAX)blocked[failed]=1;
 }
 return 0;
}
