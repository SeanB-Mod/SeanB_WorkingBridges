/* Install the shared hook table for all actor types. Keep validation ahead of game writes. */
static int install_guest_calls(void){
    unsigned char *base=(unsigned char*)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER*)base;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return startup_failure("DOS header");
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64*)(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||!wb_ready||nt->OptionalHeader.SizeOfImage!=wb_size)return startup_failure("game version");
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        if(i>=FP_DINOSAUR_WATER_GOAL_SITE)continue;
        if(memcmp(base+fp_sites[i]-8,fp_guards[i],21))return startup_failure("hook guard");
    }
#ifdef FP_DINO_JOINT_DECK
    static const unsigned char joint_guard[]={0x0f,0x29,0x44,0x24,0x20,0x49,0x8b,0xd7,0x48,0x8b,0xcb,0xe8,0xd2,0xac,0xff,0xff,0x48,0x81,0xc3,0xb0,0x07,0,0};
    if(memcmp(base+fp_sites[FP_DINO_JOINT_SITE]-11,joint_guard,sizeof(joint_guard)))return startup_failure("joint contact layout");
#endif
    if(!dinosaur_water_goal_layout(base))return startup_failure("dinosaur water goal layout");
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    if(read_pointer(base,fp_sites[FP_DINO_TRANSFORM_ACTION_SITE])!=(uintptr_t)(base+wb_refs[99])||
       read_pointer(base,fp_sites[FP_DINO_TRANSFORM_ACTION_ALT_SITE])!=(uintptr_t)(base+wb_refs[99]))
        return startup_failure("dinosaur transform action guard");
    if(read_pointer(base,fp_sites[FP_DINO_WANDER_EVAL_SITE])!=(uintptr_t)(base+wb_refs[81]))
        return startup_failure("dinosaur wandering evaluator guard");
    if(read_pointer(base,fp_sites[FP_DINO_REACH_TICK_SITE])!=(uintptr_t)(base+wb_refs[83]))
        return startup_failure("dinosaur reachability tick guard");
    if(read_pointer(base,fp_sites[FP_DINO_REACH_START_SITE])!=(uintptr_t)(base+wb_refs[82]))
        return startup_failure("dinosaur reachability start guard");
    static const unsigned char dispatch_gate_guard[]={0xe8,0x8b,0x10,0,0,0x84,0xc0,0x0f,0x85,0x40,0x03,0,0};
    if(memcmp(base+fp_sites[FP_DINO_DISPATCH_GATE_SITE],dispatch_gate_guard,sizeof(dispatch_gate_guard)))
        return startup_failure("dinosaur movement dispatcher gate guard");
    static const unsigned char wb_reach_inline_guard[3][11]={{232,46,179,15,0,139,133,208,0,0,0},{232,158,179,15,0,139,133,208,0,0,0},{232,46,179,15,0,139,133,208,0,0,0}};
#define reach_inline_guard (wb_reach_inline_guard[wb_version])

    static const unsigned char reach_direct_guard[]={
        0xe8,0x87,0xc7,0xfd,0xff,0x4c,0x8d,0x85,0xe8,0x00,0x00,0x00};
    if(memcmp(base+fp_sites[FP_DINO_REACH_INLINE_SITE],reach_inline_guard,sizeof(reach_inline_guard))||
       memcmp(base+fp_sites[FP_DINO_REACH_DIRECT_SITE],reach_direct_guard,sizeof(reach_direct_guard)))
        return startup_failure("dinosaur final reachability request guard");
    static const unsigned char wb_reach_submit_guard[3][11]={{232,80,174,162,254,139,141,232,0,0,0},{232,144,170,162,254,139,141,232,0,0,0},{232,224,207,162,254,139,141,232,0,0,0}};
#define reach_submit_guard (wb_reach_submit_guard[wb_version])

    if(memcmp(base+fp_sites[FP_DINO_REACH_SUBMIT_SITE],reach_submit_guard,sizeof(reach_submit_guard)))
        return startup_failure("dinosaur reachability submission guard");
    static const unsigned char goal_provider_guard[]={
        0x48,0x8b,0x01,0x4c,0x8b,0xf1,0xff,0x50,0x28,
        0x45,0x8b,0x46,0x10,0x48,0x8d,0x55,0xe7
    };
    if(memcmp(base+fp_sites[FP_DINO_GOAL_PROVIDER_SITE]-3,goal_provider_guard,
              sizeof(goal_provider_guard)))return startup_failure("dinosaur goal provider guard");
    static const unsigned char result_handoff_guard[]={
        0x48,0x8b,0x52,0x78,0x48,0x89,0x44,0x24,0x20,0xe8,0x2b,0x30,0x00,0x00,
        0x48,0x8d,0x4c,0x24,0x40
    };
    if(memcmp(base+fp_sites[FP_DINO_RESULT_HANDOFF_SITE]-9,result_handoff_guard,
              sizeof(result_handoff_guard)))return startup_failure("dinosaur result handoff guard");
    static const unsigned char result_handoff_alt_guard[]={
        0x48,0x8b,0x52,0x78,0x48,0x89,0x44,0x24,0x20,0xe8,0x4c,0x2d,0x00,0x00,
        0x4c,0x8b,0x6c,0x24,0x48
    };
    static const unsigned char result_handoff_other_guard[]={
        0x48,0x8b,0x52,0x78,0x48,0x89,0x44,0x24,0x20,0xe8,0x4e,0xe1,0x00,0x00,
        0x49,0x8b,0x4e,0x18
    };
    if(memcmp(base+fp_sites[FP_DINO_RESULT_HANDOFF_ALT_SITE]-9,result_handoff_alt_guard,
              sizeof(result_handoff_alt_guard))||
       memcmp(base+fp_sites[FP_DINO_RESULT_HANDOFF_OTHER_SITE]-9,result_handoff_other_guard,
              sizeof(result_handoff_other_guard)))return startup_failure("additional dinosaur result guards");
    static const unsigned char wb_waypoint_guard[3][21]={{139,76,8,16,15,41,69,167,232,52,121,192,254,255,134,68,1,0,0,72,141},{139,76,8,16,15,41,69,167,232,196,118,192,254,255,134,68,1,0,0,72,141},{139,76,8,16,15,41,69,167,232,196,154,192,254,255,134,68,1,0,0,72,141}};
#define waypoint_guard (wb_waypoint_guard[wb_version])

    static const unsigned char waypoint_hold_guard[]={
        0x44,0x38,0xa6,0x40,0x01,0x00,0x00,0x0f,0x85,0x4f,0x02,0x00,0x00,
        0x44,0x38,0xa6,0x48,0x01,0x00,0x00,0x0f,0x84,0x42,0x02,0x00,0x00,
        0x8b,0x86,0x44,0x01,0x00,0x00,0x48,0x3b,0x06,0x0f,0x82,0x33,0x02,0x00,0x00
    };
    static const unsigned char stream_primary_guard[]={
        0x8b,0x17,0x4c,0x8b,0xc6,0x49,0x8b,0x0e,0xe8,0x13,0x4c,0xff,0xff,
        0x49,0x8b,0x0e,0x49,0x8b,0x17,0x48,0x8b
    };
    static const unsigned char stream_alternate_guard[]={
        0x8b,0x17,0x4c,0x8b,0xc6,0x49,0x8b,0x0e,0xe8,0x03,0x49,0xff,0xff,
        0x49,0x8b,0x06,0x48,0x8b,0x98,0x60,0x04
    };
    static const unsigned char bank_terrain_guard[]={
        0x48,0x8b,0x0c,0xc8,0xeb,0x02,0x33,0xc9,0xe8,0x63,0x28,0xfd,0xff,0x48,0x8b,0x03,0x48,0x8b,0x48,0x18,0x48};
    static const unsigned char dino_route_stop_guard[]={
        0x4f,0x8b,0x04,0x28,0x48,0x8b,0xd3,0x48,0x8b,0x8d,0xd0,0x02,0x00,0x00,
        0xe8,0xbb,0x55,0x00,0x00,
        0x80,0xbc,0x24,0xd0,0x00,0x00,0x00,0x00
    };
    static const unsigned char wb_dino_dispatch_guard[3][23]={{72,139,12,200,235,3,72,139,203,232,94,175,254,255,72,139,7,139,13,233,228,239,1},{72,139,12,200,235,3,72,139,203,232,94,175,254,255,72,139,7,139,13,217,224,239,1},{72,139,12,200,235,3,72,139,203,232,94,175,254,255,72,139,7,139,13,137,229,239,1}};
#define dino_dispatch_guard (wb_dino_dispatch_guard[wb_version])

    static const unsigned char dino_move_settings_guard[]={
        0x0f,0x29,0x44,0x24,0x60,0x0f,0x29,0x4c,0x24,0x70,
        0xe8,0xe9,0x16,0x00,0x00,0x48,0x83,0xc7,0x70,0x49,0x83,0xc6,0x70
    };
    static const unsigned char dino_full_query_guard[]={
        0x4c,0x8d,0x46,0x18,0x48,0x8d,0x95,0x50,0x01,0x00,0x00,0xe8,0xc0,0x87,0xfd,0xff,0x48,0x8b,0xd7,0x48,0x8b,0x18};
    static const unsigned char dino_job_guard[]={0x48,0x8b,0xd3,0xe8,0xe2,0x00,0x00,0x00,0x4c,0x8b,0x46,0x10};
    static const unsigned char dino_job_alt_guard[]={0x48,0x8b,0xcd,0xe8,0x11,0xd0,0xff,0xff,0x4c,0x8b,0x46,0x10};
    static const unsigned char wb_dino_convert_sites_guard[3][3][12]={{{72,137,68,36,32,232,238,234,146,255,132,192},{72,137,68,36,32,232,121,233,146,255,132,192},{72,137,68,36,32,232,157,231,146,255,132,192}},{{72,137,68,36,32,232,126,234,146,255,132,192},{72,137,68,36,32,232,9,233,146,255,132,192},{72,137,68,36,32,232,45,231,146,255,132,192}},{{72,137,68,36,32,232,94,239,146,255,132,192},{72,137,68,36,32,232,233,237,146,255,132,192},{72,137,68,36,32,232,13,236,146,255,132,192}}};
#define dino_convert_sites_guard (wb_dino_convert_sites_guard[wb_version])

    static const unsigned char dino_position_guard[]={
        0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x56,0x57,0x41,0x56,
        0x48,0x81,0xec,0x10,0x01,0x00,0x00,0x48,0x8d,0xb9,0xf8,0x05,0x00,0x00
    };
    static const unsigned char dino_convert_guard[]={
        0x48,0x8b,0xc4,0x4c,0x89,0x48,0x20,0x48,0x89,0x50,0x10,0x55,0x53,0x57,
        0x48,0x8d,0x6c,0x24,0x90,0x48,0x81,0xec,0x70,0x01,0x00,0x00
    };
    static const unsigned char dino_waypoint_free_guard[]={
        0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x59,0x08,0x48,0x85,0xdb,0x74,0x43
    };
    static const unsigned char dino_expand_guard[]={
        0x4c,0x89,0x4c,0x24,0x20,0x55,0x53,0x56,0x41,0x56,0x41,0x57,
        0x48,0x8d,0x6c,0x24,0xe1,0x48,0x81,0xec,0xa0,0x00,0x00,0x00
    };
    static const unsigned char wb_dino_crossing_publish_guard[3][22]={{232,212,131,192,254,15,40,117,151,68,56,166,39,1,0,0,15,132,175,6,0,0},{232,100,129,192,254,15,40,117,151,68,56,166,39,1,0,0,15,132,175,6,0,0},{232,100,165,192,254,15,40,117,151,68,56,166,39,1,0,0,15,132,175,6,0,0}};
#define dino_crossing_publish_guard (wb_dino_crossing_publish_guard[wb_version])

    static const unsigned char dino_crossing_native_publish_guard[]={
        0x49,0x8b,0x17,0x4c,0x8b,0xc6,0x49,0x8b,0x0e,0xe8,0x03,0x49,0xff,0xff
    };
    static const unsigned char dino_crossing_native_feed_guard[]={
        0x44,0x38,0xa6,0x40,0x01,0x00,0x00,0x0f,0x84,0x3d,0x01,0x00,0x00
    };
    static const unsigned char dino_region_ready_guard[]={
        0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,
        0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x20,0x4c,0x8b,0x7a,0x20
    };
    static const unsigned char dino_corridor_release_guard[]={
        0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,
        0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x40
    };
    if(read_pointer(base,fp_sites[FP_DINO_STOP_ACTION_SITE])!=(uintptr_t)(base+wb_refs[94]))
        return startup_failure("dinosaur stop action guard");
    static const unsigned char stop_queue_guard[]={0x48,0x8b,0xc4,0x57,0x48,0x81,0xec,0x20,0x01,0x00,0x00,0x48,0x89,0x58,0x10};
    if(memcmp(base+fp_sites[FP_DINO_STOP_QUEUE_SITE],stop_queue_guard,sizeof(stop_queue_guard)))
        return startup_failure("dinosaur stop queue guard");
    if(memcmp(base+fp_sites[FP_DINO_QUEUE_TRANSFORM_SITE],dino_position_guard,sizeof(dino_position_guard)))
        return startup_failure("dinosaur transform queue guard");
    if(!dino_water_route_layout((uintptr_t)base)||
       memcmp(base+fp_sites[FP_DINO_WAYPOINT_SITE]-8,waypoint_guard,sizeof(waypoint_guard))||
       memcmp(base+wb_refs[341],waypoint_hold_guard,sizeof(waypoint_hold_guard))||
       memcmp(base+fp_sites[FP_DINO_STREAM_PRIMARY_SITE]-8,stream_primary_guard,sizeof(stream_primary_guard))||
       memcmp(base+fp_sites[FP_DINO_STREAM_ALTERNATE_SITE]-8,stream_alternate_guard,sizeof(stream_alternate_guard))||
       memcmp(base+fp_sites[FP_DINO_BANK_TERRAIN_SITE]-8,bank_terrain_guard,sizeof(bank_terrain_guard))||
       memcmp(base+fp_sites[FP_DINO_ROUTE_STOP_SITE]-14,dino_route_stop_guard,sizeof(dino_route_stop_guard))||
       memcmp(base+fp_sites[FP_DINO_ROUTE_DISPATCH_SITE]-9,dino_dispatch_guard,sizeof(dino_dispatch_guard))||
       memcmp(base+fp_sites[FP_DINO_MOVE_SETTINGS_SITE]-10,dino_move_settings_guard,sizeof(dino_move_settings_guard))||
       memcmp(base+fp_sites[FP_DINO_FULL_QUERY_SITE]-11,dino_full_query_guard,sizeof(dino_full_query_guard))||
       memcmp(base+fp_sites[FP_DINO_ROUTE_JOB_SITE]-3,dino_job_guard,sizeof(dino_job_guard))||
       memcmp(base+fp_sites[FP_DINO_ROUTE_JOB_ALT_SITE]-3,dino_job_alt_guard,sizeof(dino_job_alt_guard))||
       memcmp(base+fp_sites[FP_DINO_CONVERT_PRIMARY_SITE]-5,dino_convert_sites_guard[0],12)||
       memcmp(base+fp_sites[FP_DINO_CONVERT_SECONDARY_SITE]-5,dino_convert_sites_guard[1],12)||
       memcmp(base+fp_sites[FP_DINO_CONVERT_TERTIARY_SITE]-5,dino_convert_sites_guard[2],12)||
       memcmp(base+wb_refs[313],dino_position_guard,sizeof(dino_position_guard))||
       memcmp(base+wb_refs[182],dino_convert_guard,sizeof(dino_convert_guard))||
       memcmp(base+wb_refs[2],dino_waypoint_free_guard,sizeof(dino_waypoint_free_guard))||
       memcmp(base+wb_refs[179],dino_expand_guard,sizeof(dino_expand_guard))||
       memcmp(base+wb_refs[181],dino_region_ready_guard,sizeof(dino_region_ready_guard))||
       memcmp(base+fp_sites[FP_DINO_CROSSING_PUBLISH_SITE],dino_crossing_publish_guard,sizeof(dino_crossing_publish_guard))||
       memcmp(base+wb_refs[336],dino_crossing_native_publish_guard,sizeof(dino_crossing_native_publish_guard))||
       memcmp(base+wb_refs[339],dino_crossing_native_feed_guard,sizeof(dino_crossing_native_feed_guard))||
       memcmp(base+wb_refs[180],dino_corridor_release_guard,sizeof(dino_corridor_release_guard)))
        return startup_failure("dinosaur water route probe layout");
#endif
    if(memcmp(base+wb_refs[207],fpnf_height_guard,sizeof(fpnf_height_guard)))return startup_failure("native feeder observer callee guard");
    if(!actual_layout_valid((uintptr_t)base))return startup_failure("actual Ranger trajectory layout");
    if(memcmp(base+wb_refs[233],fp_shortcut_guard,sizeof(fp_shortcut_guard)))return startup_failure("vehicle shortcut callee guard");
    if(memcmp(base+wb_refs[174],vp_append_guard,sizeof(vp_append_guard))||memcmp(base+wb_refs[2],vp_free_guard,sizeof(vp_free_guard))||memcmp(base+wb_refs[252],vp_replan_guard,sizeof(vp_replan_guard)))return startup_failure("native connected-route ownership guards");
    static const unsigned char bank_lookup_guard[16]={0x48,0x89,0x5c,0x24,0x10,0x4c,0x89,0x44,0x24,0x18,0x55,0x56,0x57,0x48,0x83,0xec};
    if(memcmp(base+wb_refs[50],bank_lookup_guard,16))return startup_failure("guest destination lookup guard");
    for(unsigned i=0;i<7;i++)if(memcmp(base+fp_sites[33+i]-64,bank_step_guards[i],160))return startup_failure("guest pending-step layout guard");
    guest_context_base=(uintptr_t)base;
    bank_row_lookup=(FPBankRowLookup)(base+wb_refs[50]);
    if(!bank_exit_layout_matches(base))return startup_failure("guest bank exit native ABI guard");
    bank_resolve=(FPBankResolve)(base+wb_refs[153]);bank_clear=(FPBankClear)(base+wb_refs[168]);bank_walk=(FPBankWalk)(base+wb_refs[166]);
    unsigned char *relay=acquire_guest_relay((uintptr_t)base);
    if(!relay)return startup_failure("relay allocation");
    /* mov rax, destination; jmp rax. The original CALL supplies the return address. */
    unsigned char code[12]={0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xe0};
    if(!vehicle_physical_layout_valid((uintptr_t)base)){startup_failure("vehicle physical layout");free_guest_relay(relay);return 0;}
    if(!vehicle_route_layout_valid((uintptr_t)base)){startup_failure("vehicle route layout");free_guest_relay(relay);return 0;}
    uintptr_t destinations[2]={(uintptr_t)&fp_guest_context_relay,(uintptr_t)&bridge_annotation};
    for(unsigned i=0;i<2;i++){
        memcpy(code+2,&destinations[i],8);memcpy(relay+i*16,code,sizeof(code));
    }
    /* The verified caller keeps its cache owner in r13. Supply it as diagnostic arg4. */
    const unsigned char owner_arg[]={0x4d,0x89,0xe9};
    memcpy(relay+32,owner_arg,3);
    uintptr_t diagnostic=(uintptr_t)&crowd_cost_trial;
    memcpy(code+2,&diagnostic,8);memcpy(relay+35,code,sizeof(code));
    if(emit_slope_relay(relay+relay_offsets[4],(uintptr_t)&source_slope_sample)>relay_offsets[16]-relay_offsets[4]){startup_failure("slope relay overlap");free_guest_relay(relay);return 0;}
    unsigned hslow,vslow;
    size_t hsize=emit_regional_gate_relay(relay+512,(uintptr_t)&regional_gate_h,0,&hslow);
    size_t vsize=emit_regional_gate_relay(relay+1024,(uintptr_t)&regional_gate_v,1,&vslow);
    uintptr_t region_fn=(uintptr_t)&regional_build;memcpy(code+2,&region_fn,8);memcpy(relay+relay_offsets[7],code,sizeof(code));
    unsigned ns0,ne0,ns1,ne1;
    size_t nn0=emit_nature_relay_for_layout(relay+2048,(uintptr_t)&prepare_nature_seed,0,1,&ns0,&ne0);
    size_t nn1=emit_nature_relay_for_layout(relay+2560,(uintptr_t)&consume_nature_seed,1,1,&ns1,&ne1);
    if(nn0>304||nn1>320||!register_nature_unwind(relay,ns0,ne0,ns1,ne1)){startup_failure("nature unwind");free_guest_relay(relay);return 0;}
    unsigned se0,se1;
    size_t sn0=emit_scenery_relay(relay+4096,(uintptr_t)&prepare_scenery_block,0,&se0);
    size_t sn1=emit_scenery_relay(relay+4608,(uintptr_t)&consume_scenery_block,1,&se1);
    if(sn0>512||sn1>512||!register_scenery_unwind(relay,se0,se1)){startup_failure("scenery unwind");free_guest_relay(relay);return 0;}
    if(!register_vehicle_water_depth(relay,(uintptr_t)base)){startup_failure("vehicle water depth unwind");free_guest_relay(relay);return 0;}
    {uintptr_t target=(uintptr_t)&vehicle_shortcut_query;const unsigned char jump[]={0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xe0};memcpy(relay+9280,jump,sizeof(jump));memcpy(relay+9282,&target,8);}
    if(!register_actual_curve(relay)){startup_failure("actual Ranger trajectory unwind");free_guest_relay(relay);return 0;}
    if(!fphv_register_relays(relay,(uintptr_t)base)){startup_failure("hybrid vehicle ABI or unwind");free_guest_relay(relay);return 0;}
    if(!register_entity_route(relay)){startup_failure("entity vehicle routing unwind");free_guest_relay(relay);return 0;}
    if(!register_vp_prepare(relay)){startup_failure("connected vehicle preparation unwind");free_guest_relay(relay);return 0;}
    if(!register_clearance(relay)){startup_failure("bridge clearance unwind");free_guest_relay(relay);return 0;}
    if(!register_final_gate(relay)){startup_failure("final eligibility capture unwind");free_guest_relay(relay);return 0;}
    if(!register_vehicle_slope(relay)){startup_failure("vehicle slope unwind");free_guest_relay(relay);return 0;}
    /* R15 remains the flow-motion query owner until after 6B282C. */
    fphp_emit_submit(relay+7200,(uintptr_t)&fphp_submit);
    uintptr_t regional_search_fn=(uintptr_t)&observe_regional_search;memcpy(code+2,&regional_search_fn,8);memcpy(relay+7776,code,sizeof(code));
    uintptr_t regional_reach_fn=(uintptr_t)&observe_regional_reach;memcpy(code+2,&regional_reach_fn,8);memcpy(relay+7488,code,sizeof(code));
    uintptr_t vh[3]={(uintptr_t)&vehicle_height_avoidance,(uintptr_t)&vehicle_height_target,(uintptr_t)&vehicle_height_route};
    for(unsigned i=0;i<3;i++){memcpy(code+2,&vh[i],8);memcpy(relay+relay_offsets[16+i],code,sizeof(code));}
    if(!register_vehicle_route_context(relay)){startup_failure("vehicle route context unwind");free_guest_relay(relay);return 0;}
    if(!register_vehicle_context(relay,relay_offsets[7],sizeof(code))){startup_failure("vehicle capture unwind");free_guest_relay(relay);return 0;}
    uintptr_t car_fn=(uintptr_t)&observe_car_update;memcpy(code+2,&car_fn,8);memcpy(relay+3200,code,sizeof(code));
    uintptr_t wheel_fn=(uintptr_t)&bridge_wheel_query;memcpy(code+2,&wheel_fn,8);memcpy(relay+3248,code,sizeof(code));
#ifdef FP_DINO_JOINT_DECK
    fp_stock_joint_pair=(FPJointPair)(base+wb_refs[39]);
    uintptr_t pair_target=(uintptr_t)&fp_joint_pair;
    memcpy(code+2,&pair_target,8);memcpy(relay+relay_offsets[FP_DINO_JOINT_SITE],code,sizeof(code));
#endif
    uintptr_t motion_fn=(uintptr_t)&observe_motion_publish;
    /* At publication rbx+0x10 holds the lookup key, and rdi points to the copied transform. */
    const unsigned char motion_args[]={0x4c,0x8b,0x43,0x10,0x49,0x89,0xf9};
    memcpy(relay+3360,motion_args,sizeof(motion_args));
    memcpy(code+2,&motion_fn,8);memcpy(relay+3360+sizeof(motion_args),code,sizeof(code));
    original_motion_notify=(MotionNotify)(base+wb_refs[49]);
    original_dinosaur_world=(DinosaurWorldReader)(base+wb_refs[58]);
    uintptr_t terrain_target=(uintptr_t)&fp_pose_relay;
    memcpy(code+2,&terrain_target,8);memcpy(relay+3296,code,sizeof(code));
    uintptr_t post_fn=(uintptr_t)&observe_post_transform;
    /* rcx is the stock lookup object. Pass loop index, lookup record and transform-array slot. */
    const unsigned char post_args[]={0x4c,0x89,0xe2,0x49,0x89,0xf8,0x4d,0x89,0xe9};
    memcpy(relay+3312,post_args,sizeof(post_args));
    memcpy(code+2,&post_fn,8);memcpy(relay+3321,code,sizeof(code));
    original_post_lookup=(PostLookup)(base+wb_refs[7]);
    fp_foot_original=(uintptr_t)(base+wb_refs[38]);
    uintptr_t foot_target=(uintptr_t)&fp_foot_relay;
    memcpy(code+2,&foot_target,8);memcpy(relay+3400,code,sizeof(code));
    fp_ground_original=(uintptr_t)(base+wb_refs[41]);
    uintptr_t ground_target=(uintptr_t)&fp_ground_relay;
    memcpy(code+2,&ground_target,8);memcpy(relay+3424,code,sizeof(code));
    (void)emit_bridge_prop_relay(relay+8000,(uintptr_t)&bridge_prop_transform);
    original_prop_transform=(FPPropTransform)(base+wb_refs[104]);
    uintptr_t prop_generate=(uintptr_t)&bridge_prop_generate;memcpy(code+2,&prop_generate,8);memcpy(relay+8024,code,sizeof(code));
    original_prop_generate=(FPPropGenerate)(base+wb_refs[107]);
    DWORD old;
    if(!register_regional_gate_unwind(relay,hslow,hsize,vslow,vsize)){startup_failure("regional unwind");free_guest_relay(relay);return 0;}
    if(!register_slope_unwind(relay,48)){startup_failure("slope unwind");free_guest_relay(relay);return 0;}
    uintptr_t travel_targets[2]={(uintptr_t)&trace_travel_transform,(uintptr_t)&trace_travel_position};
    for(unsigned i=0;i<2;i++){memcpy(code+2,&travel_targets[i],8);memcpy(relay+relay_offsets[28+i],code,sizeof(code));}
    uintptr_t guest_prepare_target=(uintptr_t)&trace_guest_nav_prepare;
    memcpy(code+2,&guest_prepare_target,8);memcpy(relay+relay_offsets[30],code,sizeof(code));
    uintptr_t crowd_targets[2]={(uintptr_t)&trace_guest_particles,(uintptr_t)&trace_guest_logical};
    for(unsigned i=0;i<2;i++){memcpy(code+2,&crowd_targets[i],8);memcpy(relay+relay_offsets[31+i],code,sizeof(code));}
    uintptr_t direction_target=(uintptr_t)&fp_guest_direction_relay;
    memcpy(code+2,&direction_target,8);memcpy(relay+4048,code,sizeof(code));
    uintptr_t feed_target=(uintptr_t)&fpnf_local_height;
    memcpy(code+2,&feed_target,8);memcpy(relay+11000,code,sizeof(code));
    /* R8=guest owner wrapper; R9D=particle index. Preserve the two native arguments. */
    const unsigned char guest_animation_args[]={0x49,0x89,0xf0,0x41,0x89,0xe9};
    memcpy(relay+11500,guest_animation_args,sizeof(guest_animation_args));
    uintptr_t guest_animation_trace=(uintptr_t)&trace_guest_animation_value;
    memcpy(code+2,&guest_animation_trace,8);
    memcpy(relay+11500+sizeof(guest_animation_args),code,sizeof(code));
    original_guest_animation_value=(FPGuestAnimationValue)(base+wb_refs[348]);
    memcpy(relay+11532,guest_animation_args,sizeof(guest_animation_args));
    uintptr_t guest_pose_trace=(uintptr_t)&trace_guest_pose_commit;
    memcpy(code+2,&guest_pose_trace,8);
    memcpy(relay+11532+sizeof(guest_animation_args),code,sizeof(code));
    uintptr_t other_pose_trace=(uintptr_t)&trace_guest_other_pose_commit;
    memcpy(code+2,&other_pose_trace,8);
    memcpy(relay+11564,code,sizeof(code));
    /* Supply the locomotion record as the third argument at wb_refs[111]. */
    const unsigned char animation_pose_args[]={0x49,0x89,0xd8};
    memcpy(relay+11596,animation_pose_args,sizeof(animation_pose_args));
    uintptr_t animation_pose_target=(uintptr_t)&trace_guest_animation_pose;
    memcpy(code+2,&animation_pose_target,8);
    memcpy(relay+11596+sizeof(animation_pose_args),code,sizeof(code));
    const unsigned char bone_pose_args[]={0x49,0x89,0xe8,0x49,0x89,0xd9};
    memcpy(relay+11628,bone_pose_args,sizeof(bone_pose_args));
    uintptr_t bone_pose_target=(uintptr_t)&trace_guest_bone_pose;
    memcpy(code+2,&bone_pose_target,8);
    memcpy(relay+11628+sizeof(bone_pose_args),code,sizeof(code));
    uintptr_t physics_pose_target=(uintptr_t)&trace_guest_physics_pose;
    memcpy(code+2,&physics_pose_target,8);
    const unsigned char physics_body_arg[]={0x4c,0x8b,0x0e};
    memcpy(relay+11660,physics_body_arg,sizeof(physics_body_arg));
    memcpy(relay+11660+sizeof(physics_body_arg),code,sizeof(code));
    uintptr_t collision_ground_target=(uintptr_t)&guest_collision_ground;
    memcpy(code+2,&collision_ground_target,8);
    memcpy(relay+11756,code,sizeof(code));
    uintptr_t collision_sample_target=(uintptr_t)&guest_collision_sample;
    memcpy(code+2,&collision_sample_target,8);
    memcpy(relay+11788,code,sizeof(code));
    original_guest_collision_ground=(FPGuestCollisionGround)(base+wb_refs[118]);
    original_guest_collision_sample=(FPGuestCollisionSample)(base+wb_refs[296]);
    uintptr_t guest_transfer_target=(uintptr_t)&guest_transfer_deck_pose;
    memcpy(code+2,&guest_transfer_target,8);
    memcpy(relay+11692,code,sizeof(code));
    uintptr_t guest_clip_target=(uintptr_t)&trace_guest_start_clip;
    memcpy(code+2,&guest_clip_target,8);
    memcpy(relay+11724,code,sizeof(code));
    original_guest_start_clip=(FPGuestStartClip)(base+wb_refs[142]);
    uintptr_t detachment_target=(uintptr_t)&trace_guest_detachment;
    memcpy(code+2,&detachment_target,8);
    memcpy(relay+11820,code,sizeof(code));
    uintptr_t guest_attach_target=(uintptr_t)&guest_attach_deck_parent;
    memcpy(code+2,&guest_attach_target,8);
    memcpy(relay+11852,code,sizeof(code));
    original_guest_attach_parent=(FPGuestAttachParent)(base+wb_refs[60]);
    uintptr_t reaction_reparent_target=(uintptr_t)&guest_reaction_reparent;
    memcpy(code+2,&reaction_reparent_target,8);
    memcpy(relay+11884,code,sizeof(code));
    uintptr_t reaction_source_target=(uintptr_t)&guest_reaction_source_pose;
    memcpy(code+2,&reaction_source_target,8);
    memcpy(relay+11916,code,sizeof(code));
    original_guest_reaction_reparent=(FPGuestReactionReparent)(base+wb_refs[53]);
    original_guest_remove_parent=(FPGuestRemoveParent)(base+wb_refs[59]);
    original_guest_pose_commit=(FPGuestPoseCommit)(base+wb_refs[49]);
    original_guest_compose_pose=(FPGuestComposePose)(base+wb_refs[58]);
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
    original_transfer_local_pose=(void *)(base+wb_refs[51]);
    original_transfer_pose_write=(void *)(base+wb_refs[52]);
    original_body_pose_changed=(void *)(base+wb_refs[347]);
    /* Supply the caller frame holding the verified source pose and world XZ. */
    const unsigned char transfer_xz_arg[]={0x49,0x89,0xe9};
    uintptr_t transfer_trace_target=(uintptr_t)&guest_transfer_terrain_write;
    memcpy(relay+11952,transfer_xz_arg,sizeof(transfer_xz_arg));
    memcpy(code+2,&transfer_trace_target,8);
    memcpy(relay+11952+sizeof(transfer_xz_arg),code,sizeof(code));
    uintptr_t body_trace_target=(uintptr_t)&trace_body_terrain_write;
    memcpy(code+2,&body_trace_target,8);
    /* Pass both 64-bit halves of the native xmm11 translation unchanged. */
    const unsigned char body_pose_args[]={
        0x66,0x4c,0x0f,0x7e,0xda, /* movq rdx, xmm11 */
        0x66,0x4d,0x0f,0x3a,0x16,0xd8,0x01 /* pextrq r8, xmm11, 1 */
    };
    memcpy(relay+11984,body_pose_args,sizeof(body_pose_args));
    memcpy(relay+11984+sizeof(body_pose_args),code,sizeof(code));
#endif
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
    dinosaur_water_goal_bind((uintptr_t)base);
    original_dinosaur_water=(void *)(base+wb_refs[298]);
    const unsigned char dinosaur_water_args[]={0x4c,0x8b,0x0e}; /* mov r9,[rsi] */
    uintptr_t dinosaur_water_target=(uintptr_t)&dinosaur_water_on_route;
    memcpy(relay+12016,dinosaur_water_args,sizeof(dinosaur_water_args));
    memcpy(code+2,&dinosaur_water_target,8);
    memcpy(relay+12016+sizeof(dinosaur_water_args),code,sizeof(code));
#endif
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    dino_water_route_bind((uintptr_t)base);
    const unsigned char waypoint_stream_arg[]={0x4c,0x8b,0xc6}; /* mov r8,rsi */
    unsigned char *waypoint_relay=relay+relay_offsets[FP_DINO_WAYPOINT_SITE];
    uintptr_t waypoint_target=(uintptr_t)&dino_feed_waypoint;
    memcpy(waypoint_relay,waypoint_stream_arg,sizeof(waypoint_stream_arg));
    memcpy(code+2,&waypoint_target,8);
    memcpy(waypoint_relay+sizeof(waypoint_stream_arg),code,sizeof(code));
    uintptr_t stream_target=(uintptr_t)&dino_trace_stream_publish;
    memcpy(code+2,&stream_target,8);
    memcpy(relay+relay_offsets[FP_DINO_STREAM_PRIMARY_SITE],code,sizeof(code));
    const unsigned char bank_terrain_args[]={0x48,0x89,0xda}; /* mov rdx,rbx */
    unsigned char *bank_terrain_relay=relay+relay_offsets[FP_DINO_BANK_TERRAIN_SITE];
    uintptr_t bank_terrain_target=(uintptr_t)&dino_sample_water_banks;
    memcpy(bank_terrain_relay,bank_terrain_args,sizeof(bank_terrain_args));
    memcpy(code+2,&bank_terrain_target,8);
    memcpy(bank_terrain_relay+sizeof(bank_terrain_args),code,sizeof(code));
    uintptr_t dino_stop_target=(uintptr_t)&dino_route_stopped;
    memcpy(code+2,&dino_stop_target,8);
    memcpy(relay+relay_offsets[FP_DINO_ROUTE_STOP_SITE],code,sizeof(code));
    const unsigned char dino_dispatch_args[]={0x48,0x8b,0xd7}; /* mov rdx,rdi */
    unsigned char *dino_dispatch_relay=relay+relay_offsets[FP_DINO_ROUTE_DISPATCH_SITE];
    uintptr_t dino_dispatch_target=(uintptr_t)&dino_dispatch_bank_position;
    memcpy(dino_dispatch_relay,dino_dispatch_args,sizeof(dino_dispatch_args));
    memcpy(code+2,&dino_dispatch_target,8);
    memcpy(dino_dispatch_relay+sizeof(dino_dispatch_args),code,sizeof(code));
    uintptr_t dino_settings_target=(uintptr_t)&dino_consume_move;
    memcpy(code+2,&dino_settings_target,8);
    memcpy(relay+relay_offsets[FP_DINO_MOVE_SETTINGS_SITE],code,sizeof(code));
    const unsigned char dino_query_args[]={0x4c,0x8b,0xcf}; /* mov r9,rdi */
    unsigned char *dino_query_relay=relay+relay_offsets[FP_DINO_FULL_QUERY_SITE];
    uintptr_t dino_query_target=(uintptr_t)&dino_capture_full_query;
    memcpy(dino_query_relay,dino_query_args,sizeof(dino_query_args));
    memcpy(code+2,&dino_query_target,8);
    memcpy(dino_query_relay+sizeof(dino_query_args),code,sizeof(code));
    uintptr_t dino_job_target=(uintptr_t)&dino_run_route_job;
    memcpy(code+2,&dino_job_target,8);
    memcpy(relay+relay_offsets[FP_DINO_ROUTE_JOB_SITE],code,sizeof(code));
    uintptr_t dino_admission_target=(uintptr_t)&dino_convert_with_admission;
    memcpy(code+2,&dino_admission_target,8);
    memcpy(relay+relay_offsets[FP_DINO_CONVERT_PRIMARY_SITE],code,sizeof(code));
    uintptr_t result_handoff_target=(uintptr_t)&dino_observe_result_handoff;
    memcpy(code+2,&result_handoff_target,8);
    memcpy(relay+relay_offsets[FP_DINO_RESULT_HANDOFF_SITE],code,sizeof(code));
    uintptr_t queue_source_target=(uintptr_t)&dino_observe_queue_source;
    memcpy(code+2,&queue_source_target,8);
    memcpy(relay+relay_offsets[FP_DINO_QUEUE_SOURCE_SITE],code,sizeof(code));
    stock_dino_reach_start=(void (*)(void *,const void *,const void *))(base+wb_refs[82]);
    dino_reach_profile_lookup=(uintptr_t)(base+wb_refs[29]);
    uintptr_t reach_submit_target=(uintptr_t)&dino_observe_reach_submit;
    memcpy(code+2,&reach_submit_target,8);
    memcpy(relay+relay_offsets[FP_DINO_REACH_SUBMIT_SITE],code,sizeof(code));
    stock_dino_dispatch_gate=(unsigned char (*)(void *,uint64_t))(base+wb_refs[319]);
    uintptr_t dispatch_gate_target=(uintptr_t)&dino_observe_dispatch_gate;
    memcpy(code+2,&dispatch_gate_target,8);
    memcpy(relay+relay_offsets[FP_DINO_DISPATCH_GATE_SITE],code,sizeof(code));
    stock_dino_reach_queue_lock=(uintptr_t)(base+wb_refs[346]);
    const unsigned char reach_inline_args[]={0x4c,0x8d,0x4d,0xe0}; /* lea r9,[rbp-0x20] */
    unsigned char *reach_inline=relay+relay_offsets[FP_DINO_REACH_INLINE_SITE];
    uintptr_t reach_inline_target=(uintptr_t)&dino_observe_inline_request;
    memcpy(reach_inline,reach_inline_args,sizeof(reach_inline_args));
    memcpy(code+2,&reach_inline_target,8);
    memcpy(reach_inline+sizeof(reach_inline_args),code,sizeof(code));
    uintptr_t reach_direct_target=(uintptr_t)&dino_observe_direct_request;
    memcpy(code+2,&reach_direct_target,8);
    memcpy(relay+relay_offsets[FP_DINO_REACH_DIRECT_SITE],code,sizeof(code));
    uintptr_t transform_target=(uintptr_t)&dino_observe_transform_source;
    memcpy(code+2,&transform_target,8);
    memcpy(relay+relay_offsets[FP_DINO_QUEUE_TRANSFORM_SITE],code,sizeof(code));
    unsigned char *queue_resume=relay+12256;

    uintptr_t queue_continuation=(uintptr_t)(base+wb_refs[314]);
    memcpy(queue_resume,base+wb_refs[313],5);
    memcpy(queue_resume+5,absolute_jump,sizeof(absolute_jump));
    memcpy(queue_resume+5+sizeof(absolute_jump),&queue_continuation,sizeof(queue_continuation));
    unsigned char *transform_resume=relay+12416;
    uintptr_t transform_continuation=(uintptr_t)(base+wb_refs[312]);
    memcpy(transform_resume,base+wb_refs[311],5);
    memcpy(transform_resume+5,absolute_jump,sizeof(absolute_jump));
    memcpy(transform_resume+5+sizeof(absolute_jump),&transform_continuation,sizeof(transform_continuation));
    uintptr_t stop_target=(uintptr_t)&dino_observe_stop_request;
    memcpy(code+2,&stop_target,8);
    memcpy(relay+relay_offsets[FP_DINO_STOP_QUEUE_SITE],code,sizeof(code));
    unsigned char *stop_resume=relay+12480;
    uintptr_t stop_continuation=(uintptr_t)(base+wb_refs[318]);
    memcpy(stop_resume,base+wb_refs[317],11);
    memcpy(stop_resume+11,absolute_jump,sizeof(absolute_jump));
    memcpy(stop_resume+11+sizeof(absolute_jump),&stop_continuation,sizeof(stop_continuation));
    const unsigned char goal_provider_args[]={0x4c,0x8b,0xf1}; /* mov r14,rcx */
    /* Preserve the stock nonvolatile node register before forwarding. */
    unsigned char *goal_provider_relay=relay+relay_offsets[FP_DINO_GOAL_PROVIDER_SITE];
    uintptr_t goal_provider_target=(uintptr_t)&dino_observe_goal_provider;
    memcpy(goal_provider_relay,goal_provider_args,sizeof(goal_provider_args));
    memcpy(code+2,&goal_provider_target,8);
    memcpy(goal_provider_relay+sizeof(goal_provider_args),code,sizeof(code));
    const unsigned char crossing_stream_argument[]={0x4c,0x8b,0xce}; /* mov r9,rsi */
    unsigned char *crossing_relay=relay+relay_offsets[FP_DINO_CROSSING_PUBLISH_SITE];
    uintptr_t crossing_target=(uintptr_t)&dino_before_route_publication;
    memcpy(crossing_relay,crossing_stream_argument,sizeof(crossing_stream_argument));
    memcpy(code+2,&crossing_target,8);
    memcpy(crossing_relay+sizeof(crossing_stream_argument),code,sizeof(code));
#endif
    if(!finish_relay_groups((uintptr_t)base,relay)){
        startup_failure("group protection");free_guest_relay(relay);return 0;
    }
    if(!VirtualProtect(relay,16384,PAGE_EXECUTE_READ,&old)){startup_failure("relay protection");free_guest_relay(relay);return 0;}
    if(!FlushInstructionCache(GetCurrentProcess(),relay,16384)){startup_failure("relay instruction cache");free_guest_relay(relay);return 0;}
    nature_shift_address=(const unsigned*)(base+wb_refs[391]);
    original_wheel_query=(FPWheelQuery)(base+wb_refs[260]);
    original_car_update=(FPCarUpdate)(base+wb_refs[262]);
    original_vehicle_height=(FPVehicleHeightFn)(base+wb_refs[294]);
    original_guest_nav_prepare=(FPGuestNavPrepare)(base+wb_refs[112]);
    original_guest_direction_setter=(FPGuestDirectionSetter)(base+wb_refs[177]);
    original_guest_particle_update=(FPGuestNavPrepare)(base+wb_refs[121]);
    original_guest_logical_update=(FPGuestLogicalUpdate)(base+wb_refs[129]);
    original_travel_transform=(FPTravelRequest)(base+wb_refs[192]);
    original_travel_position=(FPTravelRequest)(base+wb_refs[195]);
    original_sample=(SampleFn)(base+wb_refs[295]);
    original_annotation=(AnnotationFn)(base+wb_refs[345]);
    original_cost=(CostFn)(base+wb_refs[176]);
    original_slope=(SlopeFn)(base+wb_refs[297]);
    actual_pose=(FPActualPose)(base+wb_refs[9]);actual_sample=(FPActualSample)(base+wb_refs[25]);actual_direction_original=(FPActualSample)(base+wb_refs[26]);actual_line=(FPActualLine)(base+wb_refs[15]);actual_resize=(FPActualResize)(base+wb_refs[28]);
    vp_native_append=(FPVPAppend)(base+wb_refs[174]);vp_native_free=(FPVPFree)(base+wb_refs[2]);vp_native_replan=(FPVPReplan)(base+wb_refs[252]);
    fpnf_original_height=(FPNFNativeHeight)(base+wb_refs[207]);
    original_vehicle_shortcut_query=(FPVehicleShortcutQuery)(base+wb_refs[233]);
    original_regional_search=(FPRegionalSearch)(base+wb_refs[292]);
    original_regional_reach=(FPRegionalReach)(base+wb_refs[290]);
    original_reach_submit=(FPReachSubmit)(base+wb_refs[285]);
    original_region_build=(RegionBuildFn)(base+wb_refs[287]);
    int32_t displacements[FP_SITE_COUNT];
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        if(fp_pointer_site(i))continue;
        intptr_t destination=(intptr_t)relay_destination((uintptr_t)base,relay,i);
        intptr_t d=destination-(intptr_t)(base+fp_sites[i]+5);
        if(d<INT32_MIN||d>INT32_MAX){startup_failure("jump range");free_guest_relay(relay);return 0;}
        displacements[i]=(int32_t)d;
    }
    SYSTEM_INFO si;GetSystemInfo(&si);
    unsigned char *pages[FP_SITE_COUNT];DWORD protections[FP_SITE_COUNT];unsigned page_count=0;
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        uintptr_t site=(uintptr_t)(base+fp_sites[i]);
        uintptr_t page=site&~((uintptr_t)si.dwPageSize-1);
        unsigned width=fp_site_width(i);
        if(site+width>page+si.dwPageSize){startup_failure("hook page boundary");free_guest_relay(relay);return 0;}
        unsigned j=0;for(;j<page_count;j++)if(pages[j]==(unsigned char*)page)break;
        if(j==page_count)pages[page_count++]=(unsigned char*)page;
    }
    for(unsigned i=0;i<page_count;i++)if(!VirtualProtect(pages[i],si.dwPageSize,PAGE_EXECUTE_READWRITE,&protections[i])){
        startup_failure("hook page protection");
        for(unsigned j=0;j<i;j++){DWORD unused;VirtualProtect(pages[j],si.dwPageSize,protections[j],&unused);}
        free_guest_relay(relay);return 0;
    }
    /* Invoked once during startup database setup, before loading a park. */
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    stock_dino_queue_position=(FPDinoQueuePosition)(relay+12256);
    stock_dino_queue_transform=(FPDinoQueuePosition)(relay+12416);
    stock_dino_stop_command=(void (*)(void *,uint64_t,unsigned char))(relay+12480);
#endif
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        if(fp_pointer_site(i)){
            uintptr_t target=(uintptr_t)&dinosaur_in_water_for_drinking;
            if(i==FP_DINOSAUR_WATER_GOAL_SITE)target=(uintptr_t)&dinosaur_get_nearby_goals;
            if(i==FP_DINO_GOAL_NEAR_SITE)target=(uintptr_t)&dinosaur_goal_near;
            if(i==FP_DINO_RUN_START_SITE)target=(uintptr_t)&dinosaur_run_start;
            if(i==FP_DINO_RUN_TICK_SITE)target=(uintptr_t)&dinosaur_run_tick;
            if(i==FP_DINO_RUN_ABORT_SITE)target=(uintptr_t)&dinosaur_run_abort;
            if(i==FP_DINO_RUN_FINISH_SITE)target=(uintptr_t)&dinosaur_run_finish;
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
            if(i==FP_DINO_CLAIM_START_SITE)target=(uintptr_t)&dino_trace_claim_start;
            if(i==FP_DINO_CLAIM_TICK_SITE)target=(uintptr_t)&dino_trace_claim_tick;
            if(i==FP_DINO_MOVE_START_SITE)target=(uintptr_t)&dino_trace_move_start;
            if(i==FP_DINO_MOVE_TICK_SITE)target=(uintptr_t)&dino_record_move_tick;
            if(i==FP_DINO_STOP_ACTION_SITE)target=(uintptr_t)&dino_crossing_stop_action;
            if(i==FP_DINO_TRANSFORM_ACTION_SITE||i==FP_DINO_TRANSFORM_ACTION_ALT_SITE)
                target=(uintptr_t)&dino_observe_transform_action;
            if(i==FP_DINO_WANDER_EVAL_SITE)target=(uintptr_t)&dino_observe_wander_goals;
            if(i==FP_DINO_REACH_START_SITE)target=(uintptr_t)&dino_observe_reach_start;
            if(i==FP_DINO_REACH_TICK_SITE)target=(uintptr_t)&dino_observe_reach_tick;
#endif
            memcpy(base+fp_sites[i],&target,sizeof(target));
            continue;
        }
        if(i==5||i==6||i>=8)base[fp_sites[i]]=(i==53||i==54)?0xe9:0xe8;
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
        if(i==FP_DINO_QUEUE_SOURCE_SITE||i==FP_DINO_QUEUE_TRANSFORM_SITE||i==FP_DINO_STOP_QUEUE_SITE)base[fp_sites[i]]=0xe9;
#endif
        memcpy(base+fp_sites[i]+1,&displacements[i],4);
        if(fp_site_width(i)>5)memset(base+fp_sites[i]+5,0x90,fp_site_width(i)-5);
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
        if(i==FP_DINO_WAYPOINT_SITE){
            /* The feeder increments the cursor only after submitting. A
               hold uses stock's unfinished-route exit at wb_refs[267]. */
            const unsigned char hold[]={0x84,0xc0,0x74,0x34,0x90,0x90};
            memcpy(base+fp_sites[i]+5,hold,sizeof(hold));
        }
        if(i==FP_DINO_CROSSING_PUBLISH_SITE){
            /* Restore xmm6 from the stock distance sample and jump to
               the original worker continuation returned by the helper. */
            const unsigned char resume[]={0x0f,0x28,0x75,0x97,0xff,0xe0};
            memcpy(base+fp_sites[i]+5,resume,sizeof(resume));
        }
#endif
    }
    for(unsigned i=0;i<page_count;i++){DWORD ignored;VirtualProtect(pages[i],si.dwPageSize,protections[i],&ignored);}
    for(unsigned i=0;i<FP_SITE_COUNT;i++)FlushInstructionCache(GetCurrentProcess(),base+fp_sites[i],fp_site_width(i));
    fphv_ready=1;
    return 1;
}


#undef reach_inline_guard

#undef reach_submit_guard

#undef waypoint_guard

#undef dino_dispatch_guard

#undef dino_convert_sites_guard

#undef dino_crossing_publish_guard
