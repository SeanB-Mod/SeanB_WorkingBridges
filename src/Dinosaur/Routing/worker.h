/* Maintain deck support and assemble the route inside the native worker. */
/* Carry a confirmed crossing across a deep terrain sample. The ordinary
   half-metre boarding rule still establishes the first deck contact. */
static int dino_crossing_deck_support(const FPSpanSnapshot *snapshot,const void *manager,
    unsigned row,uint64_t actor,const float *pose,int supported,float *deck,float normal[3]){
    if(!actor||atomic_load(&dino_crossing_actor)!=actor||
       !TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return supported;
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinosaurContact *previous=&candidate->deck_contact;
    if(candidate->state!=FP_DINO_CROSSING_PUBLISHED||offer->owner.actor!=actor||
       offer->owner.world!=atomic_load(&dino_route_stop_world)||
       offer->owner.bridge_revision!=snapshot->generation||offer->span>=snapshot->count||
       !isfinite(pose[5]))goto done;
    const FPSpan *span=&snapshot->spans[offer->span];
    float x=pose[4],z=pose[6],height,n[3];
    if(!dinosaur_span_surface(span,x,z,&height,n)){
        *previous=(FPDinosaurContact){0};
        goto done;
    }
    const FPDinosaurBridgeCrossing *crossing=&candidate->crossing;
    const FPDinosaurBankExit tip=crossing->tip[0],other=crossing->tip[1];
    float along=((x-tip.x)*(other.x-tip.x)+(z-tip.z)*(other.z-tip.z))/crossing->length;
    DWORD now=GetTickCount();
    int continuous=previous->id==actor&&previous->manager==manager&&previous->row==row&&
                   dinosaur_contact_near(previous,now,x,z);
    /* The stock movement pose can still report the bank datum on entry.
       Admit only this actor's published crossing, within its verified tip. */
    const float height_error=pose[5]-height;
    const int entered=height_error>=-FP_DINOSAUR_MAX_ENTRY_STEP&&height_error<=1.f&&
        along>=0.f&&along<=fminf(12.f,crossing->length/3.f);
    if((continuous||entered)&&height_error<=1.f){
        if(!continuous){
            char line[175];
            snprintf(line,sizeof(line),
                     "DINOSAUR BRIDGE DECK CONTACT actor=%llx span=%u along=%.2f poseY=%.2f deckY=%.2f\r\n",
                     (unsigned long long)actor,offer->span,along,pose[5],height);
            startup_log_line(line);
        }
        *previous=(FPDinosaurContact){actor,manager,row,snapshot->generation,offer->span,now,x,z};
        *deck=height;
        memcpy(normal,n,sizeof(n));
        AcquireSRWLockExclusive(&dinosaur_contact_lock);
        dinosaur_contacts[(actor^(actor>>32))&255]=*previous;
        ReleaseSRWLockExclusive(&dinosaur_contact_lock);
        supported=1;
    }else *previous=(FPDinosaurContact){0};
done:
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
    return supported;
}

/* The route worker resumes through one of its own branches. Preserve the
   distance sample it obtained before checking whether a route can run. */
static void dino_worker_expand_crossing(void *navigation,unsigned char profile,void *unused,
                                        const FPGVector *nodes,uint32_t tile,unsigned char cell,
                                        FPDinoNativeCorridor *corridor){
    startup_log_line("DINOSAUR BRIDGE WORKER entering corridor expansion\r\n");
    dino_stock_corridor.expand(navigation,profile,unused,nodes,tile,cell,corridor);
    startup_log_line("DINOSAUR BRIDGE WORKER returned from corridor expansion\r\n");
}

static unsigned char dino_worker_convert_crossing(void *navigation,const void *corridor,
    const float *origin,const float *goal,const float *limit,FPGVector *points,unsigned char *status){
    const FPDinoNativeCorridor *ring=corridor;
    if(!dino_stock_region_ready||!dino_stock_region_ready(navigation,ring)){
        if(!dino_crossing_candidate.worker_wait_logged){
            dino_crossing_candidate.worker_wait_logged=1;
            startup_log_line("DINOSAUR BRIDGE WORKER waiting for bank regions\r\n");
        }
        return 0;
    }
    startup_log_line("DINOSAUR BRIDGE WORKER entering waypoint conversion with ready regions\r\n");
    unsigned char result=dino_stock_converter.convert(navigation,corridor,origin,goal,limit,points,status);
    startup_log_line("DINOSAUR BRIDGE WORKER returned from waypoint conversion\r\n");
    return result;
}

typedef struct { const FPDinoCrossingRoute *route; uint64_t bank_keys[2]; unsigned cursor; } FPDinoBankKeyCursor;

static int dino_deck_bank_key(void *context,FPDinoCrossingOwner owner,FPDinosaurBankExit point,uint64_t *key){
    FPDinoBankKeyCursor *cursor=context;
    unsigned i=++cursor->cursor;
    if(!owner.actor||i>=FP_DINO_BRIDGE_CROSSING_POINTS||
       !dinosaur_same_position(point,cursor->route->deck[i],.001f))return 0;
    *key=cursor->bank_keys[i>=FP_DINO_BRIDGE_CROSSING_POINTS/2];
    return *key!=UINT64_MAX;
}

/* Where the ground navigation mesh ends at water, retain both proven dry
   landing regions and use them as anchors for the explicit deck positions. */
static int dino_prepare_bank_anchored_deck(FPDinoCrossingCandidate *candidate,FPDinoMoveContext move){
    const FPDinoCrossingOffer *offer=&candidate->offer;
    FPSurveyGrid grid;
    if(!survey_grid(move.grid,&grid))return 0;
    FPDinoBankKeyCursor cursor={.route=&candidate->route};
    for(unsigned i=0;i<2;i++){
        FPDinosaurBankExit bank=candidate->crossing.bank[i];
        uint32_t cell;
        if(!fpg_cell(bank.x,bank.z,grid.ox,grid.oz,grid.step,grid.nx,grid.nz,&cell))return 0;
        if(!candidate->bank_refs[i].data&&
           !dino_pin_destination_region(dino_stock_corridor,offer->navigation,
                     move.proof_template.profile,cell,&candidate->bank_refs[i]))return 0;
        if(!dino_destination_region_key(dino_stock_region_ready,offer->navigation,
                        &candidate->bank_refs[i],&cursor.bank_keys[i]))return 0;
    }
    if(!dinosaur_prepare_crossing_waypoints(&candidate->waypoints,offer->owner,&candidate->route,
                   move.target[7],dino_deck_bank_key,&cursor))return 0;
    startup_log_line("DINOSAUR BRIDGE WORKER prepared deck using verified bank references\r\n");
    return 1;
}

static void dino_assemble_crossing_in_worker(FPDinoCrossingCandidate *candidate,FPDinoMoveContext move){
    const FPDinoCrossingOffer *offer=&candidate->offer;
    if(candidate->state==FP_DINO_CROSSING_REGIONS){
        for(unsigned i=0;i<2;i++){
            if(!(candidate->join_mask&(1u<<i))||candidate->joins[i].data)continue;
            startup_log_line("DINOSAUR BRIDGE WORKER acquiring ground join reference\r\n");
            if(!dino_pin_destination_region(dino_stock_corridor,offer->navigation,
                 move.proof_template.profile,candidate->join_cells[i],&candidate->joins[i])){
                dino_clear_crossing_candidate(candidate,1);
                return;
            }
            startup_log_line("DINOSAUR BRIDGE WORKER acquired ground join reference\r\n");
        }
        const int joins_ready=dino_resolve_ground_joins(candidate);
        if(!joins_ready)return;
        // Anchor the span to the dry banks before looking for terrain regions below it.
        if(!candidate->waypoints.count&&!dino_prepare_bank_anchored_deck(candidate,move)){
            FPSurveyGrid geometry;
            if(!candidate->regions.navigation&&
               (!survey_grid(move.grid,&geometry)||
                !dino_pin_crossing_regions(&candidate->regions,offer->owner,offer->navigation,
                                           &geometry,move.proof_template.profile,&candidate->route)))return;
            if(!dino_poll_crossing_regions(&candidate->regions,offer->owner,offer->navigation,
                                           &candidate->route,move.target[7],&candidate->waypoints))return;
        }
        startup_log_line("DINOSAUR BRIDGE WORKER building waypoint list\r\n");
        if(!dino_build_crossing_stream(candidate)){
            dino_trace_stage(524288,"crossing-waypoint-list-build-failed",offer->owner.actor,offer->span);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        startup_log_line("DINOSAUR BRIDGE WORKER waypoint list built; constructing corridor\r\n");
        if(!dino_build_crossing_corridor(candidate)){
            dino_trace_stage(524288,"crossing-corridor-build-failed",offer->owner.actor,offer->span);
            dino_clear_crossing_candidate(candidate,1);
            return;
        }
        startup_log_line("DINOSAUR BRIDGE WORKER combined corridor constructed\r\n");
        const FPDinoNativeCorridor *corridor=&candidate->crossing_corridor;
        if(dino_stock_region_ready&&corridor->capacity<=SIZE_MAX/sizeof(uint64_t)&&
           readable(corridor->data,corridor->capacity*sizeof(uint64_t))&&
           !dino_stock_region_ready(offer->navigation,corridor)){
            FPDinoNativeCorridor region=*corridor;
            region.count=1;
            size_t missing=0;
            for(size_t i=0;i<corridor->count;i++){
                region.start=(corridor->start+i)%corridor->capacity;
                if(dino_stock_region_ready(offer->navigation,&region))continue;
                if(missing++!=0)continue;
                const uint64_t key=read_pointer(region.data,region.start*sizeof(uint64_t));
                char line[185];
                snprintf(line,sizeof(line),
                         "DINOSAUR BRIDGE CORRIDOR first pending actor=%llx row=%zu count=%llu key=%llx\r\n",
                         (unsigned long long)offer->owner.actor,i,
                         (unsigned long long)corridor->count,(unsigned long long)key);
                startup_log_line(line);
            }
            char line[130];
            snprintf(line,sizeof(line),"DINOSAUR BRIDGE CORRIDOR pending actor=%llx regions=%zu\r\n",
                     (unsigned long long)offer->owner.actor,missing);
            startup_log_line(line);
        }
        candidate->state=FP_DINO_CROSSING_CORRIDOR;
    }
    if(candidate->state==FP_DINO_CROSSING_CORRIDOR&&dino_stock_region_ready&&
       dino_stock_region_ready(offer->navigation,&candidate->crossing_corridor)){
        candidate->deadline=GetTickCount()+45000;
        candidate->state=FP_DINO_CROSSING_PREPARED;
        dino_trace_stage(2048,"crossing-ready",offer->owner.actor,offer->span);
    }
}

static void dino_poll_crossing_in_worker(void *manager,uint64_t actor,const unsigned char *stream){
    if(!actor||actor!=dino_route_job_actor||!readable(stream,0x150)||
       !TryAcquireSRWLockExclusive(&dino_crossing_candidate_lock))return;
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    FPDinoCrossingOffer *offer=&candidate->offer;
    FPDinoMoveContext move;
    FPDinosaurBankExit goal;
    memcpy(&goal,stream+0xa0,sizeof(goal));
    // Dispatch and result publication may use different controllers. Adopt
    // the result controller before allocating any controller-owned regions.
    void *worker=dino_route_job_publisher;
    if(candidate->state==FP_DINO_CROSSING_PROVING&&offer->move.bridge_entrance&&
       offer->owner.actor==actor&&worker!=offer->publisher&&
       candidate->worker_leg_status==FP_DINO_LEG_WAITING&&
       !candidate->pair.to_bank.corridor.data&&!candidate->pair.onward.corridor.data&&
       dinosaur_same_position(goal,offer->destination,.25f)&&
       readable(worker,0x2e0)&&read_pointer(worker,0x2c8)==(uintptr_t)manager&&
       dino_same_move(&move,actor,offer->move.dispatcher)&&move.command==offer->owner.task&&
       move.grid==offer->move.grid&&dino_crossing_owner_matches(move,worker)){
        void *navigation=dino_route_navigation(worker);
        if(navigation){
            offer->publisher=worker;
            offer->navigation=navigation;
            candidate->pair.to_bank.navigation=navigation;
            candidate->pair.onward.navigation=navigation;
            startup_log_line("DINOSAUR BRIDGE WORKER adopted result controller\r\n");
        }
    }
    if(candidate->state>=FP_DINO_CROSSING_PROVING&&candidate->state<=FP_DINO_CROSSING_CORRIDOR&&
       !candidate->proof_nodes_only&&offer->move.bridge_entrance&&offer->owner.actor==actor&&
       offer->publisher==dino_route_job_publisher&&read_pointer(offer->publisher,0x2c8)==(uintptr_t)manager&&
       dino_route_navigation(offer->publisher)==offer->navigation&&
       dino_same_move(&move,actor,offer->move.dispatcher)&&move.command==offer->owner.task&&
       move.grid==offer->move.grid&&readable(move.grid,0x828)&&
       read_u32(move.grid,0x824)==offer->owner.grid_revision&&
       dinosaur_same_position(goal,offer->destination,.25f)){
        if(candidate->state==FP_DINO_CROSSING_PROVING){
            if(candidate->worker_leg_status==FP_DINO_LEG_WAITING){
                FPDinoCorridorMethods methods=dino_stock_corridor;
                methods.expand=dino_worker_expand_crossing;
                FPDinoWaypointConverter converter=dino_stock_converter;
                converter.convert=dino_worker_convert_crossing;
                candidate->worker_leg_status=dino_poll_paired_legs(&candidate->pair,methods,converter,
                    offer->navigation,offer->owner.world,offer->owner.grid_revision,candidate->points[0],
                    sizeof(candidate->points[0]),candidate->points[1],sizeof(candidate->points[1]));
            }
        }else{
            dino_assemble_crossing_in_worker(candidate,move);
        }
    }
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
}

static uintptr_t dino_before_route_publication(void *manager,float *distance,uint64_t actor,
                                                unsigned char *stream){
    stock_dino_motion_distance(manager,distance,actor);
    dino_poll_crossing_in_worker(manager,actor,stream);
    int action=dino_take_crossing_stream(manager,actor,stream,distance);
    if(action==FP_DINO_PUBLISH_CROSSING)return guest_context_base+wb_refs[336];
    /* Published waypoints use the same lookahead gate as a stock route. */
    if(action==FP_DINO_PACE_CROSSING)return guest_context_base+wb_refs[338];
    if(action==FP_DINO_WAIT_CROSSING)return guest_context_base+wb_refs[342];
    return guest_context_base+(stream[0x127]?wb_refs[331]:wb_refs[338]);
}

