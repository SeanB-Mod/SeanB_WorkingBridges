/* Retain a specific supporting edge, not a whole connected component.
   Actor records survive worker migration. Locks cover numeric copies only;
   no game calls, span scans, allocation or logging occur under these locks. */
typedef struct {
    uintptr_t owner,row;unsigned world,valid,generation,connected_entry;FPSpan span;uint64_t a,b;
} FPDeckGuest;
/* A row collision used to evict the preceding guest on every sample.
   Keep a bounded set per hash, matched by world, owner and row. */
#define FP_DECK_WAYS 4u
static FPDeckGuest deck_guests[8192][FP_DECK_WAYS];
static unsigned char deck_victim[8192];
static SRWLOCK deck_guest_locks[64];
static size_t deck_guest_slot(const FPGuestContext*c){
    return ((c->owner>>4)^(c->row*UINT64_C(11400714819323198485)))&8191;
}
static FPDeckGuest deck_guest_read(const FPGuestContext*c,size_t slot){
    SRWLOCK*lock=&deck_guest_locks[slot&63];AcquireSRWLockShared(lock);
    unsigned world=atomic_load(&guest_graph_world);
    FPDeckGuest state={.owner=c->owner,.row=c->row,.world=world};
    for(unsigned i=0;i<FP_DECK_WAYS;i++){
        const FPDeckGuest *p=&deck_guests[slot][i];
        if(p->valid&&p->owner==c->owner&&p->row==c->row&&p->world==world){
            state=*p;break;
        }
    }
    ReleaseSRWLockShared(lock);
    return state;
}
static void deck_guest_write(size_t slot,FPDeckGuest state){
    SRWLOCK*lock=&deck_guest_locks[slot&63];AcquireSRWLockExclusive(lock);
    unsigned world=atomic_load(&guest_graph_world),empty=FP_DECK_WAYS;
    if(state.world==world){
        for(unsigned i=0;i<FP_DECK_WAYS;i++){
            FPDeckGuest *p=&deck_guests[slot][i];
            if(!p->valid||p->world!=world){if(empty==FP_DECK_WAYS)empty=i;continue;}
            if(p->owner==state.owner&&p->row==state.row){
                *p=state;ReleaseSRWLockExclusive(lock);return;
            }
        }
        /* An unrelated ground guest must never evict a live deck contact. */
        if(state.valid){
            if(empty==FP_DECK_WAYS)empty=deck_victim[slot]++%FP_DECK_WAYS;
            deck_guests[slot][empty]=state;
        }
    }
    ReleaseSRWLockExclusive(lock);
}
typedef struct {unsigned generation,revision;uint64_t a[WB_MAX_SPANS],b[WB_MAX_SPANS];} FPDeckTopology;
static _Thread_local FPDeckTopology deck_topology;
static const FPDeckTopology*deck_topology_for(const FPSpanSnapshot*s){
    FPDeckTopology*t=&deck_topology;unsigned rev=atomic_load(&guest_graph_revision);
    if(t->generation!=s->generation||t->revision!=rev){
        memset(t,0,sizeof(*t));AcquireSRWLockShared(&guest_graph_lock);
        for(unsigned i=0;i<s->count;i++)for(unsigned j=0;j<guest_graph_count;j++)
            if(!memcmp(&s->spans[i],&guest_graph[j].span,sizeof(FPSpan))){
                t->a[i]=guest_graph[j].a;t->b[i]=guest_graph[j].b;break;
            }
        t->revision=atomic_load(&guest_graph_revision);ReleaseSRWLockShared(&guest_graph_lock);
        t->generation=s->generation;
    }return t;
}
/* Shared junction identity is necessary but not sufficient: saved surface
   endpoints must agree in XYZ. A shared graph elsewhere cannot join levels. */
static int deck_endpoint_join(const FPDeckGuest*old,const FPSpan*s,uint64_t a,uint64_t b,float x,float z){
    for(unsigned i=0;i<2;i++)for(unsigned j=0;j<2;j++){
        uint64_t oi=i?old->b:old->a,nj=j?b:a;
        if(!oi||oi!=nj)continue;
        const float*p=(const float*)&old->span+(i?3:0),*q=(const float*)s+(j?3:0);
        if(fabsf(p[0]-q[0])>.02f||fabsf(p[1]-q[1])>.02f||fabsf(p[2]-q[2])>.02f)continue;
        float dx=x-q[0],dz=z-q[2],r=fmaxf(old->span.half_width,s->half_width)+FP_GUEST_EDGE_ALLOWANCE;
        if(dx*dx+dz*dz<=r*r)return 1;
    }
    return 0;
}
/* Acquire support on an inward step from the bank, even if the first
   contact is level with terrain. This does not apply beneath mid-span. */
static int deck_bank_entry(const FPSpan*s,float sx,float sy,float sz,float x,float z){
    float dx=s->bx-s->ax,dz=s->bz-s->az,len=hypotf(dx,dz);
    if(!isfinite(len)||len<.5f||!isfinite(sy))return 0;
    dx/=len;dz/=len;
    for(unsigned end=0;end<2;end++){
        float bx=end?s->bx:s->ax,by=end?s->by:s->ay,bz=end?s->bz:s->az;
        float sign=end?-1.f:1.f;
        float before=sign*((sx-bx)*dx+(sz-bz)*dz);
        float after=sign*((x-bx)*dx+(z-bz)*dz);
        float lateral=fabsf(-(sx-bx)*dz+(sz-bz)*dx);
        if(before>=-1.f&&before<=1.f&&after>=0&&after<=2.f&&after>before+.001f&&
           lateral<=s->half_width&&fabsf(sy-by)<=.20f)return 1;
    }
    return 0;
}
static float guest_deck_select(const FPSpanSnapshot*s,const FPGuestContext*c,int parented,
                               float x,float z,float ground,float baseline){
    size_t slot=deck_guest_slot(c);FPDeckGuest old=deck_guest_read(c,slot);
    if(old.valid&&old.generation!=s->generation){
        unsigned present=0;
        for(unsigned i=0;i<s->count;i++)if(!memcmp(&old.span,&s->spans[i],6*sizeof(float))){present=1;break;}
        old.generation=s->generation;if(!present)old.valid=0;deck_guest_write(slot,old);
    }
    const FPDeckTopology*t=deck_topology_for(s);float current=fp_guest_context_y(c,parented);
    float source_x,source_z;fp_guest_context_xz(c,parented,&source_x,&source_z);
    int chosen=-1,count=0,ambiguous=0,blocked_lift=0;float selected=baseline;
    float best_distance=INFINITY;
    for(unsigned i=0;i<s->count;i++){
        const FPSpan*span=&s->spans[i];float y;
        int entry=!old.valid&&t->a[i]&&t->b[i]&&deck_bank_entry(span,source_x,current,source_z,x,z);
        if(!cached_span_height(s,i,x,z,entry?-1000000.f:ground,&y))continue;count++;
        int same=old.valid&&!memcmp(&old.span,span,6*sizeof(float));
        float source_y;
        /* Match the actor to the deck at its actual position before sampling
           the next position. A sole overhead span is insufficient evidence. */
        int source_matches=isfinite(current)&&
            cached_span_height(s,i,source_x,source_z,-1000000.f,&source_y)&&
            fabsf(current-source_y)<=.02f;
        int eligible=old.valid?(same||deck_endpoint_join(&old,span,t->a[i],t->b[i],x,z)):
            (source_matches||entry);
        /* A crowd update can step clear of the shared cap in one sample.
           Require a live source contact on the previous span and a short
           move onto the new footprint. The same junction and XYZ checks
           still apply. Never bridge a gap using horizontal proximity. */
        if(!eligible&&old.valid&&isfinite(current)&&isfinite(source_x)&&isfinite(source_z)&&
           hypotf(x-source_x,z-source_z)<=2.f&&
           deck_endpoint_join(&old,span,t->a[i],t->b[i],source_x,source_z)){
            float prior_y;
            eligible=fp_span_height(&old.span,source_x,source_z,-1000000.f,&prior_y)&&
                     fabsf(current-prior_y)<=.02f;
        }
        if(!eligible)continue;
        /* A route assignment alone cannot lift a guest standing on terrain
           to a separate surface. Allow the small correction at a deck join. */
        if(!(same&&old.connected_entry)&&isfinite(current)&&fabsf(current-ground)<=.5f&&y-current>=1.5f){
            blocked_lift=1;continue;
        }
        float dx=span->bx-span->ax,dz=span->bz-span->az;
        float along=((x-span->ax)*dx+(z-span->az)*dz)/(dx*dx+dz*dz);
        along=fminf(1.f,fmaxf(0.f,along));
        float ex=x-span->ax-along*dx,ez=z-span->az-along*dz,distance=ex*ex+ez*ez;
        /* Only compare lateral geometry AFTER native endpoint eligibility.
           This permits slopes and turns without choosing a nearest elevation. */
        if(chosen<0||distance<best_distance-1e-5f||
           (same&&fabsf(distance-best_distance)<=1e-5f)){
            chosen=(int)i;selected=y;best_distance=distance;ambiguous=0;
        }else if(!old.valid&&fabsf(distance-best_distance)<=1e-5f&&fabsf(selected-y)>.02f)ambiguous=1;
    }
    if(chosen>=0&&!ambiguous){
        if(!old.valid||memcmp(&old.span,&s->spans[chosen],6*sizeof(float)))old.connected_entry=0;
        old.valid=1;old.generation=s->generation;old.span=s->spans[chosen];old.a=t->a[chosen];old.b=t->b[chosen];
        deck_guest_write(slot,old);return selected;
    }
    if(blocked_lift&&chosen<0){old.valid=0;deck_guest_write(slot,old);return ground;}
    if(!old.valid)return ground;
    if(!count&&!ambiguous){old.valid=0;deck_guest_write(slot,old);return ground;}
    /* No highest/nearest-level fallback at an unrelated crossing. Keeping
       the live Y avoids reintroducing FP174's terrain-height regression. */
    return isfinite(current)?current:baseline;
}
