/* Check the active cursor and handle waypoint publication. */
/* Check the live cursor as well as newly converted paths. Stock can
   keep serving a path that was built before the dinosaur reached a deck. */
static unsigned char dino_feed_waypoint(void *manager,uint64_t actor,
                                        void *stream,uint64_t key){
    unsigned char *state=stream;
    size_t count;
    const unsigned char *records;
    memcpy(&count,state,sizeof(count));
    memcpy(&records,state+8,sizeof(records));
    unsigned cursor=read_u32(state,0x144);
    if(cursor>=count||count>SIZE_MAX/FP_DINOSAUR_WAYPOINT_BYTES)return 0;
    const unsigned char *next=records+(size_t)cursor*FP_DINOSAUR_WAYPOINT_BYTES;
    _Alignas(16) float position[4];
    memcpy(position,next,sizeof(position));

    if(actor&&atomic_load(&water_world_active)&&atomic_load(&dino_terrain_ready)){
        AcquireSRWLockShared(&dinosaur_contact_lock);
        FPDinosaurContact contact=dinosaur_contacts[(actor^(actor>>32))&255];
        ReleaseSRWLockShared(&dinosaur_contact_lock);
        const FPSpanSnapshot *snapshot=cached_spans();
        if(contact.id==actor&&contact.generation==snapshot->generation&&
           contact.span<snapshot->count&&GetTickCount()-contact.tick<=400){
            FPDinosaurBankExit edge;
            unsigned span;
            size_t first;
            FPDinosaurBankExit from={contact.x,0,contact.z};
            if(dino_trace_route_edge(snapshot,contact.span,from,next,1,&edge,&span,&first)){
                FPGVector remaining={count-cursor,next,count-cursor};
                void *navigation=dino_route_navigation(dino_route_job_publisher);
                if(!dino_check_stock_exit(snapshot,contact,&remaining,navigation,0)){
                    dino_trace_stage(512,"waypoint-held",actor,cursor);
                    return 0;
                }
            }else if(count-cursor>1&&actor!=atomic_load(&dino_crossing_actor)){
                float after[3];
                memcpy(after,next+FP_DINOSAUR_WAYPOINT_BYTES,sizeof(after));
                if(dino_side_candidate(snapshot,&contact,position,after))
                    dino_visit_stage(actor,DINO_VISIT_CANDIDATE,0,0);
            }
        }
    }
    // Sample only the active bridge stream at entry and at each deck waypoint.
    int sample_feed=0;
    if(actor&&atomic_load(&dino_crossing_actor)==actor&&
       TryAcquireSRWLockShared(&dino_crossing_candidate_lock)){
        const FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
        const size_t first_deck=candidate->route.approach.count;
        sample_feed=candidate->published_stream==stream&&candidate->published_records==records&&
            (cursor==0||(cursor+1>=first_deck&&cursor<=first_deck+FP_DINO_BRIDGE_CROSSING_POINTS));
        ReleaseSRWLockShared(&dino_crossing_candidate_lock);
    }
    _Alignas(16) float before[4]={0},after[4]={0};
    if(sample_feed)stock_dino_motion_distance(manager,before,actor);
    dino_trace_waypoint(manager,actor,position,key);
    if(sample_feed){
        stock_dino_motion_distance(manager,after,actor);
        char line[245];
        snprintf(line,sizeof(line),
            "DINOSAUR BRIDGE FEED actor=%llx cursor=%u xyz=%.2f,%.2f,%.2f key=%llx queued=%.2f->%.2f\r\n",
            (unsigned long long)actor,cursor,position[0],position[1],position[2],
            (unsigned long long)key,before[0],after[0]);
        startup_log_line(line);
    }
    cursor=read_u32(state,0x144)+1;
    memcpy(state+0x144,&cursor,sizeof(cursor));
    return 1;
}

static void dino_trace_stream_publish(void *manager,uint64_t actor,const void *stream){
    if(!dino_accept_bank_stream(manager,actor,stream)){dino_visit_stage(actor,DINO_VISIT_BANK,0,0);return;}
    if(!atomic_load(&dino_water_stream_trace_complete)&&!atomic_load(&dino_water_banks_ready)&&
       atomic_load(&water_world_active)){
        AcquireSRWLockShared(&dino_water_trace_lock);
        FPDinoWaterRouteTrace trace=dino_water_pending_trace;
        ReleaseSRWLockShared(&dino_water_trace_lock);
        if(actor){
            const FPSpanSnapshot *snapshot=cached_spans();
            FPDinosaurContact contact;
            AcquireSRWLockShared(&dinosaur_contact_lock);
            contact=dinosaur_contacts[(actor^(actor>>32))&255];
            ReleaseSRWLockShared(&dinosaur_contact_lock);
            if(contact.generation==snapshot->generation&&contact.id==actor&&
               GetTickCount()-contact.tick<=400&&contact.span<snapshot->count&&readable(stream,16)){
                size_t count;
                const void *records;
                memcpy(&count,stream,sizeof(count));
                memcpy(&records,(const char *)stream+8,sizeof(records));
                FPDinosaurBankExit origin={contact.x,0,contact.z},edge;
                unsigned exit_span;
                size_t exit_index;
                if(count&&count<=SIZE_MAX/FP_DINOSAUR_WAYPOINT_BYTES&&
                   readable(records,count*FP_DINOSAUR_WAYPOINT_BYTES)&&
                   dino_trace_route_edge(snapshot,contact.span,origin,records,count,&edge,&exit_span,&exit_index)){
                    if(trace.actor!=actor||trace.generation!=snapshot->generation||
                       GetTickCount()-trace.tick>15000)trace=(FPDinoWaterRouteTrace){0};
                    trace.actor=actor;
                    trace.generation=snapshot->generation;
                    trace.span=exit_span;
                    trace.tick=GetTickCount();
                    FPDinosaurBankExit samples[FP_DINO_EDGE_PROBE_POINTS];
                    unsigned landings=dino_trace_landings(edge,
                        (const unsigned char *)records+exit_index*FP_DINOSAUR_WAYPOINT_BYTES,
                        count-exit_index,samples);
                    if(landings){
                        AcquireSRWLockExclusive(&dino_water_trace_lock);
                        if(!atomic_load(&dino_water_stream_trace_complete)&&!atomic_load(&dino_water_banks_ready)){
                            dino_pending_exit.route=trace;
                            dino_pending_exit.edge=edge;
                            memcpy(dino_pending_exit.landings,samples,landings*sizeof(*samples));
                            dino_pending_exit.landing_count=landings;
                            dino_pending_exit.points=count;
                            ++dino_pending_exit.serial;
                            atomic_store(&dino_water_stream_trace_complete,1);
                        }
                        ReleaseSRWLockExclusive(&dino_water_trace_lock);
                    }
                }
            }
        }
    }
    if(actor&&readable(stream,sizeof(uintptr_t)))
        dino_visit_stage(actor,DINO_VISIT_STREAM,0,read_pointer(stream,0)!=0);
    stock_dino_stream_publish(manager,actor,stream);
}
