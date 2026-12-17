/* Own outstanding ground queries and retire their results with the candidate. */
static void dino_clear_crossing_candidate(FPDinoCrossingCandidate *candidate,int engine_live){
    if(engine_live){
        for(unsigned i=0;i<2;i++){
            if(candidate->joins[i].data)
                dino_release_corridor(dino_stock_corridor,candidate->offer.navigation,&candidate->joins[i]);
            if(candidate->bank_refs[i].data)
                dino_release_corridor(dino_stock_corridor,candidate->offer.navigation,&candidate->bank_refs[i]);
        }
        dino_cancel_leg(&candidate->pair.to_bank,dino_stock_corridor);
        dino_cancel_leg(&candidate->pair.onward,dino_stock_corridor);
        if(candidate->crossing_corridor.data)
            dino_release_corridor(dino_stock_corridor,candidate->offer.navigation,&candidate->crossing_corridor);
        if(candidate->regions.navigation)
            dino_release_crossing_regions(&candidate->regions,candidate->offer.navigation);
    }else{
        FPDinoLegBuild *legs[]={&candidate->pair.to_bank,&candidate->pair.onward};
        for(unsigned i=0;i<2;i++){
            unsigned state=atomic_load(&legs[i]->query.state);
            if(state!=FP_DINO_QUERY_IDLE&&state!=FP_DINO_QUERY_COMPLETE)return;
        }
        for(unsigned i=0;i<2;i++){
            if(legs[i]->corridor.data)dino_stock_corridor.release_memory(&legs[i]->corridor);
            legs[i]->corridor=(FPDinoNativeCorridor){0};
            legs[i]->navigation=NULL;
            atomic_store(&legs[i]->query.state,FP_DINO_QUERY_IDLE);
        }
        for(unsigned i=0;i<candidate->regions.count;i++)
            if(candidate->regions.region[i].data)
                dino_stock_corridor.release_memory(&candidate->regions.region[i]);
        candidate->regions=(FPDinoCrossingRegions){0};
        for(unsigned i=0;i<2;i++){
            if(candidate->joins[i].data)dino_stock_corridor.release_memory(&candidate->joins[i]);
            if(candidate->bank_refs[i].data)dino_stock_corridor.release_memory(&candidate->bank_refs[i]);
        }
        if(candidate->crossing_corridor.data)
            dino_stock_corridor.release_memory(&candidate->crossing_corridor);
        candidate->crossing_corridor=(FPDinoNativeCorridor){0};
    }
    if(candidate->stream.data){
        dino_stock_converter.release(&candidate->stream);
        candidate->stream=(FPGVector){0};
    }
    candidate->published_stream=candidate->published_records=NULL;
    candidate->published_count=0;
    candidate->grid_refresh_started=0;
    candidate->protected_stop_tick=0;
    candidate->deck_contact=(FPDinosaurContact){0};
    atomic_store(&dino_crossing_actor,0);
    atomic_store(&dino_preparing_crossing_actor,0);
    memset(candidate->joins,0,sizeof(candidate->joins));
    memset(candidate->bank_refs,0,sizeof(candidate->bank_refs));
    candidate->state=candidate->proof_nodes_only=candidate->join_mask=0;
}

static void dino_retire_crossing_candidate(int engine_live){
    AcquireSRWLockExclusive(&dino_crossing_candidate_lock);
    FPDinoCrossingCandidate *candidate=&dino_crossing_candidate;
    if(candidate->state){
        const FPDinoCrossingOffer *offer=&candidate->offer;
        if(engine_live&&offer->owner.world==atomic_load(&dino_route_stop_world)&&
           dino_route_navigation(offer->publisher)==offer->navigation)
            dino_clear_crossing_candidate(candidate,1);
        else if(!engine_live)dino_clear_crossing_candidate(candidate,0);
    }
    ReleaseSRWLockExclusive(&dino_crossing_candidate_lock);
}

static int dino_submit_crossing_ground_proof(FPDinoPairedBuild *pair,
    const FPDinoProofProvider *provider,const FPSpan *span,unsigned entry,
    FPDinosaurBankExit origin,FPDinosaurBankExit destination,FPDinosaurTerrainView *terrain,
    FPDinosaurBridgeCrossing *crossing,void *near_nodes,void *far_nodes,size_t node_bytes){
    FPSurveyGrid grid;
    FPDinosaurBankExit ends[2][2];
    if(!survey_grid(provider->grid,&grid)){
        startup_log_line("DINOSAUR BANK START movement grid unavailable\r\n");
        return 0;
    }
    if(!dinosaur_crossing_ground_legs(span,entry,origin,destination,
            dinosaur_dry_bank_y,terrain,crossing,ends)){
        FPDinosaurBridgeCrossing banks;
        const int dry_banks=dinosaur_bridge_crossing(span,entry,dinosaur_dry_bank_y,terrain,&banks);
        const float ground=dinosaur_dry_bank_y(terrain,origin.x,origin.z);
        char line[220];
        snprintf(line,sizeof(line),
                 "DINOSAUR BANK START geometry rejected banks=%d origin=%.3f,%.3f,%.3f ground=%.3f goalY=%.3f\r\n",
                 dry_banks,origin.x,origin.y,origin.z,ground,destination.y);
        startup_log_line(line);
        return 0;
    }
    uint32_t cells[2][2];
    for(unsigned i=0;i<2;i++)for(unsigned j=0;j<2;j++)
        if(!fpg_cell(ends[i][j].x,ends[i][j].z,grid.ox,grid.oz,grid.step,grid.nx,grid.nz,
                     &cells[i][j])){
            char line[160];
            snprintf(line,sizeof(line),"DINOSAUR BANK START endpoint outside movement grid leg=%u end=%u x=%.3f z=%.3f\r\n",
                     i,j,ends[i][j].x,ends[i][j].z);
            startup_log_line(line);
            return 0;
        }
    const uint64_t first=atomic_fetch_add(&dino_query_serial,2)+2,ids[]={first,first+1};
    const int submitted=dino_start_paired_legs(pair,provider,ends,cells,ids,near_nodes,far_nodes,node_bytes);
    if(!submitted)startup_log_line("DINOSAUR BANK START paired request setup rejected\r\n");
    return submitted;
}

static int dino_begin_crossing_proof(FPDinoCrossingCandidate *candidate,const FPSpan *span,
                                     FPDinosaurTerrainView *terrain){
    const FPDinoCrossingOffer *offer=&candidate->offer;
    const FPDinoProofProvider provider={
        .queries={NULL,dino_private_submit,dino_private_cancel,NULL,fpg_engine_release},
        .grid=offer->move.grid,.navigation=offer->navigation,
        .result_vtable=guest_context_base+wb_refs[385],.stock=&offer->move.proof_template,
        .world=offer->owner.world,.revision=offer->owner.grid_revision,
        .position_w=offer->move.target[7]
    };
    FPDinosaurBankExit origin=offer->origin;
    const float ground=dinosaur_dry_bank_y(terrain,origin.x,origin.z);
    if(isfinite(ground)&&fabsf(origin.y-ground)>.5f){
        const unsigned slot=(offer->owner.actor^(offer->owner.actor>>32))&255;
        AcquireSRWLockShared(&dino_recent_pose_lock);
        const FPDinoRecentPose pose=dino_recent_poses[slot];
        ReleaseSRWLockShared(&dino_recent_pose_lock);
        unsigned entry;
        if(pose.actor==offer->owner.actor&&pose.world==offer->owner.world&&
           GetTickCount()-pose.tick<=400&&fabsf(pose.position.y-ground)<=.5f&&
           hypotf(pose.position.x-origin.x,pose.position.z-origin.z)<=.5f&&
           dinosaur_crossing_direction(span,pose.position,offer->destination,&entry)&&entry==offer->entry){
            origin.y=ground;
            startup_log_line("DINOSAUR BANK START confirmed dry origin from recent pose\r\n");
        }
    }
    return dino_submit_crossing_ground_proof(&candidate->pair,&provider,span,offer->entry,
        origin,offer->destination,terrain,&candidate->crossing,
        candidate->nodes[0],candidate->nodes[1],sizeof(candidate->nodes[0]));
}
