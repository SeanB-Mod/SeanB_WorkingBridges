/* Select support from the live CivilEng connected component, not max
   elevation of unrelated overlapping bridges. Numeric copies only. */
typedef struct {FPSpan span;uint64_t a,b,route;} FPRouteEdge;
static SRWLOCK guest_graph_lock=SRWLOCK_INIT;
static FPRouteEdge guest_graph[WB_MAX_SPANS];static unsigned guest_graph_count;
static atomic_uint guest_graph_revision=1,guest_graph_world=1;
static void guest_route_reset(void){AcquireSRWLockExclusive(&guest_graph_lock);guest_graph_count=0;atomic_fetch_add(&guest_graph_revision,1);atomic_fetch_add(&guest_graph_world,1);ReleaseSRWLockExclusive(&guest_graph_lock);bank_reset();route_trace_reset();}
static int guest_route_topology(const char*text){
 if(!text||strncmp(text,"FP190 TOPOLOGY\n",15))return 0;
 const char*p=strchr(text,'\n');if(!p)return 0;unsigned count;
 unsigned limit;int consumed=0;
 if(sscanf(p+1,"COUNT %u global_capacity%u%n",&count,&limit,&consumed)!=2||
    p[1+consumed]!='\n'||(limit!=WB_INITIAL_SPANS&&limit!=WB_MAX_SPANS)||count>limit)return 0;
 FPRouteEdge edges[WB_MAX_SPANS]={0};p=strchr(p+1,'\n');if(!p)return 0;p++;
 for(unsigned i=0;i<count;i++){
  unsigned index;unsigned long long id,a,b;
  const char*end=strchr(p,'\n');if(!end)return 0;
  if(sscanf(p,"N %u connection=%llu junctions=%llu,%llu",&index,&id,&a,&b)!=4||index!=i+1||!id||!a||!b)return 0;
  const char*saved=strstr(p,"saved=S ");if(!saved||saved>=end)return 0;FPSpan*s=&edges[i].span;
  if(sscanf(saved+8,"%f %f %f %f %f %f %f",&s->ax,&s->ay,&s->az,&s->bx,&s->by,&s->bz,&s->half_width)!=7)return 0;
  const float*f=(const float*)s;for(unsigned k=0;k<7;k++)if(!isfinite(f[k]))return 0;
  if(s->half_width<=0||s->half_width>20)return 0;
  edges[i].a=a;edges[i].b=b;edges[i].route=a<b?a:b;p=end+1;
 }
 /* Group by shared junction ID. Disjoint sets bound the work to one
    pairwise pass, even for a chain supplied in reverse order. */
 unsigned parent[WB_MAX_SPANS];
 for(unsigned i=0;i<count;i++){
  parent[i]=i;
  for(unsigned j=0;j<i;j++){
   if(edges[i].a!=edges[j].a&&edges[i].a!=edges[j].b&&edges[i].b!=edges[j].a&&edges[i].b!=edges[j].b)continue;
   unsigned a=i,b=j;
   while(a!=parent[a])a=parent[a]=parent[parent[a]];
   while(b!=parent[b])b=parent[b]=parent[parent[b]];
   if(edges[a].route<edges[b].route)parent[b]=a;else parent[a]=b;
  }
 }
 for(unsigned i=0;i<count;i++){
  unsigned root=i;while(parent[root]!=root)root=parent[root];
  edges[i].route=edges[root].route;
 }
 AcquireSRWLockExclusive(&guest_graph_lock);memcpy(guest_graph,edges,count*sizeof(*edges));guest_graph_count=count;atomic_fetch_add(&guest_graph_revision,1);ReleaseSRWLockExclusive(&guest_graph_lock);return 1;
}
typedef struct {unsigned generation,revision;uint64_t route[WB_MAX_SPANS];} FPRouteMap;
static _Thread_local FPRouteMap guest_route_map;
static const FPRouteMap*guest_routes_for(const FPSpanSnapshot*s){
 unsigned revision=atomic_load(&guest_graph_revision);FPRouteMap*m=&guest_route_map;
 if(m->generation!=s->generation||m->revision!=revision){
  memset(m->route,0,sizeof(m->route));AcquireSRWLockShared(&guest_graph_lock);
  for(unsigned i=0;i<s->count;i++)for(unsigned j=0;j<guest_graph_count;j++)if(!memcmp(&s->spans[i],&guest_graph[j].span,sizeof(FPSpan))){m->route[i]=guest_graph[j].route;break;}
  m->revision=atomic_load(&guest_graph_revision);ReleaseSRWLockShared(&guest_graph_lock);m->generation=s->generation;
 }return m;
}
typedef struct {uintptr_t owner,row;unsigned world;uint64_t route;} FPRouteGuest;
/* Worker-local cache avoids hot shared locks; migrating workers bootstrap only
   from an unambiguous component or agreement with the live world elevation. */
static _Thread_local FPRouteGuest guest_route_guests[2048];
static FPRouteGuest*guest_route_state(const FPGuestContext*c){
 size_t slot=((c->owner>>4)^(c->row*UINT64_C(11400714819323198485)))&2047;
 FPRouteGuest*s=&guest_route_guests[slot];unsigned world=atomic_load(&guest_graph_world);
 if(s->owner!=c->owner||s->row!=c->row||s->world!=world)*s=(FPRouteGuest){c->owner,c->row,world,0};return s;
}
typedef struct {uint64_t route,sole,seed;unsigned count,unmapped,mixed,seed_mixed;float matched,sole_y,seed_y,current;} FPRouteChoice;
static FPRouteChoice guest_route_begin(uint64_t route,float current){return(FPRouteChoice){.route=route,.matched=-INFINITY,.sole_y=-INFINITY,.seed_y=-INFINITY,.current=current};}
static void guest_route_candidate(FPRouteChoice*c,uint64_t route,float y){
 c->count++;if(!route){c->unmapped++;return;}
 if(c->route==route)c->matched=fmaxf(c->matched,y);
 if(!c->sole)c->sole=route;else if(c->sole!=route)c->mixed=1;c->sole_y=fmaxf(c->sole_y,y);
 /* Float agreement is used only when there is no retained route: never choose
    the closest level, never impose a maximum bridge slope or height step. */
 if(isfinite(c->current)&&fabsf(c->current-y)<=.002f){
  if(!c->seed)c->seed=route;else if(c->seed!=route)c->seed_mixed=1;c->seed_y=fmaxf(c->seed_y,y);
 }
}
static float guest_route_finish(FPRouteChoice*c,FPRouteGuest*s,float ground,float baseline){
 if(!c->count){s->route=0;return ground;}
 if(c->unmapped)return baseline; /* Preview/unverified topology retains baseline. */
 if(c->route){if(isfinite(c->matched))return c->matched;return baseline;}
 if(!c->mixed&&c->sole){s->route=c->sole;return c->sole_y;}
 if(c->seed&&!c->seed_mixed){s->route=c->seed;return c->seed_y;}
 /* FP190: incomplete route evidence must not introduce ground walking.
    Native route switching remains unresolved; retain pre-trial fallback. */
 return baseline;
}
