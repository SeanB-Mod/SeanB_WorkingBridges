/* Guest bank selection preserves the flow key and channel.
   The native destination remains untouched. Geometric crossings never create
   graph edges. Endpoint choice uses a bounded, destination-keyed graph solve.
   No timers, heap allocation, memory-region queries or file logging. */
#define FP_BANK_NODES (2*FP_BANK_EDGES)
#define FP_BANK_EDGES (2*WB_MAX_SPANS)
typedef struct {uint64_t id;float x,y,z;} FPBankNode;
typedef struct {uint64_t id;unsigned a,b;float length;} FPBankEdge;
typedef struct {unsigned count;float p[17][2];} FPBankCurve;
typedef struct {
    unsigned revision,world,nodes,edges,bridges,valid;
    FPBankNode node[FP_BANK_NODES];FPBankEdge edge[FP_BANK_EDGES];
    FPRouteEdge bridge[WB_MAX_SPANS];FPBankCurve curve[FP_BANK_EDGES];unsigned curves_valid,widths_valid;float widths[FP_BANK_EDGES];
} FPBankGraph;
static FPBankGraph bank_graph;
static SRWLOCK bank_graph_lock=SRWLOCK_INIT;
static atomic_uint bank_revision=1;
static _Thread_local FPBankGraph bank_snapshot;
typedef unsigned *(*FPBankRowLookup)(void*,unsigned*,uint64_t);
static FPBankRowLookup bank_row_lookup;
__declspec(dllexport) atomic_uint bank_calls,bank_corrected,bank_ambiguous,bank_no_goal,bank_no_graph,bank_solves,bank_goal_lookups,bank_end_passthrough;
typedef struct {
    atomic_uint ready;unsigned world,row;uint64_t entity,goal,route;
    float x,z,deck,input[2],output[2];
} FPBankEvidence;
__declspec(dllexport) FPBankEvidence bank_evidence[64];
__declspec(dllexport) atomic_uint bank_evidence_count;
static void bank_reset(void){
    AcquireSRWLockExclusive(&bank_graph_lock);bank_graph.valid=0;atomic_fetch_add(&bank_revision,1);ReleaseSRWLockExclusive(&bank_graph_lock);
}
static int bank_node(FPBankGraph*g,uint64_t id,float x,float y,float z){
    if(!id||!isfinite(x)||!isfinite(y)||!isfinite(z)||fabsf(x)>100000||fabsf(y)>100000||fabsf(z)>100000)return -1;
    for(unsigned i=0;i<g->nodes;i++)if(g->node[i].id==id){
        FPBankNode*p=&g->node[i];return fabsf(p->x-x)<.001f&&fabsf(p->y-y)<.001f&&fabsf(p->z-z)<.001f?(int)i:-1;
    }
    if(g->nodes==FP_BANK_NODES)return -1;
    unsigned i=g->nodes++;g->node[i]=(FPBankNode){id,x,y,z};return (int)i;
}
static int bank_parse(const char*text,FPBankGraph *g){
    const char*p=strstr(text,"\nNETWORK v1\n");
    if(!p){bank_reset();return 0;}p+=12;int complete=0;
    while(*p){
        const char*end=strchr(p,'\n');if(!end)break;
        if(!strncmp(p,"NETWORK_END ",12)){
            unsigned expected;int used=0;
            complete=sscanf(p,"NETWORK_END complete %u%n",&expected,&used)==1&&p+used==end&&expected==g->edges;break;
        }
        unsigned long long id,a,b;float x,y,z,u,v,w,length;int used=0;
        if(g->edges==FP_BANK_EDGES||sscanf(p,"E %llu %llu %llu %f %f %f %f %f %f %f%n",&id,&a,&b,&x,&y,&z,&u,&v,&w,&length,&used)!=10||p+used!=end||a==b||!isfinite(length)||length<=0||length>100000)break;
        int ai=bank_node(g,a,x,y,z),bi=bank_node(g,b,u,v,w);if(ai<0||bi<0)break;
        int duplicate=0;for(unsigned i=0;i<g->edges;i++)if(g->edge[i].id==id)duplicate=1;
        if(!id||duplicate)break;
        g->edge[g->edges++]=(FPBankEdge){id,(unsigned)ai,(unsigned)bi,length};p=end+1;
    }
    if(!complete||!g->edges){bank_reset();return 0;}
    AcquireSRWLockShared(&guest_graph_lock);
    g->bridges=guest_graph_count;memcpy(g->bridge,guest_graph,g->bridges*sizeof(FPRouteEdge));
    ReleaseSRWLockShared(&guest_graph_lock);
    /* Reject stale or incomplete surveys: every saved bridge endpoint must
       exist at its saved height, and the actual connection must be present. */
    for(unsigned i=0;i<g->bridges;i++){
        FPRouteEdge*e=&g->bridge[i];int a=-1,b=-1;
        for(unsigned j=0;j<g->nodes;j++){if(g->node[j].id==e->a)a=(int)j;if(g->node[j].id==e->b)b=(int)j;}
        if(a<0||b<0){bank_reset();return 0;}
        FPBankNode*na=&g->node[a],*nb=&g->node[b];FPSpan*s=&e->span;
        if(fabsf(na->x-s->ax)>.02f||fabsf(na->y-s->ay)>.02f||fabsf(na->z-s->az)>.02f||fabsf(nb->x-s->bx)>.02f||fabsf(nb->y-s->by)>.02f||fabsf(nb->z-s->bz)>.02f){bank_reset();return 0;}
        int found=0;for(unsigned j=0;j<g->edges;j++)if((g->edge[j].a==(unsigned)a&&g->edge[j].b==(unsigned)b)||(g->edge[j].b==(unsigned)a&&g->edge[j].a==(unsigned)b))found=1;
        if(!found){bank_reset();return 0;}
    }
    /* Optional bounded geometry section. Only a complete, endpoint-checked
       native survey enables guidance on ordinary/curved bank connections. */
    const char*cp=strstr(text,"\nCURVES v1\n");
    if(cp){cp+=11;unsigned curves=0;int good=0;
        while(*cp){const char*end=strchr(cp,'\n');if(!end)break;
            if(!strncmp(cp,"CURVES_END ",11)){unsigned expected;int used=0;
                good=sscanf(cp,"CURVES_END complete %u%n",&expected,&used)==1&&cp+used==end&&expected==g->edges&&curves==g->edges;break;}
            if(!strncmp(cp,"L ",2)){
                unsigned long long id;int used=0,ei=-1;
                if(sscanf(cp,"L %llu%n",&id,&used)!=1||cp+used!=end)break;
                for(unsigned i=0;i<g->edges;i++)if(g->edge[i].id==id)ei=(int)i;
                if(ei<0||g->curve[ei].count)break;
                const FPBankEdge*e=&g->edge[ei];const FPBankNode*a=&g->node[e->a],*b=&g->node[e->b];
                g->curve[ei]=(FPBankCurve){.count=2,.p={{a->x,a->z},{b->x,b->z}}};curves++;cp=end+1;continue;
            }
            unsigned long long id;unsigned count;int used=0,ei=-1;
            if(sscanf(cp,"C %llu %u%n",&id,&count,&used)!=2||count<2||count>17)break;
            for(unsigned i=0;i<g->edges;i++)if(g->edge[i].id==id)ei=(int)i;
            if(ei<0||g->curve[ei].count)break;
            FPBankCurve*c=&g->curve[ei];const char*q=cp+used;int valid=1;
            for(unsigned i=0;i<count;i++)for(unsigned k=0;k<2;k++){
                char*next;float v=strtof(q,&next);if(next==q||next>end||!isfinite(v)||fabsf(v)>100000){valid=0;break;}c->p[i][k]=v;q=next;
            }
            if(!valid||q!=end)break;
            const FPBankEdge*e=&g->edge[ei];const FPBankNode*a=&g->node[e->a],*b=&g->node[e->b];
            if(hypotf(c->p[0][0]-a->x,c->p[0][1]-a->z)>.25f||hypotf(c->p[count-1][0]-b->x,c->p[count-1][1]-b->z)>.25f)break;
            float arc=0;for(unsigned i=1;i<count;i++)arc+=hypotf(c->p[i][0]-c->p[i-1][0],c->p[i][1]-c->p[i-1][1]);
            if(!isfinite(arc)||arc<.001f||arc>e->length*1.1f+.5f)break;
            c->count=count;curves++;cp=end+1;
        }g->curves_valid=(unsigned)good;
    }
    /* Optional API-reported width section. Missing/invalid widths disable
       vehicle graph planning without changing existing guest readiness. */
    const char*wp=strstr(text,"\nWIDTHS v1\n");
    if(wp){wp+=11;unsigned count=0;unsigned char seen[FP_BANK_EDGES]={0};
        while(*wp){const char*end=strchr(wp,'\n');if(!end)break;
            if(!strncmp(wp,"WIDTHS_END ",11)){unsigned expected;char status[16]={0};int used=0;g->widths_valid=sscanf(wp,"WIDTHS_END %15s %u%n",status,&expected,&used)==2&&wp+used==end&&expected==count&&count>0&&((!strcmp(status,"complete")&&count==g->edges)||(!strcmp(status,"partial")&&count<g->edges));break;}
            unsigned long long id;float width;int used=0,edge=-1;
            if(sscanf(wp,"W %llu %f%n",&id,&width,&used)!=2||wp+used!=end||!isfinite(width)||width<2||width>40)break;
            for(unsigned i=0;i<g->edges;i++)if(g->edge[i].id==id)edge=(int)i;
            if(edge<0||seen[edge])break;seen[edge]=1;g->widths[edge]=width;count++;wp=end+1;
        }
    }
    if(g->widths_valid)for(unsigned i=0;i<g->bridges;i++)for(unsigned j=0;j<g->edges;j++)if((g->node[g->edge[j].a].id==g->bridge[i].a&&g->node[g->edge[j].b].id==g->bridge[i].b)||(g->node[g->edge[j].a].id==g->bridge[i].b&&g->node[g->edge[j].b].id==g->bridge[i].a))if(g->widths[j]>0&&fabsf(g->widths[j]-g->bridge[i].span.half_width*2)>.02f)g->widths[j]=0;
    g->world=atomic_load(&guest_graph_world);g->valid=1;
    AcquireSRWLockExclusive(&bank_graph_lock);
    if(!memcmp(&bank_graph,g,sizeof(*g))){ReleaseSRWLockExclusive(&bank_graph_lock);return 1;}
    bank_graph=*g;atomic_fetch_add(&bank_revision,1);ReleaseSRWLockExclusive(&bank_graph_lock);return 1;
}
/* This is a layout publication, never a per-guest allocation. */
static int bank_publish(const char*text){
    FPBankGraph *graph=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(*graph));
    if(!graph)return 0;
    int result=bank_parse(text,graph);
    HeapFree(GetProcessHeap(),0,graph);
    return result;
}
static const FPBankGraph*bank_layout(void){
    unsigned revision=atomic_load(&bank_revision);
    if(bank_snapshot.revision!=revision){AcquireSRWLockShared(&bank_graph_lock);bank_snapshot=bank_graph;bank_snapshot.revision=atomic_load(&bank_revision);ReleaseSRWLockShared(&bank_graph_lock);}
    return &bank_snapshot;
}
/* Audited native CalculateWorldTransform path: 4922c0 resolves entity->row;
   4947f0 reads quaternion/position at310 and parent row at2e8. Lookup is called
   once per cached destination, never once per guest/frame. */
static int bank_goal_position(void*transform,uint64_t entity,float position[3]){
    if(!transform||!bank_row_lookup||!entity)return 0;
    unsigned row=UINT32_MAX;bank_row_lookup(transform,&row,entity);atomic_fetch_add(&bank_goal_lookups,1);
    uintptr_t parents=read_pointer(transform,0x2e8),poses=read_pointer(transform,0x310);
    if(row==UINT32_MAX||parents<65536||poses<65536)return 0;
    float v[3]={0};unsigned seen[16],depth=0;
    while(row!=UINT32_MAX&&depth<16){
        if(row>=1048576)return 0;
        for(unsigned i=0;i<depth;i++)if(seen[i]==row)return 0;seen[depth++]=row;
        float f[8];memcpy(f,(void*)(poses+(uintptr_t)row*32),32);
        for(unsigned i=0;i<7;i++)if(!isfinite(f[i]))return 0;
        float x=f[0],y=f[1],z=f[2],w=f[3],norm=x*x+y*y+z*z+w*w;
        if(fabsf(norm-1.f)>.001f)return 0;
        float uv[3]={y*v[2]-z*v[1],z*v[0]-x*v[2],x*v[1]-y*v[0]};
        float uuv[3]={y*uv[2]-z*uv[1],z*uv[0]-x*uv[2],x*uv[1]-y*uv[0]};
        for(unsigned i=0;i<3;i++)v[i]+=2*(w*uv[i]+uuv[i])+f[i+4];
        row=read_u32((void*)parents,(uintptr_t)row*4);
    }
    if(row!=UINT32_MAX)return 0;
    for(unsigned i=0;i<3;i++){if(!isfinite(v[i])||fabsf(v[i])>100000)return 0;position[i]=v[i];}return 1;
}
typedef struct {uintptr_t transform;uint64_t goal;unsigned revision,world,valid;float position[3],distance[FP_BANK_NODES];unsigned next_edge[FP_BANK_NODES];unsigned edge;float at,total,arrival[2];uint64_t connection;} FPBankGoal;
static _Thread_local FPBankGoal bank_goals[32];
static float bank_transit_project(const FPBankCurve*,float,float,float*,float*);
static void bank_transit_point(const FPBankCurve*,float,float*,float*);
static FPBankGoal*bank_goal(const FPBankGraph*g,void*transform,uint64_t entity){
    FPBankGoal*c=NULL;unsigned start=(unsigned)((entity^(entity>>17))&31);
    /* Never evict a live destination and trigger repeated solves when many
       buildings hash to one slot. Full cache means stock passthrough. */
    for(unsigned i=0;i<32;i++){
        FPBankGoal*slot=&bank_goals[(start+i)&31];
        if(slot->goal==entity&&slot->transform==(uintptr_t)transform&&slot->world==g->world&&slot->revision==g->revision)return slot->valid?slot:NULL;
        if(!c&&(slot->world!=g->world||slot->revision!=g->revision||!slot->goal))c=slot;
    }
    if(!c)return NULL;
    *c=(FPBankGoal){.goal=entity,.transform=(uintptr_t)transform,.world=g->world,.revision=g->revision,.edge=UINT32_MAX};
    float p[3];if(!bank_goal_position(transform,entity,p))return NULL;
    memcpy(c->position,p,sizeof(p));
    unsigned char visited[FP_BANK_NODES]={0};
    for(unsigned i=0;i<g->nodes;i++){c->distance[i]=INFINITY;c->next_edge[i]=UINT32_MAX;}
    if(g->curves_valid){
        float best=1600.f;unsigned chosen=UINT32_MAX;float chosen_at=0,chosen_total=0,px=0,pz=0;uint64_t common=0;int ambiguous=0;
        for(unsigned i=0;i<g->edges;i++){
            const FPBankEdge*e=&g->edge[i];const FPBankCurve*curve=&g->curve[i];if(curve->count<2)continue;
            float total,lateral,at=bank_transit_project(curve,p[0],p[2],&total,&lateral);if(total<.001f||!isfinite(lateral))continue;
            float fraction=at/total,y=g->node[e->a].y+fraction*(g->node[e->b].y-g->node[e->a].y);
            if(fabsf(y-p[1])>.25f)continue;
            uint64_t junction=at<.05f?g->node[e->a].id:total-at<.05f?g->node[e->b].id:0;
            float d=lateral*lateral;
            if(d<best){
                if(chosen!=UINT32_MAX&&sqrtf(best)-lateral<.05f){if(!junction||junction!=common)ambiguous=1;}
                else ambiguous=0;
                best=d;chosen=i;chosen_at=at;chosen_total=total;common=junction;
                bank_transit_point(curve,at,&px,&pz);
            }else if(chosen!=UINT32_MAX&&lateral-sqrtf(best)<.05f&&(!junction||junction!=common))ambiguous=1;
        }
        if(chosen==UINT32_MAX||ambiguous)return NULL;
        const FPBankEdge*e=&g->edge[chosen];float fraction=chosen_at/chosen_total;
        c->edge=chosen;c->connection=e->id;c->at=chosen_at;c->total=chosen_total;
        /* The actual entrance may sit slightly to the side of its native path.
           Keep the final leg within a narrow path-width-sized region. */
        c->arrival[0]=best<=2.25f?p[0]:px;c->arrival[1]=best<=2.25f?p[2]:pz;
        c->distance[e->a]=fraction*e->length;c->distance[e->b]=(1-fraction)*e->length;
        c->next_edge[e->a]=c->next_edge[e->b]=chosen;
    }else{
        /* Preserve legacy behaviour if no complete curve survey is available. */
        int anchor=-1;float first=1600.f,second=INFINITY;
        for(unsigned i=0;i<g->nodes;i++){
            const FPBankNode*n=&g->node[i];if(fabsf(n->y-p[1])>.25f)continue;
            float dx=n->x-p[0],dy=n->y-p[1],dz=n->z-p[2],d=dx*dx+dy*dy+dz*dz;
            if(d<first){second=first;first=d;anchor=(int)i;}else if(d<second)second=d;
        }
        if(anchor<0||sqrtf(second)-sqrtf(first)<.05f)return NULL;
        c->distance[anchor]=0;c->arrival[0]=p[0];c->arrival[1]=p[2];
    }
    for(unsigned pass=0;pass<g->nodes;pass++){
        int best=-1;float cost=INFINITY;
        for(unsigned i=0;i<g->nodes;i++)if(!visited[i]&&c->distance[i]<cost){best=(int)i;cost=c->distance[i];}
        if(best<0)break;visited[best]=1;
        for(unsigned i=0;i<g->edges;i++){
            const FPBankEdge*e=&g->edge[i];int other=e->a==(unsigned)best?(int)e->b:e->b==(unsigned)best?(int)e->a:-1;
            if(other>=0&&cost+e->length<c->distance[other]){c->distance[other]=cost+e->length;c->next_edge[other]=i;}
        }
    }
    c->valid=1;atomic_fetch_add(&bank_solves,1);return c;
}
typedef struct {uintptr_t owner,context;uint64_t entity,route;unsigned row,world,revision;uint64_t exit_endpoint,exit_goal,seed_goal;float seed_x,seed_z;unsigned seed_checked;} FPBankActor;
static _Thread_local FPBankActor bank_actors[8192];
/* Request a native local-field refresh only at a real bridge-to-bank
   endpoint. The live call frame is consumed immediately, never retained. */
typedef struct {FPBankActor*actor;const void*path;const void*context;uint64_t endpoint,goal;float x,z,ux,uz;unsigned terminal;} FPBankExit;
static _Thread_local FPBankExit bank_exit;

static _Thread_local unsigned bank_lateral_valid;
static _Thread_local float bank_lateral_nx,bank_lateral_nz,bank_lateral_x,bank_lateral_z,bank_lateral_radius,bank_lateral_native_weight;
static _Thread_local unsigned bank_allow_transit,bank_transit_steering,bank_arrival_guard;
static _Thread_local float bank_step_limit,bank_arrival_x,bank_arrival_z;
static int bank_transit_has(const FPBankGraph*,const FPBankActor*);
static int bank_transit_seed(const FPBankGraph*,FPBankActor*,const void*,const void*,float,float,float,float*);
static int bank_transit_follow(const FPBankGraph*,FPBankGoal*,FPBankActor*,const void*,const void*,float,float,float,float*);
static int bank_transit_start(const FPBankGraph*,FPBankGoal*,FPBankActor*,unsigned,unsigned,const void*,const void*,float,float,float,float*);
/* A surveyed lower path can occupy the same XZ corridor as a deck. */
static int bank_has_lower_path(const FPBankGraph*g,const FPRouteEdge*b,float x,float y,float z,float deck){
    if(!g->curves_valid||!isfinite(y)||deck-y<1.5f)return 0;
    for(unsigned i=0;i<g->edges;i++){
        const FPBankEdge*e=&g->edge[i];const FPBankCurve*c=&g->curve[i];
        const FPBankNode*a=&g->node[e->a],*end=&g->node[e->b];
        if(c->count<2||a->id==b->a||a->id==b->b||end->id==b->a||end->id==b->b)continue;
        if(y<fminf(a->y,end->y)-.5f||y>fmaxf(a->y,end->y)+.5f)continue;
        float total,lateral,at=bank_transit_project(c,x,z,&total,&lateral);
        float radius=g->widths_valid&&g->widths[i]>0?g->widths[i]*.5f+FP_GUEST_EDGE_ALLOWANCE:1.25f;
        if(total>.001f&&lateral<=radius&&fabsf(y-(a->y+(end->y-a->y)*(at/total)))<=.5f)return 1;
    }
    return 0;
}
static int bank_direction(void*owner,unsigned row,const float*input,const void*path,const void*context,float out[4]){
    bank_exit=(FPBankExit){0};bank_lateral_valid=0;bank_transit_steering=0;bank_arrival_guard=0;bank_step_limit=INFINITY;
    atomic_fetch_add(&bank_calls,1);
    const FPBankGraph*g=bank_layout();
    if(!g->valid||g->world!=atomic_load(&guest_graph_world)){atomic_fetch_add(&bank_no_graph,1);return 0;}
    if(!path||!context||!input||read_pointer(context,0x190)!=(uintptr_t)owner||read_u32(path,0x2c)!=row)return 0;
    /* Only PeopleOnPath; preserve native waits, arrivals, other profiles. */
    if(*((const unsigned char*)path+0xb8)!=14)return 0;
    /* FP195: cached flow velocity approaches zero at the wrong tile exit.
       Use the native preferred walk speed only for active PeopleOnPath travel.
       Disabled particles, non-travel states and zero preferred speed remain
       native. Pause/time scaling are additionally gated by the native delta. */
    if(read_u32(path,0xbc)!=4||row>=read_u32(owner,0x2f4))return 0;
    uintptr_t speeds=read_pointer(owner,0x488),disabled=read_pointer(owner,0x480);
    if(speeds<65536||disabled<65536||*((const unsigned char*)disabled+row))return 0;
    float speed=read_float((void*)speeds,(uintptr_t)row*4);if(!isfinite(speed)||speed<.001f||speed>5)return 0;
    float x=read_float(path,0x34),z=read_float(path,0x3c);if(!isfinite(x)||!isfinite(z))return 0;
    uint64_t entity=read_pointer((const char*)path-16,0),goal=read_pointer(path,0xd0);if(!entity||!goal)return 0;
    FPBankActor*a=&bank_actors[(entity^(row*UINT64_C(11400714819323198485)))&8191];
    if(a->entity!=entity||a->owner!=(uintptr_t)owner||a->context!=(uintptr_t)context||a->row!=row||a->world!=g->world||a->revision!=g->revision)
        *a=(FPBankActor){.owner=(uintptr_t)owner,.context=(uintptr_t)context,.entity=entity,.row=row,.world=g->world,.revision=g->revision};
    if(bank_allow_transit&&g->curves_valid&&bank_transit_has(g,a)){
        FPBankGoal*t=bank_goal(g,(void*)read_pointer(context,0xa8),goal);
        if(t){int active=bank_transit_follow(g,t,a,path,context,x,z,speed,out);if(active)return active==1;}
    }
    uint64_t sole=0;int mixed=0,eligible=0,lower_path=0;float along[WB_MAX_SPANS]={0},lateral[WB_MAX_SPANS]={0};unsigned char inside[WB_MAX_SPANS]={0};
    for(unsigned i=0;i<g->bridges;i++){
        const FPSpan*s=&g->bridge[i].span;float dx=s->bx-s->ax,dz=s->bz-s->az,l2=dx*dx+dz*dz;
        if(!isfinite(l2)||l2<.25f)continue;
        float t=((x-s->ax)*dx+(z-s->az)*dz)/l2,clamped=fmaxf(0,fminf(1,t));
        float ex=x-s->ax-clamped*dx,ez=z-s->az-clamped*dz,radius=s->half_width+FP_GUEST_EDGE_ALLOWANCE;
        if(ex*ex+ez*ez>radius*radius)continue;
        if(!a->route&&bank_has_lower_path(g,&g->bridge[i],x,read_float(path,0x38),z,s->ay+(s->by-s->ay)*clamped)){
            lower_path=1;continue;
        }
        inside[i]=1;along[i]=clamped;lateral[i]=ex*ex+ez*ez;
        uint64_t route=g->bridge[i].route;if(!sole)sole=route;else if(sole!=route)mixed=1;
        if(a->route==route)eligible++;
    }
    if(!sole){
        a->route=0;
        if(!lower_path&&bank_allow_transit&&g->curves_valid){int seeded=bank_transit_seed(g,a,path,context,x,z,speed,out);return seeded==1;}
        return 0;
    }
    if(a->route&&!eligible){a->route=0;return 0;}
    if(!a->route){if(mixed){atomic_fetch_add(&bank_ambiguous,1);return 0;}a->route=sole;}
    FPBankGoal*target=bank_goal(g,(void*)read_pointer(context,0xa8),goal);
    if(!target){atomic_fetch_add(&bank_no_goal,1);return 0;}
    int chosen=-1,toward_b=0;float best=INFINITY,best_lateral=INFINITY;
    for(unsigned i=0;i<g->bridges;i++)if(inside[i]&&g->bridge[i].route==a->route){
        const FPRouteEdge*b=&g->bridge[i];int ai=-1,bi=-1;
        for(unsigned j=0;j<g->nodes;j++){if(g->node[j].id==b->a)ai=(int)j;if(g->node[j].id==b->b)bi=(int)j;}
        if(ai<0||bi<0)continue;
        float length=hypotf(b->span.bx-b->span.ax,b->span.bz-b->span.az);
        float ca=along[i]*length+target->distance[ai],cb=(1-along[i])*length+target->distance[bi];
        float cost=fminf(ca,cb);if(!isfinite(cost))continue;
        if(chosen<0||lateral[i]<best_lateral-.01f||(fabsf(lateral[i]-best_lateral)<=.01f&&cost<best)){
            chosen=(int)i;toward_b=cb<ca;best=cost;best_lateral=lateral[i];
        }
    }
    if(chosen<0)return 0;
    if(bank_allow_transit&&g->curves_valid){
        const FPRouteEdge*b=&g->bridge[chosen];
        for(unsigned i=0;i<g->edges;i++){
            const FPBankEdge*e=&g->edge[i];uint64_t na=g->node[e->a].id,nb=g->node[e->b].id;
            if((na==b->a&&nb==b->b)||(na==b->b&&nb==b->a)){
                uint64_t end=toward_b?b->b:b->a;unsigned to=na==end?e->a:e->b;
                int active=bank_transit_start(g,target,a,i,to,path,context,x,z,speed,out);if(active)return active==1;break;
            }
        }
    }

    const FPSpan*s=&g->bridge[chosen].span;float dx=s->bx-s->ax,dz=s->bz-s->az,length=hypotf(dx,dz),sign=toward_b?1.f:-1.f;
    float remaining=(toward_b?1-along[chosen]:along[chosen])*length;
    if(remaining>4.f){a->exit_endpoint=0;a->exit_goal=0;}
    /* Continue through actual connected endpoints. Giving stock control back
       1.25m BEFORE the endpoint caused a repeated turn-back in FP194. */
    if(remaining<1.25f){
        uint64_t endpoint=toward_b?g->bridge[chosen].b:g->bridge[chosen].a;int node=-1,next=-1;float next_cost=INFINITY;
        for(unsigned i=0;i<g->nodes;i++)if(g->node[i].id==endpoint){node=(int)i;break;}
        if(node<0)return 0;
        for(unsigned i=0;i<g->edges;i++){
            const FPBankEdge*e=&g->edge[i];int other=e->a==(unsigned)node?(int)e->b:e->b==(unsigned)node?(int)e->a:-1;
            if(other<0||target->distance[other]>=target->distance[node]-.001f)continue;
            float cost=target->distance[other]+e->length;
            if(cost<=target->distance[node]+.05f&&cost<next_cost){next=other;next_cost=cost;}
        }
        float tx,tz;
        if(next>=0){
            float nx=g->node[next].x-g->node[node].x,nz=g->node[next].z-g->node[node].z,nl=hypotf(nx,nz);
            if(nl<.01f)return 0;
            float lookahead=fminf(4.f,nl);tx=g->node[node].x+nx/nl*lookahead;tz=g->node[node].z+nz/nl*lookahead;
            int bridge_next=0;
            for(unsigned j=0;j<g->bridges;j++){
                const FPRouteEdge*b=&g->bridge[j];
                if((b->a==endpoint&&b->b==g->node[next].id)||(b->b==endpoint&&b->a==g->node[next].id))bridge_next=1;
            }
            if(!bridge_next&&(a->exit_endpoint!=endpoint||a->exit_goal!=goal))
                bank_exit=(FPBankExit){a,path,context,endpoint,goal,g->node[node].x,g->node[node].z,nx/nl,nz/nl,0};

        }else{tx=target->position[0];tz=target->position[2];}
        float vx=tx-x,vz=tz-z,n=hypotf(vx,vz);
        if(!isfinite(n)||n<1.f){atomic_fetch_add(&bank_end_passthrough,1);return 0;}
        out[0]=speed*vx/n;out[1]=speed*vz/n;out[2]=out[3]=0;atomic_fetch_add(&bank_corrected,1);return 1;
    }
    float px=s->ax+along[chosen]*dx,pz=s->az+along[chosen]*dz;
    float side=(-(x-px)*dz+(z-pz)*dx)/length,radius=fmaxf(0,s->half_width-FP_GUEST_WALK_INSET),error=fmaxf(-radius,fminf(radius,side))-side;
    float vx=sign*dx/length*4.f-dz/length*error*.35f,vz=sign*dz/length*4.f+dx/length*error*.35f,n=hypotf(vx,vz);
    if(!isfinite(n)||n<.001f)return 0;
    out[0]=speed*vx/n;out[1]=speed*vz/n;out[2]=out[3]=0;
    atomic_fetch_add(&bank_corrected,1);
    /* Only actual overlaps fill this small evidence buffer, so startup waits
       cannot exhaust it. Counters continue; file logging never runs here. */
    if(mixed&&atomic_load(&bank_evidence_count)<64){
        unsigned index=atomic_fetch_add(&bank_evidence_count,1);
        if(index<64){
            FPBankEvidence*e=&bank_evidence[index];e->world=g->world;e->row=row;e->entity=entity;e->goal=goal;e->route=a->route;
            e->x=x;e->z=z;e->deck=s->ay+along[chosen]*(s->by-s->ay);
            memcpy(e->input,input,8);memcpy(e->output,out,8);atomic_store_explicit(&e->ready,1,memory_order_release);
        }
    }
    return 1;
}
