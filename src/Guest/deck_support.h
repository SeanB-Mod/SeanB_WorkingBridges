/* Use recent support and the current span geometry to keep crowd avoidance at deck height. */
static int route_trace_active(void);
static void trace_guest_route(const FPGuestContext*,int,float,float,float,float,unsigned,float,float);
static atomic_uint gyro_height_samples;
static atomic_uint underpass_lift_samples;
static atomic_uint guest_deck_drop_samples;
static void trace_guest_deck_drop(const FPSpanSnapshot*s,const FPGuestContext*c,int parented,
                                  float x,float z,float current,float ground,float result){
    if(!isfinite(current)||current-result<.4f||fabsf(result-ground)>.1f||
       atomic_load(&guest_deck_drop_samples)>=32)return;
    float sx,sz;fp_guest_context_xz(c,parented,&sx,&sz);
    float travel=hypotf(x-sx,z-sz);
    if(!isfinite(travel)||travel>4.f)return;
    for(unsigned i=0;i<s->count;i++){
        float deck;
        if(!cached_span_height(s,i,sx,sz,-1000000.f,&deck)||fabsf(current-deck)>.20f)continue;
        if(atomic_fetch_add(&guest_deck_drop_samples,1)>=32)return;
        const FPSpan*span=&s->spans[i];
        float target_deck;
        int within=cached_span_height(s,i,x,z,-1000000.f,&target_deck);
        char line[340];
        snprintf(line,sizeof(line),
            "GUEST DECK DROP owner=%llx row=%llu parented=%d source=%.3f,%.3f,%.3f target=%.3f,%.3f ground=%.3f result=%.3f in_span=%d span=%.3f,%.3f->%.3f,%.3f\r\n",
            (unsigned long long)c->owner,(unsigned long long)c->row,parented,
            sx,current,sz,x,z,ground,result,within,span->ax,span->az,span->bx,span->bz);
        failure_log_line(line);
        return;
    }
}
/* Track observed deck contact independently of the routing support cache. */
typedef struct {
    uintptr_t owner,row;
    unsigned world;
    ULONGLONG last_deck;
    FPSpan span;
    float x,z;
    unsigned reported;
} FPGuestAvoidanceTrack;
static FPGuestAvoidanceTrack guest_avoidance_tracks[128];
static SRWLOCK guest_avoidance_track_lock=SRWLOCK_INIT;
static atomic_uint guest_avoidance_height_notes;
static size_t guest_avoidance_slot(const FPGuestContext*c){
    return ((c->owner>>4)^(c->row*UINT64_C(11400714819323198485)))&127;
}
static int guest_avoidance_match(const FPGuestAvoidanceTrack*t,const FPGuestContext*c,
                                 unsigned world,ULONGLONG now){
    return t->owner==c->owner&&t->row==c->row&&t->world==world&&
        t->last_deck&&now-t->last_deck<=1500;
}
static int guest_avoidance_was_on_deck(const FPGuestContext*c){
    if(!TryAcquireSRWLockShared(&guest_avoidance_track_lock))return 0;
    int found=guest_avoidance_match(&guest_avoidance_tracks[guest_avoidance_slot(c)],c,
        atomic_load(&guest_graph_world),GetTickCount64());
    ReleaseSRWLockShared(&guest_avoidance_track_lock);
    return found;
}
static void trace_guest_avoidance_height(const FPGuestContext*c,int parented,float current,float ground,float original,float result){
    if(!isfinite(current)||atomic_load(&guest_avoidance_height_notes)>=32)return;
    float x,z;
    fp_guest_context_xz(c,parented,&x,&z);
    if(!isfinite(x)||!isfinite(z))return;
    FPDeckGuest support=deck_guest_read(c,deck_guest_slot(c));
    float deck;
    int supported=support.valid&&fp_span_height(&support.span,x,z,-1000000.f,&deck)&&
        fabsf(current-deck)<=.2f&&deck-ground>=.4f;
    if(!TryAcquireSRWLockExclusive(&guest_avoidance_track_lock))return;
    FPGuestAvoidanceTrack*t=&guest_avoidance_tracks[guest_avoidance_slot(c)];
    unsigned world=atomic_load(&guest_graph_world);
    ULONGLONG now=GetTickCount64();
    int matched=guest_avoidance_match(t,c,world,now);
    int dropped=matched&&!t->reported&&hypotf(x-t->x,z-t->z)<=4.f&&
        fp_span_height(&t->span,x,z,-1000000.f,&deck)&&deck-current>=.4f;
    if(dropped)t->reported=1;
    if(supported&&(!matched||hypotf(x-t->x,z-t->z)>=.15f)){
        unsigned reported=matched?t->reported:0;
        *t=(FPGuestAvoidanceTrack){.owner=c->owner,.row=c->row,.world=world,
            .last_deck=now,.span=support.span,.x=x,.z=z,.reported=reported};
    }
    ReleaseSRWLockExclusive(&guest_avoidance_track_lock);
    if(!dropped||atomic_fetch_add(&guest_avoidance_height_notes,1)>=32)return;
    char line[280];
    snprintf(line,sizeof(line),
        "GUEST AVOIDANCE HEIGHT owner=%llx row=%llu parented=%d xz=%.3f,%.3f live=%.3f deck=%.3f base=%.3f returned=%.3f ground=%.3f support=%u\r\n",
        (unsigned long long)c->owner,(unsigned long long)c->row,parented,x,z,current,deck,original,result,ground,support.valid);
    startup_log_line(line);
}
/* A short interruption in routing support cannot change the surface
   under an actor recently observed on this very deck. */
static float recover_guest_avoidance_deck(const FPSpanSnapshot*s,const FPGuestContext*c,
                                         int parented,float x,float z,float current,
                                         float ground,float result){
    if(!isfinite(current)||fabsf(current-ground)>.25f||fabsf(result-ground)>.1f)return result;
    if(!TryAcquireSRWLockShared(&guest_avoidance_track_lock))return result;
    FPGuestAvoidanceTrack t=guest_avoidance_tracks[guest_avoidance_slot(c)];
    ReleaseSRWLockShared(&guest_avoidance_track_lock);
    if(!guest_avoidance_match(&t,c,atomic_load(&guest_graph_world),GetTickCount64()))return result;
    float sx,sz;
    fp_guest_context_xz(c,parented,&sx,&sz);
    if(!isfinite(sx)||!isfinite(sz)||hypotf(sx-t.x,sz-t.z)>4.f||hypotf(x-sx,z-sz)>2.f)return result;
    for(unsigned i=0;i<s->count;i++){
        const FPSpan*span=&s->spans[i];
        if(memcmp(span,&t.span,6*sizeof(float)))continue;
        float dx=span->bx-span->ax,dz=span->bz-span->az,len=hypotf(dx,dz);
        if(len<=1.5f)continue;
        float along=((x-span->ax)*dx+(z-span->az)*dz)/len;
        float deck;
        if(along>=.75f&&along<=len-.75f&&
           cached_span_height(s,i,x,z,-1000000.f,&deck)&&deck-ground>=.4f)return deck;
    }
    return result;
}
static void remember_root_deck(const FPGuestContext*guest,float x,float z,float current,float ground);

static float guest_sample_impl(const float *xz,void *field,const FPGuestContext *context,int parented){
    float ground=original_sample(xz,field),result=ground;
    const FPSpanSnapshot *snapshot=cached_spans();
    const FPRouteMap *routes=context?guest_routes_for(snapshot):NULL;
    FPRouteGuest *route_state=context?guest_route_state(context):NULL;
    FPRouteChoice choice=guest_route_begin(route_state?route_state->route:0,context?fp_guest_context_y(context,parented):NAN);
    int observe=context&&(atomic_load(&navigation_active)||route_trace_active());FPNavigationGuest event={0};event.min_y=INFINITY;event.max_y=-INFINITY;
    if(observe){event.owner=context->owner;event.row=(unsigned)context->row;event.parented=(unsigned)parented;event.x=xz[0];event.z=xz[1];event.current_y=fp_guest_context_y(context,parented);}
    for(unsigned i=0;i<snapshot->count;i++){
        float y;
        if(cached_span_height(snapshot,i,xz[0],xz[1],ground,&y)){
            if(y>result)result=y;
            if(routes)guest_route_candidate(&choice,routes->route[i],y);
            if(observe){event.min_y=fminf(event.min_y,y);event.max_y=fmaxf(event.max_y,y);if(event.count<4)event.heights[event.count]=y;event.count++;}
        }
    }
    if(route_state){
        float highest=result;
        result=guest_route_finish(&choice,route_state,ground,result);
        FPGuestContext support_context=*context;
        /* Record the support decision only when a guest near terrain is
           about to receive a substantially higher surface. */
        float current=fp_guest_context_y(context,parented);
        int trace_lift=isfinite(current)&&fabsf(current-ground)<=.5f&&highest-current>=1.5f&&
            atomic_load(&underpass_lift_samples)<32;
        FPDeckGuest before={0};
        size_t slot=deck_guest_slot(context);
        if(trace_lift)before=deck_guest_read(context,slot);
        result=guest_deck_select(snapshot,&support_context,parented,xz[0],xz[1],ground,result);

        float unrecovered=result;
        result=recover_guest_avoidance_deck(snapshot,context,parented,xz[0],xz[1],current,ground,result);
        trace_guest_deck_drop(snapshot,context,parented,xz[0],xz[1],current,ground,result);
        trace_guest_avoidance_height(context,parented,current,ground,unrecovered,result);
        if(!parented&&isfinite(current)&&current-ground>=.4f)
            remember_root_deck(context,xz[0],xz[1],current,ground);
        fp_wide_record(FP_WIDE_WALK,context->owner,context->row,xz[0],current,xz[1],ground,result,parented);
        if(trace_lift&&result-current>=1.5f&&atomic_fetch_add(&underpass_lift_samples,1)<32){
            FPDeckGuest after=deck_guest_read(context,slot);
            float sx,sz;fp_guest_context_xz(context,parented,&sx,&sz);
            char line[400];
            snprintf(line,sizeof(line),
                "UNDERPASS LIFT owner=%llx row=%llu parented=%d source=%.3f,%.3f,%.3f target=%.3f,%.3f ground=%.3f returned=%.3f prior=%u:%llu,%llu support=%u:%llu,%llu\r\n",
                (unsigned long long)context->owner,(unsigned long long)context->row,parented,
                sx,current,sz,xz[0],xz[1],ground,result,before.valid,
                (unsigned long long)before.a,(unsigned long long)before.b,after.valid,
                (unsigned long long)after.a,(unsigned long long)after.b);
            startup_log_line(line);
        }
        event.route=route_state->route;
    }
    /* Keep this diagnostic bounded and wait until live movement has started. */
    if(context&&atomic_load(&gyro_guest_samples)>0&&
       fabsf(xz[0]-533.f)<=4.f&&fabsf(xz[1]+852.f)<=5.f&&
       atomic_load(&gyro_height_samples)<128){
        FPDeckGuest support=deck_guest_read(context,deck_guest_slot(context));
        unsigned sample=atomic_fetch_add(&gyro_height_samples,1);
        if(sample<128){
            char line[360];
            unsigned parent_row=UINT32_MAX;
            if(parented&&context->row<65536&&readable((const void*)context->owner,0x2f0)){
                uintptr_t parents=read_pointer((const void*)context->owner,0x2e8);
                const void*entry=(const void*)(parents+context->row*sizeof(unsigned));
                if(parents&&readable(entry,sizeof(unsigned)))parent_row=read_u32(entry,0);
            }
            snprintf(line,sizeof(line),
                "GYRO HEIGHT owner=%llx row=%llu xz=%.3f,%.3f current=%.3f ground=%.3f returned=%.3f support=%u endpoints=%llu,%llu generation=%u parent_row=%u\r\n",
                (unsigned long long)context->owner,(unsigned long long)context->row,
                xz[0],xz[1],fp_guest_context_y(context,parented),ground,result,support.valid,
                (unsigned long long)support.a,(unsigned long long)support.b,snapshot->generation,parent_row);
            startup_log_line(line);
        }
    }
    if(context)trace_guest_route(context,parented,xz[0],xz[1],fp_guest_context_y(context,parented),result,event.count,event.min_y,event.max_y);
    if(FP_PLACEMENT_DIAGNOSTICS&&result>ground&&!first_height_logged&&InterlockedCompareExchange(&first_height_logged,1,0)==0){
        char message[160];snprintf(message,sizeof(message),
            "FP24: first guest height override at XZ %.3f %.3f: %.3f -> %.3f\r\n",xz[0],xz[1],ground,result);
        log_line(message);
    }
    if(observe&&atomic_load(&navigation_active)&&event.count>1&&event.max_y-event.min_y>.001f&&isfinite(event.current_y)&&TryAcquireSRWLockExclusive(&navigation_lock)){
        unsigned same_height=0;
        for(unsigned j=0;j<navigation_guest_count;j++)if(fabsf(navigation_guests[j].current_y-event.current_y)<.1f)same_height++;
        if(navigation_guest_count<32&&same_height<4){event.returned_y=result;navigation_guests[navigation_guest_count++]=event;}
        ReleaseSRWLockExclusive(&navigation_lock);
    }
    return result;
}
static float guest_sample(const float*xz,void*field){return guest_sample_impl(xz,field,NULL,0);}
float fp_guest_context_sample(const float*xz,void*field,const FPGuestContext*context,uintptr_t caller){
    uintptr_t base=guest_context_base;
    if(base&&(caller==base+fp_sites[0]+5||caller==base+fp_sites[1]+5)){
        if(!context||!context->owner||context->row>=UINT32_MAX)
            return guest_sample_impl(xz,field,context,caller==base+fp_sites[0]+5);
        /* Both guarded callers read [RSI+400h] immediately after this call
           to access the row indexed by EBX. The direction writer is keyed
           by that row's owner, not the wrapper held in RSI. */
        FPGuestContext mapped=*context;
        uintptr_t row_owner=read_pointer((const void*)context->owner,0x400);
        if(row_owner)mapped.owner=row_owner;
        if(row_owner&&caller==base+fp_sites[0]+5&&mapped.row<65536){
            uintptr_t parents=read_pointer((const void*)row_owner,0x2e8);
            if(parents){
                unsigned parent=read_u32((const void*)parents,mapped.row*sizeof(unsigned));
                if(parent<65536)mapped.row=parent;
            }
        }
        return guest_sample_impl(xz,field,&mapped,caller==base+fp_sites[0]+5);
    }
    return guest_sample(xz,field);
}
typedef float (*FPGuestAnimationValue)(const void*,const void*);
static FPGuestAnimationValue original_guest_animation_value;
static atomic_uint guest_avoidance_branch_samples;
static float trace_guest_animation_value(const void*animation,const void*input,
                                         const void*wrapper,unsigned particle){
    float value=original_guest_animation_value(animation,input);
    if(value==1.f||!atomic_load(&water_world_active)||
       atomic_load(&guest_avoidance_branch_samples)>=32||
       particle>=65536||!readable(wrapper,0x408))return value;
    uintptr_t transform=read_pointer(wrapper,0x400),rows=read_pointer(wrapper,0x3e0);
    const void*entry=(const void*)(rows+(uintptr_t)particle*4);
    if(!rows||!readable(entry,4)||!readable((const void*)transform,0x318))return value;
    unsigned row=read_u32(entry,0);
    if(row>=65536)return value;
    FPGuestContext c={.owner=transform,.row=row};
    FPDeckGuest support=deck_guest_read(&c,deck_guest_slot(&c));
    int observed=guest_avoidance_was_on_deck(&c);
    if(!support.valid&&!observed){
        uintptr_t parents=read_pointer((const void*)transform,0x2e8);
        const void*parent=(const void*)(parents+(uintptr_t)row*4);
        if(parents&&readable(parent,4)){
            unsigned parent_row=read_u32(parent,0);
            if(parent_row<65536){
                c.row=parent_row;
                support=deck_guest_read(&c,deck_guest_slot(&c));
                observed=guest_avoidance_was_on_deck(&c);
            }
        }
    }
    if((!support.valid&&!observed)||atomic_fetch_add(&guest_avoidance_branch_samples,1)>=32)return value;
    char line[240];
    snprintf(line,sizeof(line),
        "GUEST ANIMATION BYPASS owner=%llx particle=%u row=%llu value=%.4f bridge=%llu,%llu\r\n",
        (unsigned long long)transform,particle,(unsigned long long)c.row,value,
        (unsigned long long)support.a,(unsigned long long)support.b);
    startup_log_line(line);
    return value;
}
