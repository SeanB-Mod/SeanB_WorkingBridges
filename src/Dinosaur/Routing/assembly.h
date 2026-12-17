/* Join verified ground paths to the deck corridor using native waypoint storage. */
/* The stock vector owns its allocation. Ground rows retain all native
   data. A deck row uses the separately prepared position and region key. */
static int dino_build_crossing_stream(FPDinoCrossingCandidate *candidate){
    if(!stock_dino_allocate_waypoints||candidate->stream.data)return 0;
    const FPDinoCrossingRoute *route=&candidate->route;
    const size_t stride=FP_DINOSAUR_WAYPOINT_BYTES;
    const FPDinoGroundRoute ground[]={route->approach,route->onward};
    if(candidate->waypoints.count!=FP_DINO_BRIDGE_CROSSING_POINTS-1)return 0;
    for(unsigned leg=0;leg<2;leg++)
        if(!ground[leg].count||ground[leg].count>FP_DINO_PLAN_WAYPOINTS||
           ground[leg].count>ground[leg].bytes/stride||
           !readable(ground[leg].records,ground[leg].count*stride))return 0;
    const size_t count=ground[0].count+candidate->waypoints.count+ground[1].count;
    unsigned char *data=stock_dino_allocate_waypoints(count*stride);
    if(!data)return 0;
    unsigned char *row=data;
    memcpy(row,ground[0].records,ground[0].count*stride);
    row+=ground[0].count*stride;
    for(unsigned i=0;i<candidate->waypoints.count;i++,row+=stride){
        const FPDinoCrossingWaypoint *point=&candidate->waypoints.points[i];
        memset(row,0,stride);
        memcpy(row,point->position,sizeof(point->position));
        memcpy(row+sizeof(point->position),&point->key,sizeof(point->key));
    }
    memcpy(row,ground[1].records,ground[1].count*stride);
    candidate->stream=(FPGVector){count,data,count};
    return 1;
}

/* Only the native ground proofs supply corridor nodes. Deck waypoints
   retain their separately pinned bank references. */
static int dino_build_crossing_corridor(FPDinoCrossingCandidate *candidate){
    const FPDinoLegBuild *approach_leg=&candidate->pair.to_bank,*onward_leg=&candidate->pair.onward;
    if(!candidate->pair.bank_points||approach_leg->node_count>FP_DINO_PLAN_NODES||
       !candidate->pair.onward_points||onward_leg->node_count>FP_DINO_PLAN_NODES||
       approach_leg->profile!=onward_leg->profile||
       candidate->waypoints.count!=FP_DINO_BRIDGE_CROSSING_POINTS-1)return 0;
    const size_t step=FP_DINO_NATIVE_NODE_BYTES;
    size_t count=approach_leg->node_count;
    unsigned char *nodes=candidate->crossing_nodes;
    memcpy(nodes,candidate->nodes[0],count*step);
    memcpy(nodes+count*step,candidate->nodes[1],onward_leg->node_count*step);
    count+=onward_leg->node_count;
    if(!count)return dino_pin_destination_region(dino_stock_corridor,candidate->offer.navigation,
        onward_leg->profile,onward_leg->query.destination,&candidate->crossing_corridor);
    return dino_expand_corridor(dino_stock_corridor,candidate->offer.navigation,approach_leg->profile,
        onward_leg->query.destination,nodes,sizeof(candidate->crossing_nodes),count,&candidate->crossing_corridor);
}

/* Ground queries already proved the bank and destination cells. A native
   path can stop at a mesh boundary short of its requested position. Join
   only a short, dry, walkable section wholly outside the deck. */
static int dino_stage_ground_join(FPDinoCrossingCandidate *candidate,FPDinoGroundRoute *leg,
                                  unsigned side,FPDinosaurBankExit endpoint,const FPSpan *span,
                                  const FPSurveyGrid *grid,FPDinosaurTerrainView *terrain){
    if(dinosaur_route_reaches(leg->records,leg->bytes,leg->count,endpoint,.25f))return 1;
    if(!leg->count||leg->count>=leg->bytes/FP_DINOSAUR_WAYPOINT_BYTES)return 0;
    FPDinosaurBankExit last;
    unsigned char *row=candidate->points[side]+leg->count*FP_DINOSAUR_WAYPOINT_BYTES;
    memcpy(&last,row-FP_DINOSAUR_WAYPOINT_BYTES,sizeof(last));
    float distance=hypotf(last.x-endpoint.x,last.z-endpoint.z);
    if(!isfinite(distance)||distance>2.f||fabsf(last.y-endpoint.y)>1.f)return 0;
    const char *reason=NULL;
    float previous=NAN;
    float bad_x=endpoint.x,bad_z=endpoint.z,bad_y=NAN;
    for(unsigned i=0;i<=8;i++){
        FPDinosaurBankExit p=dinosaur_segment_point(last,endpoint,(float)i/8.f);
        float height,normal[3];
        float y=dinosaur_dry_bank_y(terrain,p.x,p.z);
        if(dinosaur_span_surface(span,p.x,p.z,&height,normal))reason="deck overlap";
        else if(!isfinite(y))reason="no dry ground";
        else if(i&&fabsf(y-previous)>.25f)reason="terrain step";
        if(reason){
            bad_x=p.x;
            bad_z=p.z;
            bad_y=y;
            break;
        }
        previous=y;
    }
    if(!reason&&fabsf(previous-endpoint.y)>.25f){
        reason="landing height";
        bad_y=previous;
    }
    if(reason){
        char line[255];
        snprintf(line,sizeof(line),
                 "DINOSAUR BRIDGE JOIN rejected actor=%llx span=%u leg=%s reason=%s sample=%.2f,%.2f,%.2f previousY=%.2f endpointY=%.2f\r\n",
                 (unsigned long long)candidate->offer.owner.actor,candidate->offer.span,
                 side?"onward":"approach",reason,bad_x,bad_y,bad_z,previous,endpoint.y);
        startup_log_line(line);
        return 0;
    }
    const FPDinoCrossingOffer *offer=&candidate->offer;
    if(!fpg_cell(endpoint.x,endpoint.z,grid->ox,grid->oz,grid->step,grid->nx,grid->nz,
                 &candidate->join_cells[side]))return 0;
    memset(row,0,FP_DINOSAUR_WAYPOINT_BYTES);
    memcpy(row,&endpoint,sizeof(endpoint));
    memcpy(row+12,&offer->move.target[7],sizeof(float));
    leg->count++;
    candidate->join_mask|=1u<<side;
    return 1;
}

static int dino_resolve_ground_joins(FPDinoCrossingCandidate *candidate){
    for(unsigned i=0;i<2;i++){
        if(!(candidate->join_mask&(1u<<i)))continue;
        uint64_t key;
        if(!dino_destination_region_key(dino_stock_region_ready,candidate->offer.navigation,
                                        &candidate->joins[i],&key))return 0;
        size_t count=i?candidate->route.onward.count:candidate->route.approach.count;
        memcpy(candidate->points[i]+(count-1)*FP_DINOSAUR_WAYPOINT_BYTES+16,&key,sizeof(key));
    }
    return 1;
}

static void dino_advance_crossing_candidate(FPDinoCrossingCandidate *candidate,
                                            void *dispatcher,FPDinosaurTerrainView *terrain){
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoCrossingOwner owner=offer->owner;
    if(!candidate->state)return;
    if(owner.world!=atomic_load(&dino_route_stop_world)){
        dino_clear_crossing_candidate(candidate,0);
        return;
    }
    if(offer->move.dispatcher!=dispatcher)return;
    void *grid=terrain->grid;
    const int navigation_matches=dino_route_navigation(offer->publisher)==offer->navigation;
    if(navigation_matches&&offer->move.grid!=grid&&
       (uintptr_t)offer->move.grid==read_pointer(dispatcher,0x2c8)&&
       (uintptr_t)offer->move.grid==read_pointer(offer->publisher,0x2c0)){
        if(candidate->proof_nodes_only||
           (offer->move.bridge_entrance&&dino_crossing_owner_matches(offer->move,offer->publisher)))
            grid=offer->move.grid;
    }
    if(offer->move.grid!=grid||!navigation_matches){
        /* An unstarted offer owns no native requests or region references. */
        if(candidate->state==FP_DINO_CROSSING_OFFERED){
            /* An unmatched service has no waiting reach task. The old
               ticketless bank probes discarded both results. Leave real
               tickets and native movement on the owning grid untouched. */
            dino_clear_crossing_candidate(candidate,0);
        }
        return;
    }
    FPDinoMoveContext move;
    const FPSpanSnapshot *snapshot=cached_spans();
    DWORD now=GetTickCount();
    const int same_move=dino_same_move(&move,owner.actor,dispatcher);
    const int same_bridge=owner.bridge_revision==snapshot->generation&&offer->span<snapshot->count;
    const int same_grid=readable(grid,0x828)&&read_u32(grid,0x824)==owner.grid_revision;
    if(same_move&&move.command==owner.task&&same_bridge&&!same_grid&&
       candidate->state==FP_DINO_CROSSING_PUBLISHED&&move.grid==grid&&readable(grid,0x828)){
        if(!candidate->grid_refresh_started)candidate->grid_refresh_started=now;
        if(now-candidate->grid_refresh_started<750)return;
    }
    const int expired=candidate->state!=FP_DINO_CROSSING_PUBLISHED&&(LONG)(now-candidate->deadline)>=0;
    if(!same_move||move.command!=owner.task||!same_bridge||!same_grid||expired){
        if(candidate->state==FP_DINO_CROSSING_PUBLISHED){
            char line[290];
            snprintf(line,sizeof(line),
                "DINOSAUR BRIDGE RETIRED actor=%llx command=%llx current=%llx route=%llx validMove=%d sameBridge=%d sameGrid=%d simulation=%.2f\r\n",
                (unsigned long long)owner.actor,(unsigned long long)owner.task,
                (unsigned long long)move.command,(unsigned long long)move.route,
                same_move,same_bridge,same_grid,move.simulation);
            startup_log_line(line);
        }
        dino_trace_stage(1048576,"crossing-invalidated",owner.actor,candidate->state);
        dino_clear_crossing_candidate(candidate,1);
        return;
    }
    const FPSpan *span=&snapshot->spans[offer->span];
    if(candidate->state==FP_DINO_CROSSING_OFFERED){
        if(candidate->proof_nodes_only)
            startup_log_line("DINOSAUR BRIDGE PATHS submitting two native bank queries\r\n");
        if(!dino_begin_crossing_proof(candidate,span,terrain)){
            dino_trace_stage(131072,"crossing-bank-proof-start-failed",owner.actor,offer->span);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        candidate->deadline=now+3000;
        candidate->state=FP_DINO_CROSSING_PROVING;
    }
    if(candidate->state==FP_DINO_CROSSING_PROVING){
        FPDinoPairedBuild *pair=&candidate->pair;
        if(candidate->proof_nodes_only){
            FPDinoLegBuild *legs[]={&pair->to_bank,&pair->onward};
            for(unsigned i=0;i<2;i++){
                if(legs[i]->node_count)continue;
                size_t count=0;
                int result=dino_take_proof_query(&legs[i]->query,owner.world,owner.grid_revision,&count,0);
                if(!result)continue;
                if(result<0){
                    startup_log_line("DINOSAUR BRIDGE PATHS native bank result rejected\r\n");
                    dino_clear_crossing_candidate(candidate,1);
                    return;
                }
                legs[i]->node_count=count;
            }
            if(legs[0]->node_count&&legs[1]->node_count){
                char line[180];
                snprintf(line,sizeof(line),"DINOSAUR BRIDGE PATHS actor=%llx approachNodes=%zu onwardNodes=%zu\r\n",
                         (unsigned long long)owner.actor,legs[0]->node_count,legs[1]->node_count);
                startup_log_line(line);
                dino_clear_crossing_candidate(candidate,1);
            }
            return;
        }
        FPDinoLegStatus result=move.bridge_entrance?candidate->worker_leg_status:
            dino_poll_paired_legs(pair,dino_stock_corridor,dino_stock_converter,
                offer->navigation,owner.world,owner.grid_revision,candidate->points[0],
                sizeof(candidate->points[0]),candidate->points[1],sizeof(candidate->points[1]));
        if(result==FP_DINO_LEG_WAITING)return;
        const float *from=pair->onward.from;
        FPDinoGroundRoute approach={offer->origin,candidate->points[0],
                                          sizeof(candidate->points[0]),pair->bank_points};
        FPDinoGroundRoute onward={{from[0],from[1],from[2]},candidate->points[1],
                                        sizeof(candidate->points[1]),pair->onward_points};
        const float lane=((float)(owner.actor%9)-4.f)*span->half_width*.2f;
        FPSurveyGrid geometry;
        if(result!=FP_DINO_LEG_READY||!survey_grid(grid,&geometry)){
            const FPDinoProofQuery *queries[]={&pair->to_bank.query,&pair->onward.query};
            for(unsigned i=0;i<2;i++){
                const FPDinoProofQuery *query=queries[i];
                const unsigned state=atomic_load_explicit(&query->state,memory_order_acquire);
                const int finished=state==FP_DINO_QUERY_COMPLETE||state==FP_DINO_QUERY_IDLE;
                char line[240];
                snprintf(line,sizeof(line),
                         "DINOSAUR BANK RESULT actor=%llx leg=%s cells=%x,%x state=%u status=%d reachable=%d copied=%zu\r\n",
                         (unsigned long long)owner.actor,i?"onward":"approach",
                         query->source,query->destination,state,finished?query->native_status:-1,
                         finished?query->native_reachable:-1,finished?query->count:0);
                startup_log_line(line);
            }
            dino_trace_stage(262144,"crossing-native-bank-path-or-grid-rejected",owner.actor,result);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        FPDinosaurBankExit endpoint=offer->destination;
        if(move.bridge_entrance&&endpoint.y==0.f&&
           !dinosaur_route_reaches(onward.records,onward.bytes,onward.count,endpoint,.25f)){
            int deck_at_goal=0;
            for(unsigned i=0;i<snapshot->count;i++){
                float height,normal[3];
                if(dinosaur_span_surface(&snapshot->spans[i],endpoint.x,endpoint.z,&height,normal)){
                    deck_at_goal=1;
                    break;
                }
            }
            float dry_y=deck_at_goal?NAN:dinosaur_dry_bank_y(terrain,endpoint.x,endpoint.z);
            if(isfinite(dry_y)&&fabsf(dry_y)<=1.f)endpoint.y=dry_y;
        }
        if(move.bridge_entrance){
            dino_stage_ground_join(candidate,&approach,0,candidate->crossing.bank[0],span,&geometry,terrain);
            if(!dino_stage_ground_join(candidate,&onward,1,endpoint,span,&geometry,terrain)&&
               onward.count&&onward.count<=onward.bytes/FP_DINOSAUR_WAYPOINT_BYTES){
                /* Stock may end against a local obstacle beside the exact
                   target. Keep its verified reachable endpoint in that case. */
                FPDinosaurBankExit last;
                memcpy(&last,candidate->points[1]+(onward.count-1)*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(last));
                float deck,normal[3];
                const float ground=dinosaur_dry_bank_y(terrain,last.x,last.z);
                if(onward.count>1&&hypotf(last.x-endpoint.x,last.z-endpoint.z)<=1.25f&&
                   isfinite(ground)&&fabsf(last.y-ground)<=1.f&&
                   !dinosaur_span_surface(span,last.x,last.z,&deck,normal)){
                    endpoint=last;
                    startup_log_line("DINOSAUR BRIDGE using nearby native onward endpoint\r\n");
                }
            }
        }
        if(!dinosaur_crossing_route(span,candidate->crossing,lane,1.f,approach,onward,
                                    endpoint,dinosaur_dry_bank_y,terrain,&candidate->route)){
            FPDinosaurBankExit a={NAN,NAN,NAN},b=a;
            if(approach.count&&approach.count<=approach.bytes/FP_DINOSAUR_WAYPOINT_BYTES)
                memcpy(&a,candidate->points[0]+(approach.count-1)*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(a));
            if(onward.count&&onward.count<=onward.bytes/FP_DINOSAUR_WAYPOINT_BYTES)
                memcpy(&b,candidate->points[1]+(onward.count-1)*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(b));
            FPDinosaurBankExit bank=candidate->crossing.bank[0];
            char line[310];
            snprintf(line,sizeof(line),"DINOSAUR BRIDGE GEOMETRY actor=%llx approach=%.2f,%.2f,%.2f bank=%.2f,%.2f,%.2f onward=%.2f,%.2f,%.2f endpoint=%.2f,%.2f,%.2f\r\n",
                     (unsigned long long)owner.actor,a.x,a.y,a.z,bank.x,bank.y,bank.z,b.x,b.y,b.z,
                     endpoint.x,endpoint.y,endpoint.z);
            startup_log_line(line);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        if(!move.bridge_entrance&&
           !dino_pin_crossing_regions(&candidate->regions,owner,offer->navigation,&geometry,
                                     move.proof_template.profile,&candidate->route)){
            dino_trace_stage(262144,"crossing-deck-region-rejected",owner.actor,offer->span);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        candidate->state=FP_DINO_CROSSING_REGIONS;
        if(move.bridge_entrance)candidate->deadline=now+5000;
    }
    if(move.bridge_entrance)return;
    if(candidate->state==FP_DINO_CROSSING_REGIONS&&dino_resolve_ground_joins(candidate)&&
       dino_poll_crossing_regions(&candidate->regions,owner,offer->navigation,&candidate->route,
                                   move.target[7],&candidate->waypoints)){
        if(dino_build_crossing_stream(candidate)&&dino_build_crossing_corridor(candidate))
            candidate->state=FP_DINO_CROSSING_CORRIDOR;
        else {
            dino_trace_stage(524288,"crossing-corridor-build-failed",owner.actor,offer->span);
            dino_clear_crossing_candidate(candidate,1);
        }
    }
    if(candidate->state==FP_DINO_CROSSING_CORRIDOR&&
       dino_stock_region_ready(offer->navigation,&candidate->crossing_corridor)){
        candidate->state=FP_DINO_CROSSING_PREPARED;
        dino_trace_stage(2048,"crossing-ready",owner.actor,offer->span);
    }
}

static void dino_poll_crossing_candidate(void *dispatcher,FPDinosaurTerrainView *terrain){
    if(!TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return;
    const FPDinoCrossingOffer previous=dino_crossing_candidate.offer;
    const int owned=dino_crossing_candidate.state&&previous.move.dispatcher==dispatcher;
    dino_advance_crossing_candidate(&dino_crossing_candidate,dispatcher,terrain);
    const int retired=owned&&!dino_crossing_candidate.state;
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
    if(retired){
        FPDinoMoveContext move;
        if(dino_same_move(&move,previous.owner.actor,dispatcher)&&move.command!=previous.owner.task&&
           move.bridge_entrance&&move.route!=UINT64_MAX)
            dino_prepare_dispatched_crossing(dispatcher,move.actor,move.command);
    }
}
