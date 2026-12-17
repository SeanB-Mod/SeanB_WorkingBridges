/* Destination-aware traversal of native connected edges, including
   ordinary bank curves. No geometric joins, flow-channel writes or new hooks.
   Shared striped commitments survive Crowd worker migration. Locks cover only
   bounded numeric work; no engine calls/allocations while a stripe is held. */
typedef struct {FPBankActor identity;uint64_t goal;unsigned edge,to,mode,arrival_attempted,lateral_valid,connected_entry;float lateral;uint64_t arrival_key;} FPBankTransit;
static FPBankTransit bank_transits[8192];
static SRWLOCK bank_transit_locks[64];
__declspec(dllexport) atomic_uint bank_transit_calls,bank_transit_steps,bank_transit_started,bank_transit_nodes,bank_transit_handoffs,bank_transit_full,bank_transit_lost,bank_transit_seeded,bank_transit_seed_ambiguous,bank_arrival_passed,bank_arrival_blocked,bank_arrival_failed;
static uint64_t bank_transit_hash(const FPBankActor*a){
    uint64_t h=(a->owner>>4)^(a->context>>4)^((uint64_t)a->row*UINT64_C(0x9e3779b97f4a7c15));
    h^=h>>30;h*=UINT64_C(0xbf58476d1ce4e5b9);h^=h>>27;h*=UINT64_C(0x94d049bb133111eb);return h^(h>>31);
}
static int bank_transit_identity(const FPBankTransit*t,const FPBankActor*a){
    const FPBankActor*b=&t->identity;
    return t->mode&&b->entity==a->entity&&b->owner==a->owner&&b->context==a->context&&b->row==a->row&&b->world==a->world&&b->revision==a->revision;
}
/* Caller holds the hash stripe. Active travel is never evicted. Completed
   handoffs are reusable so departed guests cannot fill the table forever. */
static FPBankTransit*bank_transit_slot(const FPBankActor*a,uint64_t hash,int create){
    unsigned base=(unsigned)(hash&63)*128,start=(unsigned)(hash>>6)&127;FPBankTransit*free_slot=NULL,*row_slot=NULL;
    for(unsigned i=0;i<16;i++){
        FPBankTransit*t=&bank_transits[base+((start+i)&127)];
        if(bank_transit_identity(t,a))return t;
        /* Prefer an exact live match anywhere in the probe range before
           reusing a previous occupant of this native row. */
        if(!row_slot&&t->identity.owner==a->owner&&t->identity.context==a->context&&t->identity.row==a->row)row_slot=t;
        if(!free_slot&&(!t->mode||t->mode==2||t->identity.world!=a->world||t->identity.revision!=a->revision))free_slot=t;
    }
    if(create&&row_slot)free_slot=row_slot;
    if(create&&free_slot){*free_slot=(FPBankTransit){.identity=*a};return free_slot;}
    return NULL;
}
static int bank_transit_has(const FPBankGraph*g,const FPBankActor*a){
    (void)g;uint64_t h=bank_transit_hash(a);SRWLOCK*lock=&bank_transit_locks[h&63];
    AcquireSRWLockShared(lock);int has=bank_transit_slot(a,h,0)!=NULL;ReleaseSRWLockShared(lock);return has;
}
static int bank_transit_next(const FPBankGraph*g,const FPBankGoal*goal,unsigned node,unsigned*out){
    if(node>=g->nodes)return -1;unsigned i=goal->next_edge[node];if(i>=g->edges)return -1;
    const FPBankEdge*e=&g->edge[i];int other=e->a==node?(int)e->b:e->b==node?(int)e->a:-1;
    if(other<0||(i!=goal->edge&&goal->distance[other]>=goal->distance[node]-.001f)||g->curve[i].count<2)return -1;
    *out=(unsigned)other;return (int)i;
}
/* Returns nearest arclength in A->B order; curves belong to this edge only. */
static float bank_transit_project_full(const FPBankCurve*c,float x,float z,float*total,float*lateral,float*frame){
    float best=INFINITY,at=0,arc=0;
    for(unsigned i=1;i<c->count;i++){
        float ax=c->p[i-1][0],az=c->p[i-1][1],dx=c->p[i][0]-ax,dz=c->p[i][1]-az,l=hypotf(dx,dz);
        if(l<.00001f)continue;
        float t=fmaxf(0,fminf(1,((x-ax)*dx+(z-az)*dz)/(l*l)));
        float ex=x-ax-t*dx,ez=z-az-t*dz,d=ex*ex+ez*ez;
        if(d<best){best=d;at=arc+t*l;if(frame){frame[0]=ax+t*dx;frame[1]=az+t*dz;frame[2]=-dz/l;frame[3]=dx/l;}}arc+=l;
    }*total=arc;*lateral=sqrtf(best);return at;
}
static float bank_transit_project(const FPBankCurve*c,float x,float z,float*total,float*lateral){return bank_transit_project_full(c,x,z,total,lateral,NULL);}
static void bank_transit_point(const FPBankCurve*c,float distance,float*x,float*z){
    for(unsigned i=1;i<c->count;i++){
        float dx=c->p[i][0]-c->p[i-1][0],dz=c->p[i][1]-c->p[i-1][1],l=hypotf(dx,dz);
        if(distance<=l&&l>.00001f){float t=fmaxf(0,distance/l);*x=c->p[i-1][0]+t*dx;*z=c->p[i-1][1]+t*dz;return;}distance-=l;
    }*x=c->p[c->count-1][0];*z=c->p[c->count-1][1];
}
/* Endpoint/arrival tapers keep the existing exact handoff and goal rules. */
static int bank_transit_frame(const FPBankCurve*c,float at,float total,float*x,float*z,float*nx,float*nz){
 (void)total;
 for(unsigned i=1;i<c->count;i++){
  float dx=c->p[i][0]-c->p[i-1][0],dz=c->p[i][1]-c->p[i-1][1],l=hypotf(dx,dz);if(l<.00001f)continue;
  if(at<=l||i+1==c->count){float t=fmaxf(0,fminf(1,at/l));*x=c->p[i-1][0]+t*dx;*z=c->p[i-1][1]+t*dz;*nx=-dz/l;*nz=dx/l;return 1;}at-=l;
 }return 0;
}
static float bank_transit_radius(const FPBankGraph*g,unsigned edge,int*on_bridge){
 if(on_bridge)*on_bridge=0;
 const FPBankEdge*e=&g->edge[edge];uint64_t a=g->node[e->a].id,b=g->node[e->b].id;
 for(unsigned i=0;i<g->bridges;i++)if((g->bridge[i].a==a&&g->bridge[i].b==b)||(g->bridge[i].a==b&&g->bridge[i].b==a)){
  if(on_bridge)*on_bridge=1;
  return fmaxf(0,g->bridge[i].span.half_width-.75f);
 }
 if(g->widths_valid&&isfinite(g->widths[edge])&&g->widths[edge]>=2&&g->widths[edge]<=40)return fmaxf(0,g->widths[edge]*.5f-.75f);
 /* Missing ordinary widths retain the conservative fallback. */
 return .75f;
}
static float bank_bridge_walking_offset(uint64_t entity,float offset,float radius,float at,float total,float step){
    if(radius<1.f)return offset;
    /* Stable per group, with a gradual change inside the deck. Leave the
       first and last metre free for junction handoffs and native avoidance. */
    uint64_t key=entity;
    key^=key>>30;key*=UINT64_C(0xbf58476d1ce4e5b9);
    key^=key>>27;key*=UINT64_C(0x94d049bb133111eb);
    key^=key>>31;
    float preference=((float)(key&65535)/32767.5f-1.f)*radius*.85f;
    float interior=fmaxf(0,fminf(1,(fminf(at,total-at)-1.f)/3.f));
    float limit=step*.28f*interior;
    return offset+fmaxf(-limit,fminf(limit,preference-offset));
}
static void bank_transit_lateral(const FPBankGraph*g,FPBankTransit*t,FPBankGoal*goal,float at,float total,float target,float x,float z,float*tx,float*tz,const float*projected){
 const FPBankEdge*e=&g->edge[t->edge];const FPBankCurve*c=&g->curve[t->edge];float cx,cz,nx,nz;
 if(projected){cx=projected[0];cz=projected[1];nx=projected[2];nz=projected[3];}
 else if(!bank_transit_frame(c,at,total,&cx,&cz,&nx,&nz)){bank_transit_point(c,target,tx,tz);return;}
 int on_bridge;
 float sign=t->to==e->b?1.f:-1.f,radius=bank_transit_radius(g,t->edge,&on_bridge);
 if(!t->lateral_valid){t->lateral=((x-cx)*nx+(z-cz)*nz)*sign;t->lateral_valid=1;}
 /* Follow the current physical offset through real junctions. Native crowd
    motion may change it every frame; ordinary connection ends do not force
    every cohort through the centre. Exact destination arrivals still taper. */
 t->lateral=((x-cx)*nx+(z-cz)*nz)*sign;
 float desired=fmaxf(-radius,fminf(radius,t->lateral)),taper=1.f;
 if(on_bridge)desired=bank_bridge_walking_offset(t->identity.entity,desired,radius,at,total,fabsf(target-at));
 if(t->edge==goal->edge)taper=fminf(taper,fminf(1,fabsf(target-goal->at)/4.f));
 float px,pz,tnx,tnz;if(bank_transit_frame(c,target,total,&px,&pz,&tnx,&tnz)){*tx=px+tnx*sign*desired*taper;*tz=pz+tnz*sign*desired*taper;}else {bank_transit_point(c,target,tx,tz);}
 /* The ordinary path's last native step can still carry a sideways
    approach turn. Fade that contribution in from the entry edge. */
 float from_entry=sign>0?at:total-at;
 bank_lateral_native_weight=on_bridge?fmaxf(0,fminf(1,(from_entry-.75f)/1.75f)):1.f;
 bank_lateral_valid=1;bank_lateral_nx=nx;bank_lateral_nz=nz;
 bank_lateral_x=cx;bank_lateral_z=cz;bank_lateral_radius=radius;
}

static int bank_transit_arrival(FPBankGoal*goal,FPBankTransit*t,FPBankActor*a,const void*path,const void*context,float x,float z,float speed,float*out){
    float dx=goal->arrival[0]-x,dz=goal->arrival[1]-z,n=hypotf(dx,dz);
    if(n<.08f){
        if(t->mode==5){t->mode=3;atomic_fetch_add(&bank_transit_handoffs,1);}
        if(t->mode==3&&t->arrival_attempted&&read_pointer(path,0x40)!=t->arrival_key)t->mode=4;
        if(t->mode==3&&!t->arrival_attempted)
            bank_exit=(FPBankExit){.actor=a,.path=path,.context=context,.endpoint=goal->connection,.goal=goal->goal,.terminal=1};
    }
    if(t->mode==4||(t->mode==3&&t->arrival_attempted)){
        bank_arrival_guard=1;bank_arrival_x=goal->arrival[0];bank_arrival_z=goal->arrival[1];
    }
    out[0]=n>.00001f?speed*dx/n:speed;out[1]=n>.00001f?speed*dz/n:0;out[2]=out[3]=0;
    bank_step_limit=n<.08f?0:n;bank_transit_steering=1;return 1;
}
static const FPRouteEdge*bank_transit_bridge(const FPBankGraph*g,unsigned edge){
    const FPBankEdge*e=&g->edge[edge];
    uint64_t a=g->node[e->a].id,b=g->node[e->b].id;
    for(unsigned i=0;i<g->bridges;i++){
        const FPRouteEdge*r=&g->bridge[i];
        if((r->a==a&&r->b==b)||(r->a==b&&r->b==a))return r;
    }
    return NULL;
}
static int bank_transit_deck_contact(const FPRouteEdge*r,const void*path,float x,float z){
    float y;
    return r&&fp_span_height(&r->span,x,z,-1000000.f,&y)&&fabsf(y-read_float(path,0x38))<=.25f;
}
static int bank_transit_connected_entry(const FPBankGraph*g,const FPBankTransit*t,unsigned edge,
                                        unsigned node,const void*path){
    const FPRouteEdge*next=bank_transit_bridge(g,edge);
    if(!next)return 0;
    const FPBankNode*j=&g->node[node];
    const FPSpan*s=&next->span;
    float y=next->a==j->id?s->ay:s->by;
    if(fabsf(y-j->y)>.25f)return 0;
    const FPRouteEdge*prior=bank_transit_bridge(g,t->edge);
    if(!prior)return fabsf(read_float(path,0x38)-y)<=.5f;
    float prior_y=prior->a==j->id?prior->span.ay:prior->span.by;
    return fabsf(prior_y-y)<=.25f&&
        (t->connected_entry||fabsf(read_float(path,0x38)-y)<=.25f);
}
static int bank_transit_locked(const FPBankGraph*g,FPBankGoal*goal,FPBankTransit*t,FPBankActor*a,const void*path,const void*context,float x,float z,float speed,float*out){
    if(t->edge>=g->edges){t->mode=0;return 0;}
    if(t->goal!=goal->goal){
        t->goal=goal->goal;t->mode=1;t->arrival_attempted=0;t->lateral_valid=0;
        const FPBankEdge*e=&g->edge[t->edge];float total,lateral,at=bank_transit_project(&g->curve[t->edge],x,z,&total,&lateral);
        float fraction=total>.001f?at/total:0;
        float ca=fraction*e->length+goal->distance[e->a],cb=(1-fraction)*e->length+goal->distance[e->b];
        if(!isfinite(fminf(ca,cb))){t->mode=0;return 0;}t->to=cb<ca?e->b:e->a;
    }
    const FPBankEdge*e=&g->edge[t->edge];
    if(t->mode==3||t->mode==4||t->mode==5){
        if(hypotf(x-goal->arrival[0],z-goal->arrival[1])>8.f){t->mode=0;return 0;}
        return bank_transit_arrival(goal,t,a,path,context,x,z,speed,out);
    }
    for(unsigned hops=0;hops<8;hops++){
        e=&g->edge[t->edge];const FPBankCurve*c=&g->curve[t->edge];
        if(c->count<2||c->count>17||(t->to!=e->a&&t->to!=e->b)){t->mode=0;return 0;}
        float projected[4];float total,lateral,at=bank_transit_project_full(c,x,z,&total,&lateral,projected);
        if(!isfinite(at)||!isfinite(lateral)||lateral>8.f||total<.001f){t->mode=0;atomic_fetch_add(&bank_transit_lost,1);return 0;}
        int forward=t->to==e->b;float remaining=forward?total-at:at;
        if(t->edge==goal->edge){
            if(fabsf(at-goal->at)<.20f&&lateral<1.5f){t->mode=5;return bank_transit_arrival(goal,t,a,path,context,x,z,speed,out);}
            float target=at+(goal->at>at?.65f:-.65f);target=goal->at>at?fminf(target,goal->at):fmaxf(target,goal->at);
            float tx,tz;bank_transit_lateral(g,t,goal,at,total,target,x,z,&tx,&tz,projected);float dx=tx-x,dz=tz-z,n=hypotf(dx,dz);
            if(!isfinite(n)||n<.00001f){t->mode=0;return 0;}
            out[0]=speed*dx/n;out[1]=speed*dz/n;out[2]=out[3]=0;bank_step_limit=n;bank_transit_steering=1;atomic_fetch_add(&bank_transit_steps,1);atomic_fetch_add(&bank_corrected,1);return 1;
        }

        if(remaining<.20f&&lateral<=bank_transit_radius(g,t->edge,NULL)+.05f){
            unsigned node=t->to;
            if(goal->distance[node]<.001f){
                t->mode=5;return bank_transit_arrival(goal,t,a,path,context,x,z,speed,out);
            }
            unsigned next=0;int edge=bank_transit_next(g,goal,node,&next);
            if(edge<0){t->mode=0;return 0;}
            t->connected_entry=bank_transit_connected_entry(g,t,(unsigned)edge,node,path);
            t->edge=(unsigned)edge;t->to=next;atomic_fetch_add(&bank_transit_nodes,1);continue;
        }
        float distance=forward?fminf(total,at+.65f):fmaxf(0,at-.65f),tx,tz;
        bank_transit_lateral(g,t,goal,at,total,distance,x,z,&tx,&tz,projected);
        float dx=tx-x,dz=tz-z,n=hypotf(dx,dz);
        if(!isfinite(n)||n<.00001f){t->mode=0;return 0;}
        out[0]=speed*dx/n;out[1]=speed*dz/n;out[2]=out[3]=0;
        bank_step_limit=n;bank_transit_steering=1;atomic_fetch_add(&bank_transit_steps,1);atomic_fetch_add(&bank_corrected,1);return 1;
    }
    /* Eight very short native connections may be consumed in one callback.
       Hold position for this frame rather than falling through to a stale field. */
    out[0]=speed;out[1]=out[2]=out[3]=0;bank_step_limit=0;bank_transit_steering=1;return 1;
}
/* Per-call evidence consumed only after the native pending step is accepted. */
static _Thread_local unsigned bank_support_selected,bank_support_connected_entry;
static _Thread_local FPRouteEdge bank_support_edge;
static void bank_select_support(const FPBankGraph*g,const FPBankTransit*t){
    if(!t||t->mode!=1||t->edge>=g->edges)return;
    const FPRouteEdge*r=bank_transit_bridge(g,t->edge);
    bank_support_selected=1;
    bank_support_connected_entry=t->connected_entry;
    bank_support_edge=r?*r:(FPRouteEdge){0};
}
static void bank_commit_support(void*owner,unsigned row){
    if(!bank_support_selected)return;
    FPGuestContext c={.owner=(uintptr_t)owner,.row=row};
    size_t slot=deck_guest_slot(&c);
    FPDeckGuest state=deck_guest_read(&c,slot);
    state.valid=bank_support_edge.a!=0;
    state.connected_entry=state.valid&&bank_support_connected_entry;
    state.span=bank_support_edge.span;
    state.a=bank_support_edge.a;state.b=bank_support_edge.b;
    state.generation=0; /* Recheck the current span snapshot on consumption. */
    deck_guest_write(slot,state);
}
static int bank_transit_follow(const FPBankGraph*g,FPBankGoal*goal,FPBankActor*a,const void*path,const void*context,float x,float z,float speed,float*out){
    atomic_fetch_add(&bank_transit_calls,1);uint64_t h=bank_transit_hash(a);SRWLOCK*lock=&bank_transit_locks[h&63];
    AcquireSRWLockExclusive(lock);FPBankTransit*t=bank_transit_slot(a,h,0);
    int result=t?bank_transit_locked(g,goal,t,a,path,context,x,z,speed,out):0;if(result==1)bank_select_support(g,t);ReleaseSRWLockExclusive(lock);return result;
}
static int bank_transit_start(const FPBankGraph*g,FPBankGoal*goal,FPBankActor*a,unsigned edge,unsigned to,const void*path,const void*context,float x,float z,float speed,float*out){
    uint64_t h=bank_transit_hash(a);SRWLOCK*lock=&bank_transit_locks[h&63];AcquireSRWLockExclusive(lock);
    FPBankTransit*t=bank_transit_slot(a,h,1);int result=0;
    if(t){t->goal=goal->goal;t->edge=edge;t->to=to;t->mode=1;t->lateral_valid=0;t->connected_entry=bank_transit_deck_contact(bank_transit_bridge(g,edge),path,x,z);atomic_fetch_add(&bank_transit_started,1);result=bank_transit_locked(g,goal,t,a,path,context,x,z,speed,out);if(result==1)bank_select_support(g,t);}
    else atomic_fetch_add(&bank_transit_full,1);
    ReleaseSRWLockExclusive(lock);return result;
}

/* A paused/rejected delta must not release the guest before its terminal
   pending step and refresh have actually run. */
static void bank_transit_commit(const FPBankExit*e,int accepted){
    if(!e->terminal||!e->actor)return;
    uint64_t h=bank_transit_hash(e->actor);SRWLOCK*lock=&bank_transit_locks[h&63];AcquireSRWLockExclusive(lock);
    FPBankTransit*t=bank_transit_slot(e->actor,h,0);
    if(t&&t->mode==3&&t->goal==e->goal){
        t->arrival_attempted=1;t->arrival_key=read_pointer(e->path,0x40);
        if(accepted)t->mode=4;else atomic_fetch_add(&bank_arrival_failed,1);
    }
    ReleaseSRWLockExclusive(lock);
}

/* Keep stock crowd steering on ordinary approaches. Start only on the
   deck or within the final step window of a surveyed bridge junction. */
static int bank_transit_seed(const FPBankGraph*g,FPBankActor*a,const void*path,const void*context,float x,float z,float speed,float*out){
    uint64_t goal=read_pointer(path,0xd0);
    if(a->seed_checked&&a->seed_goal==goal&&hypotf(x-a->seed_x,z-a->seed_z)<1.f)return 0;
    a->seed_checked=1;a->seed_goal=goal;a->seed_x=x;a->seed_z=z;
    unsigned candidates[FP_BANK_EDGES],count=0;float best=INFINITY,chosen_at=0,chosen_total=0;unsigned chosen=0;
    uint64_t common_a=0,common_b=0;
    for(unsigned i=0;i<g->edges;i++){
        const FPBankCurve*c=&g->curve[i];if(c->count<2)continue;
        float total,lateral,at=bank_transit_project(c,x,z,&total,&lateral);
        if(!isfinite(lateral)||lateral>1.25f)continue;
        candidates[count++]=i;const FPBankEdge*e=&g->edge[i];uint64_t na=g->node[e->a].id,nb=g->node[e->b].id;
        if(count==1){common_a=na;common_b=nb;}else{if(common_a!=na&&common_a!=nb)common_a=0;if(common_b!=na&&common_b!=nb)common_b=0;}
        if(lateral<best){best=lateral;chosen=i;chosen_at=at;chosen_total=total;}
    }
    if(!count)return 0;
    if(count>1&&!common_a&&!common_b){atomic_fetch_add(&bank_transit_seed_ambiguous,1);return 0;}
    FPBankGoal*target=bank_goal(g,(void*)read_pointer(context,0xa8),goal);if(!target)return 0;
    unsigned to=0;
    if(count>1){
        int node=-1;
        for(unsigned i=0;i<g->nodes;i++)if((g->node[i].id==common_a||g->node[i].id==common_b)&&hypotf(x-g->node[i].x,z-g->node[i].z)<=1.25f){node=(int)i;break;}
        if(node<0){atomic_fetch_add(&bank_transit_seed_ambiguous,1);return 0;}
        int edge=bank_transit_next(g,target,(unsigned)node,&to);
        if(edge<0){if(target->distance[node]>.001f)return 0;to=(unsigned)node;chosen=candidates[0];}
        else chosen=(unsigned)edge;
    }else{
        const FPBankEdge*e=&g->edge[chosen];float f=chosen_total>.001f?chosen_at/chosen_total:0;
        float ca=f*e->length+target->distance[e->a],cb=(1-f)*e->length+target->distance[e->b];
        if(!isfinite(fminf(ca,cb)))return 0;to=cb<ca?e->b:e->a;
    }
    if(!bank_transit_bridge(g,chosen)){
        if(chosen==target->edge)return 0;
        const FPBankNode*entrance=&g->node[to];
        if(hypotf(x-entrance->x,z-entrance->z)>1.25f)return 0;
        unsigned bridge_end;
        int next=bank_transit_next(g,target,to,&bridge_end);
        if(next<0||!bank_transit_bridge(g,(unsigned)next))return 0;
    }
    atomic_fetch_add(&bank_transit_seeded,1);return bank_transit_start(g,target,a,chosen,to,path,context,x,z,speed,out);
}
