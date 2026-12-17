/* State3 follows an entity transform, not the state4 native vector.
   This checkpoint runs after its native target computation, before steering.
   Only the current target changes. Native state, target entity, arrival state,
   physical body and route-vector ownership are untouched. */
typedef struct {
 uintptr_t manager,route,entity;unsigned key,epoch,revision,world,surface,used,valid,failed,checks,count,next;
 float goal[3],start[3],previous[3],clearance;FPVPPoint point[FP_VP_POINTS];
} FPEntityRoute;
static FPEntityRoute entity_routes[64];static SRWLOCK entity_route_lock=SRWLOCK_INIT;
static _Atomic unsigned entity_route_calls,entity_route_commits,entity_route_hits,entity_route_holds,entity_route_rejected[10];
static volatile _Atomic unsigned entity_route_grid_tag,entity_route_expected_tag;
static FPEntityRoute*entity_slot(uintptr_t manager,unsigned key,int create){
 unsigned at=(vehicle_state_hash(key)^(unsigned)(manager>>4))&63;FPEntityRoute*free_slot=NULL, *oldest=NULL;
 unsigned tick=atomic_load(&entity_route_calls);
 for(unsigned i=0;i<64;i++){
  FPEntityRoute*c=&entity_routes[(at+i)&63];if(c->manager==manager&&c->key==key)return c;
  if(!free_slot&&(!c->manager||(!c->valid&&!c->failed)))free_slot=c;
  if(!oldest&&(unsigned)(tick-c->used)>4096)oldest=c;
 }return create?(free_slot?free_slot:oldest):NULL;
}
static int entity_same(const FPEntityRoute*c,void*route,uintptr_t entity,unsigned epoch,unsigned revision,unsigned world,unsigned surface,const float*goal){
 return c&&c->route==(uintptr_t)route&&c->entity==entity&&c->epoch==epoch&&c->revision==revision&&c->world==world&&c->surface==surface&&hypotf(goal[0]-c->goal[0],goal[2]-c->goal[2])<4.f&&fabsf(goal[1]-c->goal[1])<1.f;
}
static void entity_failure(void*manager,void*route,unsigned key,uintptr_t entity,unsigned epoch,unsigned revision,unsigned world,unsigned surface,const float*goal,const float*body,unsigned reason){
 atomic_fetch_add(&entity_route_rejected[reason],1);AcquireSRWLockExclusive(&entity_route_lock);FPEntityRoute*c=entity_slot((uintptr_t)manager,key,1);
 if(c){int same=c->failed&&entity_same(c,route,entity,epoch,revision,world,surface,goal)&&hypotf(body[0]-c->start[0],body[2]-c->start[2])<1.f&&fabsf(body[1]-c->start[1])<.5f;
  if(!same)c->checks=0;c->manager=(uintptr_t)manager;c->route=(uintptr_t)route;c->entity=entity;c->key=key;c->epoch=epoch;c->revision=revision;c->world=world;c->surface=surface;c->used=atomic_load(&entity_route_calls);c->valid=0;c->failed=1;memcpy(c->goal,goal,12);memcpy(c->start,body,12);
 }ReleaseSRWLockExclusive(&entity_route_lock);
}
static void entity_target_locked(FPEntityRoute*c,void*route,const float*body){
 if(!c||!c->valid||!c->count||c->next>=c->count)return;
 for(unsigned hops=0;hops<8&&c->next+1<c->count;hops++){
  FPVPPoint*q=&c->point[c->next];float dx=q->x-c->previous[0],dz=q->z-c->previous[2],len=dx*dx+dz*dz;
  float t=len>.001f?((body[0]-c->previous[0])*dx+(body[2]-c->previous[2])*dz)/len:1;
  float lateral=len>.001f?fabsf((body[0]-c->previous[0])*dz-(body[2]-c->previous[2])*dx)/sqrtf(len):hypotf(body[0]-q->x,body[2]-q->z);
  if((hypotf(body[0]-q->x,body[2]-q->z)>1.25f&&!(t>=1&&lateral<1.25f))||fabsf(body[1]-(q->y+c->clearance))>3.f)break;
  c->previous[0]=q->x;c->previous[1]=q->y;c->previous[2]=q->z;c->next++;
 }
 FPVPPoint*q=&c->point[c->next];float dx=q->x-c->previous[0],dz=q->z-c->previous[2],len=hypotf(dx,dz),t=len>.001f?((body[0]-c->previous[0])*dx+(body[2]-c->previous[2])*dz)/(len*len):1;
 t=fmaxf(0,fminf(1,t));float distance=hypotf(body[0]-c->previous[0]-t*dx,body[2]-c->previous[2]-t*dz);
 float expected=c->previous[1]+t*(q->y-c->previous[1])+c->clearance;
 /* A known route must not recover by driving through air or up a cliff.
    Holding the steering target is a stop request, never a body teleport. */
 if(distance>5.f||(q->bridge&&fabsf(body[1]-expected)>3.f)){
  memcpy((char*)route+0x40,body,12);atomic_fetch_add(&entity_route_holds,1);return;
 }
 float ahead=len>.001f?fminf(1,t+5.f/len):1;
 float target[3]={c->previous[0]+ahead*dx,c->previous[1]+ahead*(q->y-c->previous[1])+c->clearance,c->previous[2]+ahead*dz};
 memcpy((char*)route+0x40,target,12);
}
static void entity_route_target(void*manager,void*route,unsigned key,const float*raw_goal){
 if(FP_HYBRID_STOCK_GROUND)return;
 atomic_fetch_add(&entity_route_calls,1);
 if(!atomic_load(&water_world_active)||!readable(manager,0x370)||!readable(route,0x100)||!readable(raw_goal,12)||vehicle_route_lookup(manager,key)!=route||read_u32(route,0x30)!=3){atomic_fetch_add(&entity_route_rejected[0],1);return;}
 float goal[3];memcpy(goal,raw_goal,12);for(unsigned i=0;i<3;i++)if(!isfinite(goal[i])||fabsf(goal[i])>100000){atomic_fetch_add(&entity_route_rejected[0],1);return;}
 uintptr_t entity=read_pointer(route,0x38);if(!entity){atomic_fetch_add(&entity_route_rejected[0],1);return;}
 unsigned char record[12]={0};memcpy(record+8,&key,4);FPVehicleContext physical={0,record,manager,0};float body[3];if(!vehicle_physical_position(&physical,body)){atomic_fetch_add(&entity_route_rejected[1],1);return;}
 unsigned epoch=atomic_load(&nature_world_epoch),revision=atomic_load(&bank_revision),world=atomic_load(&guest_graph_world),surface=atomic_load(&vp_surface_revision);
 AcquireSRWLockExclusive(&entity_route_lock);FPEntityRoute*c=entity_slot((uintptr_t)manager,key,1);
 if(!c){ReleaseSRWLockExclusive(&entity_route_lock);atomic_fetch_add(&entity_route_rejected[8],1);return;}
 c->used=atomic_load(&entity_route_calls);int same=entity_same(c,route,entity,epoch,revision,world,surface,goal);
 if(same&&c->valid){entity_target_locked(c,route,body);ReleaseSRWLockExclusive(&entity_route_lock);atomic_fetch_add(&entity_route_hits,1);return;}
 if(same&&c->failed&&hypotf(body[0]-c->start[0],body[2]-c->start[2])<1.f&&fabsf(body[1]-c->start[1])<.5f){unsigned check=c->checks;if(check<65)check=++c->checks;if(check!=1&&check!=4&&check!=16&&check!=64){ReleaseSRWLockExclusive(&entity_route_lock);return;}}
 c->valid=0;ReleaseSRWLockExclusive(&entity_route_lock);
 const FPBankGraph*g=bank_layout();if(!g->valid||!g->curves_valid||!g->widths_valid||g->world!=world||g->revision!=revision){entity_failure(manager,route,key,entity,epoch,revision,world,surface,goal,body,2);return;}
 FPVPSource source={0};source.grid=(void*)read_pointer(manager,0x2e8);source.terrain=(void*)read_pointer(manager,0x2f0);
 atomic_store(&entity_route_grid_tag,fp_grid_tag((uintptr_t)source.grid));atomic_store(&entity_route_expected_tag,fp_grid_tag(atomic_load(&bridge_water_grid)));
 if((uintptr_t)source.grid!=atomic_load(&bridge_water_grid)||!survey_grid(source.grid,&source.geometry)){entity_failure(manager,route,key,entity,epoch,revision,world,surface,goal,body,3);return;}
 FPVPAnchor a,b;if(!vp_anchor(g,body,3.f,vp_height,&source,&a)||!vp_anchor(g,goal,3.f,vp_height,&source,&b)){entity_failure(manager,route,key,entity,epoch,revision,world,surface,goal,body,4);return;}
 unsigned wi=4;for(unsigned i=0;i<4;i++){unsigned zero=0;if(atomic_compare_exchange_strong(&vp_workspace_busy[i],&zero,1)){wi=i;break;}}
 if(wi==4){atomic_fetch_add(&entity_route_rejected[8],1);return;}FPVPWorkspace*w=&vp_workspaces[wi];FPVPPlan*plan=&w->plan;
 if(!vp_build(g,&a,&b,vp_allowed,&source,plan,w)||!plan->count){atomic_store(&vp_workspace_busy[wi],0);entity_failure(manager,route,key,entity,epoch,revision,world,surface,goal,body,5);return;}
 /* Ordinary heights are sampled only when building, never on a cache hit. */
 for(unsigned i=0;i<plan->count;i++){FPVPPoint*q=&plan->point[i];if(!q->bridge)q->y=vp_height(q->x,q->z,&source);if(!isfinite(q->y)){atomic_store(&vp_workspace_busy[wi],0);entity_failure(manager,route,key,entity,epoch,revision,world,surface,goal,body,6);return;}}
 if(!atomic_load(&water_world_active)||epoch!=atomic_load(&nature_world_epoch)||revision!=atomic_load(&bank_revision)||world!=atomic_load(&guest_graph_world)||surface!=atomic_load(&vp_surface_revision)||read_u32(route,0x30)!=3||read_pointer(route,0x38)!=entity){atomic_store(&vp_workspace_busy[wi],0);atomic_fetch_add(&entity_route_rejected[7],1);return;}
 AcquireSRWLockExclusive(&entity_route_lock);c=entity_slot((uintptr_t)manager,key,1);
 if(c){c->valid=0;c->failed=0;c->manager=(uintptr_t)manager;c->route=(uintptr_t)route;c->key=key;c->entity=entity;c->epoch=epoch;c->revision=revision;c->world=world;c->surface=surface;c->used=atomic_load(&entity_route_calls);memcpy(c->goal,goal,12);memcpy(c->start,body,12);memcpy(c->previous,body,12);c->clearance=.5f;c->previous[1]-=c->clearance;c->count=plan->count;c->next=0;memcpy(c->point,plan->point,plan->count*sizeof(FPVPPoint));c->valid=1;entity_target_locked(c,route,body);atomic_fetch_add(&entity_route_commits,1);}
 ReleaseSRWLockExclusive(&entity_route_lock);atomic_store(&vp_workspace_busy[wi],0);
}
static PRUNTIME_FUNCTION entity_route_table;
static size_t emit_entity_route(unsigned char*out,unsigned*body_end){
 size_t n=0;
#define ERE(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define ERD(v) do{uint32_t b=(v);memcpy(out+n,&b,4);n+=4;}while(0)
 ERE(0x48,0x81,0xec,0xc8,0,0,0);
 const unsigned char pre[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c},mod[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){ERE(pre[i],0x89,mod[i],0x24);ERD(0x20+i*8);}
 for(unsigned i=0;i<6;i++){ERE(0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24);ERD(0x60+i*16);}
 ERE(0x4c,0x89,0xf9,0x4c,0x89,0xf2,0x44,0x8b,0x45,0x6f,0x4c,0x8d,0x4d,0xe7,0x48,0xb8);uintptr_t fn=(uintptr_t)&entity_route_target;memcpy(out+n,&fn,8);n+=8;ERE(0xff,0xd0);
 for(unsigned i=0;i<6;i++){ERE(0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24);ERD(0x60+i*16);}
 for(unsigned i=0;i<7;i++){ERE(pre[i],0x8b,mod[i],0x24);ERD(0x20+i*8);}
 ERE(0x48,0x81,0xc4,0xc8,0,0,0);*body_end=(unsigned)n;
 /* The CALL pushed8 bytes. Replay native XMM8 restore from original RSP+A0. */
 ERE(0x44,0x0f,0x28,0x84,0x24,0xa8,0,0,0,0xc3);
#undef ERE
#undef ERD
 return n;
}
static int register_entity_route(unsigned char*page){
 unsigned end;if(emit_entity_route(page+9824,&end)>384)return 0;PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+10208);*t=(RUNTIME_FUNCTION){9824,9824+end,10224};const unsigned char u[]={1,7,2,0,7,1,25,0};memcpy(page+10224,u,8);if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;entity_route_table=t;return 1;
}
