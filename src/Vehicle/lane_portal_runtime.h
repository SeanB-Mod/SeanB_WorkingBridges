/* Per-route directional portals, not traffic ownership. Movement starts only
   after fresh stock-native queries have approved the changed ground endpoints.
   Broker storage/callback lifetime is retained through cancellation and drain. */
static int fphv_lane_restart(FPHVActor*a){
 for(unsigned i=0;i<FPG_SLOTS;i++)if(atomic_load(&a->session.broker.slot[i].state)!=FPG_FREE)return 0;
 FPSurveyGrid g;if(!survey_grid((void*)a->grid,&g))return -1;
 FPHBridge *edges=prepare_work.edges;fphv_order_route_edges(a,edges);
 if(!fps_begin(&a->session,a->identity,a->native_revision,a->lane_start,a->lane_goal,edges,a->bridges,g.ox,g.oz,g.step,g.nx,g.nz))return -1;
 for(unsigned i=0;i<a->session.node_count;i++){FPHNode*n=&a->session.node[i];float y=fphv_terrain(a,n->x,n->z);a->session.ground_eligible[i]=(unsigned char)(isfinite(y)&&fabs(y-n->y)<=.25);}
 a->lane_restart_pending=0;return 1;
}
static int fphv_lane_prepare(FPHVActor*a){
 if(a->lane_plan_attempted)return 0;a->lane_plan_attempted=1;unsigned changed=0;
 const FPBankGraph*g=bank_layout();if(!g->valid||g->world!=a->world)return 0;
 for(unsigned j=0;j<a->session.plan.count;j++){
  const FPHLeg*l=&a->session.plan.leg[j];if(l->kind!=FPH_DECK)continue;FPHVBridge*b=fphv_bridge(a,l->bridge);if(!b)return 0;
  unsigned i=(unsigned)(b-a->bridge);if(a->lane_portals[i]||!fphv_staging_lane(a,b)||b->edge.half_width<FPF_LANE+1.2+.35)continue;
  /* Shared junction nodes cannot be independently moved sideways. Keep the
     original centre connection until a junction-wide lane layout is proved. */
  if(fphv_junction_degree(g,b->core_a.id)!=1||fphv_junction_degree(g,b->core_b.id)!=1)continue;
  double dx=b->span.bx-b->span.ax,dz=b->span.bz-b->span.az,len=hypot(dx,dz);if(len<.5)continue;
  int direction=l->from==b->edge.a.id?1:-1;double x=-dz/len*FPF_LANE*direction,z=dx/len*FPF_LANE*direction;
  a->lane_original[i]=*b;
  b->edge.a.x+=x;b->edge.a.z+=z;b->edge.b.x+=x;b->edge.b.z+=z;
  b->core_a.x+=x;b->core_a.z+=z;b->core_b.x+=x;b->core_b.z+=z;
  b->edge.directions=direction>0?1:2;a->lane_portals[i]=1;changed++;
 }
 if(!changed)return 0;
 a->lane_start=a->session.node[0];a->lane_goal=a->session.node[1];fps_cancel(&a->session);a->lane_restart_pending=1;return 1;
}
static int fphv_lane_fallback(FPHVActor*a){
 if(a->lane_fallback)return 0;unsigned changed=0;
 for(unsigned i=0;i<a->bridges;i++)if(a->lane_portals[i]){a->bridge[i]=a->lane_original[i];a->lane_portals[i]=0;changed++;}
 if(!changed)return 0;a->lane_fallback=1;fps_cancel(&a->session);a->lane_restart_pending=1;return 1;
}
