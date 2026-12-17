/* Collect on-demand route evidence on the planner thread. */
/* The panel requests a snapshot; read the planner only on its owning thread. */
static _Atomic unsigned fphv_route_detail_requested;
static void fphv_report_route_detail(const FPHVActor *actor,uint64_t uid){
 const FPSession *session=&actor->session;
 char line[400];
 unsigned pending=0,approved=0,blocked=0;
 for(unsigned i=0;i<FPG_SLOTS;i++)pending+=session->pending[i]>=0;
 for(unsigned i=0;i<session->ground_count;i++){
  approved+=session->ground[i].state==FPH_APPROVED;
  blocked+=session->ground[i].state==FPH_BLOCKED;
 }
 snprintf(line,sizeof(line),"BRIDGE ROUTE uid=%llx nodes=%u start_ground=%u goal_ground=%u next=%u pending=%u ground_ok=%u ground_blocked=%u\r\n",
  (unsigned long long)uid,session->node_count,session->ground_eligible[0],session->ground_eligible[1],session->next_pair,pending,approved,blocked);
 startup_log_line(line);
 FPSurveyGrid grid;
 if(survey_grid((void*)actor->grid,&grid)){
  for(unsigned i=0;i<session->node_count;i++){
   const FPHNode *node=&session->node[i];
   uint32_t cell=session->cell[i];
   if(cell>(UINTPTR_MAX-grid.flags)/4)continue;
   void *word=(void*)(grid.flags+(size_t)cell*4);
   if(!readable(word,4))continue;
   unsigned state=FPH_UNKNOWN;
   for(unsigned j=0;j<session->ground_count;j++)
    if(session->ground[j].from==node->id&&session->ground[j].to==session->node[1].id)
     state=session->ground[j].state;
   snprintf(line,sizeof(line),"BRIDGE CELL uid=%llx node=%llu xyz=%.3f,%.3f,%.3f cell=%08x flags=%08x ground=%u to_goal=%u\r\n",
    (unsigned long long)uid,(unsigned long long)node->id,node->x,node->y,node->z,
    cell,read_u32(word,0),session->ground_eligible[i],state);
   startup_log_line(line);
  }
 }
 for(unsigned i=0;i<session->bridge_count&&i<8;i++){
  const FPHBridge *edge=&session->bridge[i];
  unsigned start_ok=0,exit_ok=0,start_blocked=0,exit_blocked=0;
  for(unsigned j=0;j<session->ground_count;j++){
   const FPHGround *g=&session->ground[j];
   if(g->from==session->node[0].id&&(g->to==edge->a.id||g->to==edge->b.id)){
    start_ok+=g->state==FPH_APPROVED;start_blocked+=g->state==FPH_BLOCKED;
   }
   if(g->to==session->node[1].id&&(g->from==edge->a.id||g->from==edge->b.id)){
    exit_ok+=g->state==FPH_APPROVED;exit_blocked+=g->state==FPH_BLOCKED;
   }
  }
  snprintf(line,sizeof(line),"BRIDGE ROUTE uid=%llx span=%llu banks=%llu,%llu state=%u entry_ok=%u entry_blocked=%u exit_ok=%u exit_blocked=%u\r\n",
   (unsigned long long)uid,(unsigned long long)edge->id,(unsigned long long)edge->a.id,(unsigned long long)edge->b.id,edge->state,start_ok,start_blocked,exit_ok,exit_blocked);
  startup_log_line(line);
 }
}
