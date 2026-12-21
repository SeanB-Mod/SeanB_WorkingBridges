/* Build the route with the original bank heights and ordered bridge edges. */
static int fphv_span_equal(const FPSpan*a,const FPSpan*b){
 const float*x=(const float*)a,*y=(const float*)b;for(unsigned k=0;k<7;k++)if(!isfinite(x[k])||!isfinite(y[k])||fabsf(x[k]-y[k])>.02f)return 0;return 1;
}
static unsigned fphv_junction_degree(const FPBankGraph*g,uint64_t id){unsigned count=0;for(unsigned i=0;i<g->bridges;i++)count+=(g->bridge[i].a==id)+(g->bridge[i].b==id);return count;}
/* Preserve the bank's physical deck/terrain height break, but place its
   connector on the actual in-width restart-to-bank line. No body move. */
static int fphv_restart_core(FPHNode start,FPHNode bank,FPHNode core,FPHNode*out){
 double dx=core.x-bank.x,dz=core.z-bank.z,l=dx*dx+dz*dz;
 if(l<.000001){*out=core;return 1;}
 double along=((start.x-bank.x)*dx+(start.z-bank.z)*dz)/l;
 if(!isfinite(along)||along<1-.001)return 0;
 double t=fmin(1,1/along);*out=core;out->x=bank.x+(start.x-bank.x)*t;out->z=bank.z+(start.z-bank.z)*t;return 1;
}
static void fphv_order_route_edges(const FPHVActor *actor,FPHBridge *edges){
 const unsigned priority[]={FPH_APPROVED,FPH_UNKNOWN,FPH_BLOCKED};
 unsigned next=0;
 for(unsigned state=0;state<sizeof(priority)/sizeof(priority[0]);state++)
  for(unsigned i=0;i<actor->bridges;i++)
   if(actor->bridge[i].edge.state==priority[state])edges[next++]=actor->bridge[i].edge;
}
static int fphv_session(FPHVActor*a,const FPBankGraph*g,const FPHVProofSet*proof){
 /* Construct the graph before physical bridge proofs are ready. A normal
    STOCK ground trip can be approved immediately; UNKNOWN bridges remain
    unusable until their actual current physical proof arrives. */
 if(!g->valid||g->world!=a->world||!g->bridges||g->bridges>FPH_SPANS)return 0;
 unsigned have_proof=proof->valid&&proof->epoch==a->epoch&&proof->world==a->world&&proof->revision==a->identity.revision&&proof->native_revision==a->native_revision&&proof->grid==a->grid;
 float body[3];if(!fphv_body(a,body)){a->reason=100+vehicle_body_stage;return -1;}FPHBridge *edges=prepare_work.edges;a->bridges=0;
 for(unsigned i=0;i<g->bridges;i++){
  const FPRouteEdge*b=&g->bridge[i];FPHVBridge*v=&a->bridge[a->bridges];const FPSpan*p=&b->span;const FPHVProof*found=NULL;
  for(unsigned j=0;have_proof&&j<proof->count;j++)if(fphv_span_equal(p,&proof->proof[j].span)){if(found)return -1;found=&proof->proof[j];}
  double dx=p->bx-p->ax,dz=p->bz-p->az,length=hypot(dx,dz);if(length<.5)return -1;
  unsigned ea=fphv_junction_degree(g,b->a)==1,eb=fphv_junction_degree(g,b->b)==1;
  if(found&&(found->extend[0]!=ea||found->extend[1]!=eb))return -1;
  double ax=p->ax-(ea?2.5:0)*dx/length,az=p->az-(ea?2.5:0)*dz/length,bx=p->bx+(eb?2.5:0)*dx/length,bz=p->bz+(eb?2.5:0)*dz/length;
  double ay=ea?fphv_terrain(a,ax,az):p->ay,by=eb?fphv_terrain(a,bx,bz):p->by;if(!isfinite(ay)||!isfinite(by))return -1;
  unsigned state=found?found->state:FPH_UNKNOWN;
  if(found&&((ea&&fabs(ay-found->bank_y[0])>.2)||(eb&&fabs(by-found->bank_y[1])>.2)))state=FPH_BLOCKED;
  uint64_t aid=3+i*2,bid=4+i*2;
  for(unsigned j=0;j<a->bridges;j++){
   FPHVBridge*prior=&a->bridge[j];
   if(!ea){if(prior->core_a.id==b->a)aid=prior->edge.a.id;if(prior->core_b.id==b->a)aid=prior->edge.b.id;}
   if(!eb){if(prior->core_a.id==b->b)bid=prior->edge.a.id;if(prior->core_b.id==b->b)bid=prior->edge.b.id;}
  }
  *v=(FPHVBridge){{i*2+10,{aid,ax,ay,az},{bid,bx,by,bz},p->half_width,state,3,a->identity},{b->a,p->ax,p->ay,p->az},{b->b,p->bx,p->by,p->bz},*p,i};a->bridges++;
 }
 double ground=fphv_terrain(a,body[0],body[2]),goal_ground=fphv_terrain(a,a->goal.p[0],a->goal.p[2]);if(!isfinite(ground)||!isfinite(goal_ground))return -1;
 FPHNode start={1,body[0],ground,body[2]},goal={2,a->goal.p[0],goal_ground,a->goal.p[2]};int on_bridge=-1;float deck=0;
 if(body[1]<ground-.25||body[1]>ground+3){
  for(unsigned i=0;i<a->bridges;i++){float y;const FPSpan*p=&a->bridge[i].span;if(fp_span_height_with_padding(p,body[0],body[2],-1000000,0,&y)&&body[1]>=y-.25&&body[1]<=y+3){if(on_bridge>=0)return -1;on_bridge=(int)i;deck=y;}}
  if(on_bridge<0||a->bridges==FPH_BRIDGES)return -1;
  FPHVBridge original=a->bridge[on_bridge];start.y=deck;
  const FPSpan*sp=&original.span;double sx=sp->bx-sp->ax,sz=sp->bz-sp->az,sl=hypot(sx,sz);
  double lateral=(-(body[0]-sp->ax)*sz+(body[2]-sp->az)*sx)/sl,usable=sp->half_width-1.2-.35+.25;
  float geometry[3]={(float)lateral,(float)usable,(float)(((body[0]-sp->ax)*sx+(body[2]-sp->az)*sz)/(sl*sl))};fphv_report_point(a->restart_geometry,geometry);
  if(usable<=0||fabs(lateral)>usable){a->reason=33;return -1;}

  FPHVBridge left=original,right=original;left.edge.id=original.edge.id+1;right.edge.id=1000+original.edge.id;
  left.edge.a=start;left.edge.b=original.edge.a;left.core_a=start;left.core_b=original.core_a;
  right.edge.a=start;right.edge.b=original.edge.b;right.core_a=start;right.core_b=original.core_b;
  if(!fphv_restart_core(start,left.edge.b,original.core_a,&left.core_b)||!fphv_restart_core(start,right.edge.b,original.core_b,&right.core_b)){a->reason=34;return -1;}
  atomic_fetch_add(&a->split_starts,1);
  a->bridge[on_bridge]=left;a->bridge[a->bridges++]=right;
 }
 /* A destination above bare ground is not silently projected down through a
    bridge or cliff. This test build accepts ground destinations only. */
 if(fabs(a->goal.p[1]-goal_ground)>3){a->reason=32;return -1;}
 fphv_order_route_edges(a,edges);
 if(on_bridge<0){double origin[3];void*owner;if(!fphv_origin(a,body,origin,&owner,16)||!fphv_stock_prefix(a,body,origin))return -1;start.x=origin[0];start.z=origin[2];start.y=fphv_terrain(a,start.x,start.z);if(!isfinite(start.y))return -1;}
 FPSurveyGrid geometry;if(!survey_grid((void*)a->grid,&geometry))return -1;
 if(!fps_begin(&a->session,a->identity,a->native_revision,start,goal,edges,a->bridges,geometry.ox,geometry.oz,geometry.step,geometry.nx,geometry.nz))return -1;
 for(unsigned i=0;i<a->session.node_count;i++){
  FPHNode*n=&a->session.node[i];float h=fphv_terrain(a,n->x,n->z);a->session.ground_eligible[i]=(unsigned char)(isfinite(h)&&fabs(h-n->y)<=.25);
 }
 if(on_bridge>=0)a->session.ground_eligible[0]=0;
 a->initialized=1;return 1;
}
