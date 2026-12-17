/* Resolve competing commands and publish only within the matching native route context. */
/* Use the stock publisher only with its original route context. The
   publisher reads the first and last regional keys from this ring. */
/* Keep the verified route when the observed same-bank behavior input
   offers a competing destination while that exact route is still active. */
static int dino_keep_verified_crossing(void *dispatcher,uint64_t actor,const float *position,int near_pose){
    if(!actor||(actor!=atomic_load(&dino_crossing_actor)&&
                actor!=atomic_load(&dino_preparing_crossing_actor))||!readable(position,3*sizeof(float))||
       !TryAcquireSRWLockShared(&dino_crossing_candidate_lock))return 0;
    const FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoMoveContext move;
    const FPSpanSnapshot *snapshot=cached_spans();
    int keep=0;
    const int preparing=candidate->state>=FP_DINO_CROSSING_OFFERED&&
        candidate->state<=FP_DINO_CROSSING_PREPARED&&!candidate->proof_nodes_only&&
        offer->move.bridge_entrance&&
        (LONG)(GetTickCount()-candidate->deadline)<0;
    if((preparing||candidate->state==FP_DINO_CROSSING_PUBLISHED)&&offer->owner.actor==actor&&
       offer->move.dispatcher==dispatcher&&dino_same_move(&move,actor,dispatcher)&&
       move.command==offer->owner.task&&move.grid==offer->move.grid&&
       readable(move.grid,0x828)&&read_u32(move.grid,0x824)==offer->owner.grid_revision&&
       offer->owner.bridge_revision==snapshot->generation&&offer->span<snapshot->count){
        const FPSpan *span=&snapshot->spans[offer->span];
        const float dx=span->bx-span->ax,dz=span->bz-span->az;
        const float projection=(position[0]-span->ax)*dx+(position[2]-span->az)*dz;
        const float halfway=.5f*(dx*dx+dz*dz);
        keep=isfinite(projection)&&(offer->entry?projection>=halfway:projection<=halfway);
        if(keep&&near_pose&&(!candidate->protected_stop_tick||
           GetTickCount()-candidate->protected_stop_tick>2000)){
            AcquireSRWLockShared(&dino_recent_pose_lock);
            const FPDinoRecentPose pose=dino_recent_poses[(actor^(actor>>32))&255];
            ReleaseSRWLockShared(&dino_recent_pose_lock);
            keep=pose.actor==actor&&pose.world==offer->owner.world&&GetTickCount()-pose.tick<=400&&
                hypotf(position[0]-pose.position.x,position[2]-pose.position.z)<=1.f&&
                fabsf(position[1]-pose.position.y)<=1.f;
        }
    }
    ReleaseSRWLockShared(&dino_crossing_candidate_lock);
    if(keep)startup_log_line(preparing?
        "DINOSAUR BRIDGE retained crossing during preparation over same-bank redirect\r\n":
        "DINOSAUR BRIDGE retained published route over same-bank redirect\r\n");
    return keep;
}

/* The conditional behavior's stop runs both queueing and motion cleanup.
   Preserve the active bridge command before either side effect runs. */
static unsigned char dino_crossing_stop_action(void *node,const void *frame,const void *context){
    typedef unsigned char (*StopAction)(void *,const void *,const void *);
    const StopAction stock=(StopAction)(guest_context_base+wb_refs[94]);
    if(!readable(node,0x40)||!readable(context,0x48)||
       read_pointer(node,0x18)||read_pointer(node,0x20))
        return stock(node,frame,context);
    const uint64_t actor=read_pointer(context,0x40);
    if(!actor||actor!=atomic_load(&dino_crossing_actor))return stock(node,frame,context);
    void *frames[16];
    const USHORT count=CaptureStackBackTrace(0,16,frames,NULL);
    int conditional=0;
    for(USHORT i=0;i<count;i++)if((uintptr_t)frames[i]==guest_context_base+wb_refs[103]||
                                   (uintptr_t)frames[i]==guest_context_base+wb_refs[86]){
        conditional=1;
        break;
    }
    if(!conditional||!TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))
        return stock(node,frame,context);
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoMoveContext move;
    void *dispatcher=(void *)read_pointer(node,0x38);
    const int preserve=candidate->state==FP_DINO_CROSSING_PUBLISHED&&offer->owner.actor==actor&&
        offer->move.dispatcher==dispatcher&&dino_same_move(&move,actor,dispatcher)&&
        move.command==offer->owner.task&&move.route==offer->move.route&&move.grid==offer->move.grid&&
        readable(move.grid,0x828)&&read_u32(move.grid,0x824)==offer->owner.grid_revision;
    if(preserve)candidate->protected_stop_tick=GetTickCount();
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
    if(!preserve)return stock(node,frame,context);
    startup_log_line("DINOSAUR BRIDGE retained crossing over conditional stop\r\n");
    return 1;
}

static int dino_crossing_publication_context(void *navigation,const unsigned char *stream){
    FPDinoNativeCorridor ring;
    memcpy(&ring,stream+0x18,sizeof(ring));
    return ring.count&&ring.count<=ring.capacity&&ring.start<ring.capacity&&
        ring.capacity<=SIZE_MAX/sizeof(uint64_t)&&
        readable(ring.data,ring.capacity*sizeof(uint64_t))&&
        dino_stock_region_ready&&dino_stock_region_ready(navigation,&ring);
}

enum { FP_DINO_KEEP_STOCK,FP_DINO_PUBLISH_CROSSING,FP_DINO_PACE_CROSSING,FP_DINO_WAIT_CROSSING };

static int dino_take_crossing_stream(void *manager,uint64_t actor,unsigned char *stream,const float *distance){
    if(!actor||actor!=dino_route_job_actor||!stock_dino_motion_pose||
       !atomic_load(&water_world_active)||!readable(stream,0x150)||
       !TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return FP_DINO_KEEP_STOCK;
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoCrossingOwner owner=offer->owner;
    FPDinoMoveContext move;
    int action=FP_DINO_KEEP_STOCK;
    if(!candidate->state||owner.actor!=actor||
       offer->publisher!=dino_route_job_publisher||
       !readable(offer->publisher,0x2d0)||
       read_pointer(offer->publisher,0x2c8)!=(uintptr_t)manager||
       !dino_same_move(&move,actor,offer->move.dispatcher)||move.command!=owner.task||
       move.grid!=offer->move.grid||!readable(move.grid,0x828)||
       dino_route_navigation(offer->publisher)!=offer->navigation)goto done;
    if(!dino_crossing_owner_matches(move,offer->publisher))goto done;
    FPDinosaurBankExit target;
    memcpy(&target,stream+0xa0,sizeof(target));
    if(stream[0x123]||!dinosaur_same_position(target,offer->destination,.25f))goto done;
    const unsigned revision=read_u32(move.grid,0x824);
    if(revision!=owner.grid_revision){
        if(candidate->state!=FP_DINO_CROSSING_PUBLISHED||candidate->published_stream!=stream||
           read_pointer(stream,8)!=(uintptr_t)candidate->published_records||
           read_pointer(stream,0)!=candidate->published_count||move.route!=offer->move.route)
            goto done;
        action=FP_DINO_WAIT_CROSSING;
        if(!dino_crossing_publication_context(offer->navigation,stream))goto done;
        for(unsigned i=0;i<2;i++){
            if(candidate->bank_refs[i].count&&!dino_stock_region_ready(offer->navigation,&candidate->bank_refs[i]))goto done;
            if(candidate->joins[i].count&&!dino_stock_region_ready(offer->navigation,&candidate->joins[i]))goto done;
        }
        if(read_u32(move.grid,0x824)!=revision)goto done;
        candidate->offer.owner.grid_revision=revision;
        candidate->grid_refresh_started=0;
        action=FP_DINO_KEEP_STOCK;
        startup_log_line("DINOSAUR BRIDGE retained route after native grid refresh\r\n");
    }
    if(candidate->state==FP_DINO_CROSSING_PUBLISHED){
        if(candidate->published_stream!=stream)goto done;
        const size_t count=read_pointer(stream,0);
        const unsigned cursor=read_u32(stream,0x144);
        const unsigned flags=(stream[0x140]!=0)|((stream[0x149]!=0)<<1)|((stream[0x142]!=0)<<2)|
            ((read_pointer(stream,8)!=(uintptr_t)candidate->published_records)<<3);
        const DWORD now=GetTickCount();
        if(cursor!=candidate->reported_cursor||flags!=candidate->reported_flags||
           now-candidate->motion_sample_tick>=250){
            candidate->reported_cursor=cursor;
            candidate->reported_flags=flags;
            candidate->motion_sample_tick=now;
            _Alignas(16) float pose[8];
            const float *sample=stock_dino_motion_pose(manager,pose,actor);
            float last[3]={NAN,NAN,NAN};
            const size_t stride=FP_DINOSAUR_WAYPOINT_BYTES;
            if(!(flags&8)&&cursor&&cursor<=count&&count==candidate->published_count){
                const unsigned char *record=(const unsigned char *)candidate->published_records+(cursor-1)*stride;
                if(readable(record,sizeof(last)))memcpy(last,record,sizeof(last));
            }
            char line[360];
            snprintf(line,sizeof(line),
                     "DINOSAUR BRIDGE MOTION cursor actor=%llx index=%u count=%zu flags=%u queued=%.2f pose=%.2f,%.2f,%.2f last=%.2f,%.2f,%.2f deckStart=%zu\r\n",
                     (unsigned long long)actor,cursor,count,flags,distance[0],
                     sample?sample[4]:NAN,sample?sample[5]:NAN,sample?sample[6]:NAN,
                     last[0],last[1],last[2],candidate->route.approach.count);
            startup_log_line(line);
        }
        if(stream[0x140]){
            _Alignas(16) float pose[8];
            const float *current=stock_dino_motion_pose(manager,pose,actor);
            if(current&&dinosaur_same_position((FPDinosaurBankExit){current[4],current[5],current[6]},
                                               offer->destination,.5f))
                dino_clear_crossing_candidate(candidate,1);
        }else if(read_pointer(stream,0)&&stream[0x149])action=FP_DINO_PACE_CROSSING;
        goto done;
    }
    const size_t stock_count=read_pointer(stream,0);
    const unsigned stock_cursor=read_u32(stream,0x144);
    /* Stock sets its publication flag before submitting the first point.
       Allow a matching entrance command to swap buffers in that window. */
    const int unfed_entrance=offer->move.bridge_entrance&&stock_cursor==0&&
        isfinite(distance[0])&&distance[0]>=0.f&&distance[0]<=.05f;
    const int stock_started=stock_cursor!=0||(stream[0x149]&&!unfed_entrance);
    const int at_handoff=offer->move.bridge_entrance&&stock_count&&
        stock_cursor==stock_count&&isfinite(distance[0])&&distance[0]<=.75f;
    if(candidate->state==FP_DINO_CROSSING_PREPARED&&
       candidate->reported_cursor!=stock_cursor){
        candidate->reported_cursor=stock_cursor;
        if(stock_cursor==0||stock_cursor==stock_count||candidate->reported_flags==UINT_MAX){
            char line[225];
            snprintf(line,sizeof(line),
                "DINOSAUR BRIDGE HANDOFF STATE actor=%llx cursor=%u count=%zu queued=%.2f published=%u complete=%u\r\n",
                (unsigned long long)actor,stock_cursor,stock_count,distance[0],
                (unsigned)stream[0x149],(unsigned)stream[0x140]);
            startup_log_line(line);
            candidate->reported_flags=0;
        }
    }
    if((stock_started&&!at_handoff)||(stream[0x140]&&!at_handoff)||
       (stock_count&&!offer->move.bridge_entrance)||
       (LONG)(GetTickCount()-candidate->deadline)>=0)goto done;
    if(candidate->state<FP_DINO_CROSSING_PREPARED){
        /* Keep this command's substituted entrance leg from starting
           while the paired route is still being assembled. */
        if((offer->move.bridge_entrance&&!stock_started&&!stream[0x140])||
           (!stock_count&&!read_pointer(stream,0x38)))
            action=FP_DINO_WAIT_CROSSING;
        goto done;
    }
    if(!candidate->stream.count)goto done;
    const int native_context=dino_crossing_publication_context(offer->navigation,stream);
    if(!native_context&&(read_pointer(stream,0x38)||!candidate->crossing_corridor.count||
       !dino_stock_region_ready(offer->navigation,&candidate->crossing_corridor)))goto done;
    _Alignas(16) float pose[8];
    const float *current=stock_dino_motion_pose(manager,pose,actor);
    if(!current)goto done;
    const FPDinosaurBankExit current_pose={current[4],current[5],current[6]};
    const FPDinosaurBankExit start=at_handoff?candidate->crossing.bank[0]:offer->origin;
    if(at_handoff){
        if(!dinosaur_same_position(current_pose,start,1.f)||
           hypotf(current_pose.x-start.x,current_pose.z-start.z)>.75f)goto done;
    }else if(!dinosaur_same_position(current_pose,start,.75f)){
        /* Native movement can report its zero-height datum. The owned
           ground proof supplies the physical start for this short join. */
        if(!offer->move.bridge_entrance||!isfinite(current_pose.y)||
           hypotf(current_pose.x-start.x,current_pose.z-start.z)>.75f||
           fabsf(current_pose.y-start.y)>1.f)goto done;
    }
    if(at_handoff){
        const size_t approach=candidate->route.approach.count;
        if(!approach||approach>=candidate->stream.count)goto done;
        const size_t remaining=candidate->stream.count-approach;
        unsigned char *records=(unsigned char *)candidate->stream.data;
        memmove(records,records+approach*FP_DINOSAUR_WAYPOINT_BYTES,
                remaining*FP_DINOSAUR_WAYPOINT_BYTES);
        candidate->stream.count=remaining;
        candidate->route.approach.count=0;
        stream[0x140]=0;
        startup_log_line("DINOSAUR BRIDGE resumed crossing from verified bank\r\n");
    }
    if(!native_context){
        FPDinoNativeCorridor empty;
        memcpy(&empty,stream+0x18,sizeof(empty));
        if(empty.data)dino_stock_corridor.release_memory(&empty);
        memcpy(stream+0x18,&candidate->crossing_corridor,sizeof(candidate->crossing_corridor));
        candidate->crossing_corridor=(FPDinoNativeCorridor){0};
    }
    FPGVector leftover;
    memcpy(&leftover,stream,sizeof(leftover));
    if(leftover.data)dino_stock_converter.release(&leftover);
    memcpy(stream,&candidate->stream,sizeof(candidate->stream));
    candidate->stream=(FPGVector){0};
    /* Keep the native worker's completion path and original goal. */
    stream[0x142]=1;
    stream[0x148]=1;
    candidate->published_stream=stream;
    candidate->published_records=(const void *)read_pointer(stream,8);
    candidate->published_count=read_pointer(stream,0);
    candidate->reported_cursor=candidate->reported_flags=UINT_MAX;
    candidate->timeout_pose=current_pose;
    candidate->timeout_last_progress=candidate->timeout_elapsed=0.f;
    candidate->timeout_reported=0;
    candidate->state=FP_DINO_CROSSING_PUBLISHED;
    atomic_store(&dino_crossing_actor,actor);
    action=FP_DINO_PUBLISH_CROSSING;
done:
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
    if(action==FP_DINO_PUBLISH_CROSSING)dino_trace_stage(4096,"crossing-published",actor,owner.task);
    return action;
}
