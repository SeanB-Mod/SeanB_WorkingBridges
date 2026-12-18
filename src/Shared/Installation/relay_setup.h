/* Prepare relays and register their unwind records. On failure this
   routine releases the reserved relays before returning. On success the
   relays are executable and the native callback bindings are ready. */
static int prepare_hook_relays(unsigned char *base,unsigned char *relay){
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
    /* Preserve RCX (the native temporary object), pass RBP as argument 2,
       and tail-jump into the ordinary Windows x64 cleanup wrapper. */
    unsigned char *guest_source_relay=relay+fp_relay_offset(WB_GUEST_SOURCE_SITE);
    const unsigned char frame_arg[]={0x48,0x8b,0xd5};
    memcpy(guest_source_relay,frame_arg,sizeof(frame_arg));
    uintptr_t guest_source_target=(uintptr_t)&guest_source_finalize;
    memcpy(code+2,&guest_source_target,8);
    memcpy(guest_source_relay+sizeof(frame_arg),code,sizeof(code));
    int32_t cleanup_delta;
    memcpy(&cleanup_delta,base+fp_sites[WB_GUEST_SOURCE_SITE]+1,sizeof(cleanup_delta));
    original_guest_source_cleanup=(FPGuestSourceCleanup)(base+fp_sites[WB_GUEST_SOURCE_SITE]+5+cleanup_delta);
    if(emit_slope_relay(relay+fp_relay_offset(4),(uintptr_t)&source_slope_sample)>fp_relay_offset(16)-fp_relay_offset(4)){startup_failure("slope relay overlap");free_guest_relay(relay);return 0;}
    unsigned hslow,vslow;
    size_t hsize=emit_regional_gate_relay(relay+512,(uintptr_t)&regional_gate_h,0,&hslow);
    size_t vsize=emit_regional_gate_relay(relay+1024,(uintptr_t)&regional_gate_v,1,&vslow);
    uintptr_t region_fn=(uintptr_t)&regional_build;memcpy(code+2,&region_fn,8);memcpy(relay+fp_relay_offset(7),code,sizeof(code));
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
    for(unsigned i=0;i<3;i++){memcpy(code+2,&vh[i],8);memcpy(relay+fp_relay_offset(16+i),code,sizeof(code));}
    if(!register_vehicle_route_context(relay)){startup_failure("vehicle route context unwind");free_guest_relay(relay);return 0;}
    if(!register_vehicle_context(relay,fp_relay_offset(7),sizeof(code))){startup_failure("vehicle capture unwind");free_guest_relay(relay);return 0;}
    uintptr_t car_fn=(uintptr_t)&observe_car_update;memcpy(code+2,&car_fn,8);memcpy(relay+3200,code,sizeof(code));
    uintptr_t wheel_fn=(uintptr_t)&bridge_wheel_query;memcpy(code+2,&wheel_fn,8);memcpy(relay+3248,code,sizeof(code));
#ifdef FP_DINO_JOINT_DECK
    fp_stock_joint_pair=(FPJointPair)(base+wb_refs[39]);
    uintptr_t pair_target=(uintptr_t)&fp_joint_pair;
    memcpy(code+2,&pair_target,8);memcpy(relay+fp_relay_offset(FP_DINO_JOINT_SITE),code,sizeof(code));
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
    for(unsigned i=0;i<2;i++){memcpy(code+2,&travel_targets[i],8);memcpy(relay+fp_relay_offset(28+i),code,sizeof(code));}
    uintptr_t guest_prepare_target=(uintptr_t)&trace_guest_nav_prepare;
    memcpy(code+2,&guest_prepare_target,8);memcpy(relay+fp_relay_offset(30),code,sizeof(code));
    uintptr_t crowd_targets[2]={(uintptr_t)&trace_guest_particles,(uintptr_t)&trace_guest_logical};
    for(unsigned i=0;i<2;i++){memcpy(code+2,&crowd_targets[i],8);memcpy(relay+fp_relay_offset(31+i),code,sizeof(code));}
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
    unsigned char *waypoint_relay=relay+fp_relay_offset(FP_DINO_WAYPOINT_SITE);
    uintptr_t waypoint_target=(uintptr_t)&dino_feed_waypoint;
    memcpy(waypoint_relay,waypoint_stream_arg,sizeof(waypoint_stream_arg));
    memcpy(code+2,&waypoint_target,8);
    memcpy(waypoint_relay+sizeof(waypoint_stream_arg),code,sizeof(code));
    uintptr_t stream_target=(uintptr_t)&dino_trace_stream_publish;
    memcpy(code+2,&stream_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_STREAM_PRIMARY_SITE),code,sizeof(code));
    const unsigned char bank_terrain_args[]={0x48,0x89,0xda}; /* mov rdx,rbx */
    unsigned char *bank_terrain_relay=relay+fp_relay_offset(FP_DINO_BANK_TERRAIN_SITE);
    uintptr_t bank_terrain_target=(uintptr_t)&dino_sample_water_banks;
    memcpy(bank_terrain_relay,bank_terrain_args,sizeof(bank_terrain_args));
    memcpy(code+2,&bank_terrain_target,8);
    memcpy(bank_terrain_relay+sizeof(bank_terrain_args),code,sizeof(code));
    uintptr_t dino_stop_target=(uintptr_t)&dino_route_stopped;
    memcpy(code+2,&dino_stop_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_ROUTE_STOP_SITE),code,sizeof(code));
    const unsigned char dino_dispatch_args[]={0x48,0x8b,0xd7}; /* mov rdx,rdi */
    unsigned char *dino_dispatch_relay=relay+fp_relay_offset(FP_DINO_ROUTE_DISPATCH_SITE);
    uintptr_t dino_dispatch_target=(uintptr_t)&dino_dispatch_bank_position;
    memcpy(dino_dispatch_relay,dino_dispatch_args,sizeof(dino_dispatch_args));
    memcpy(code+2,&dino_dispatch_target,8);
    memcpy(dino_dispatch_relay+sizeof(dino_dispatch_args),code,sizeof(code));
    uintptr_t dino_settings_target=(uintptr_t)&dino_consume_move;
    memcpy(code+2,&dino_settings_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_MOVE_SETTINGS_SITE),code,sizeof(code));
    const unsigned char dino_query_args[]={0x4c,0x8b,0xcf}; /* mov r9,rdi */
    unsigned char *dino_query_relay=relay+fp_relay_offset(FP_DINO_FULL_QUERY_SITE);
    uintptr_t dino_query_target=(uintptr_t)&dino_capture_full_query;
    memcpy(dino_query_relay,dino_query_args,sizeof(dino_query_args));
    memcpy(code+2,&dino_query_target,8);
    memcpy(dino_query_relay+sizeof(dino_query_args),code,sizeof(code));
    uintptr_t dino_job_target=(uintptr_t)&dino_run_route_job;
    memcpy(code+2,&dino_job_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_ROUTE_JOB_SITE),code,sizeof(code));
    uintptr_t dino_admission_target=(uintptr_t)&dino_convert_with_admission;
    memcpy(code+2,&dino_admission_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_CONVERT_PRIMARY_SITE),code,sizeof(code));
    uintptr_t result_handoff_target=(uintptr_t)&dino_observe_result_handoff;
    memcpy(code+2,&result_handoff_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_RESULT_HANDOFF_SITE),code,sizeof(code));
    uintptr_t queue_source_target=(uintptr_t)&dino_observe_queue_source;
    memcpy(code+2,&queue_source_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_QUEUE_SOURCE_SITE),code,sizeof(code));
    stock_dino_reach_start=(void (*)(void *,const void *,const void *))(base+wb_refs[82]);
    dino_reach_profile_lookup=(uintptr_t)(base+wb_refs[29]);
    uintptr_t reach_submit_target=(uintptr_t)&dino_observe_reach_submit;
    memcpy(code+2,&reach_submit_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_REACH_SUBMIT_SITE),code,sizeof(code));
    stock_dino_dispatch_gate=(unsigned char (*)(void *,uint64_t))(base+wb_refs[319]);
    uintptr_t dispatch_gate_target=(uintptr_t)&dino_observe_dispatch_gate;
    memcpy(code+2,&dispatch_gate_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_DISPATCH_GATE_SITE),code,sizeof(code));
    stock_dino_reach_queue_lock=(uintptr_t)(base+wb_refs[346]);
    const unsigned char reach_inline_args[]={0x4c,0x8d,0x4d,0xe0}; /* lea r9,[rbp-0x20] */
    unsigned char *reach_inline=relay+fp_relay_offset(FP_DINO_REACH_INLINE_SITE);
    uintptr_t reach_inline_target=(uintptr_t)&dino_observe_inline_request;
    memcpy(reach_inline,reach_inline_args,sizeof(reach_inline_args));
    memcpy(code+2,&reach_inline_target,8);
    memcpy(reach_inline+sizeof(reach_inline_args),code,sizeof(code));
    uintptr_t reach_direct_target=(uintptr_t)&dino_observe_direct_request;
    memcpy(code+2,&reach_direct_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_REACH_DIRECT_SITE),code,sizeof(code));
    uintptr_t transform_target=(uintptr_t)&dino_observe_transform_source;
    memcpy(code+2,&transform_target,8);
    memcpy(relay+fp_relay_offset(FP_DINO_QUEUE_TRANSFORM_SITE),code,sizeof(code));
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
    memcpy(relay+fp_relay_offset(FP_DINO_STOP_QUEUE_SITE),code,sizeof(code));
    unsigned char *stop_resume=relay+12480;
    uintptr_t stop_continuation=(uintptr_t)(base+wb_refs[318]);
    memcpy(stop_resume,base+wb_refs[317],11);
    memcpy(stop_resume+11,absolute_jump,sizeof(absolute_jump));
    memcpy(stop_resume+11+sizeof(absolute_jump),&stop_continuation,sizeof(stop_continuation));
    const unsigned char goal_provider_args[]={0x4c,0x8b,0xf1}; /* mov r14,rcx */
    /* Preserve the stock nonvolatile node register before forwarding. */
    unsigned char *goal_provider_relay=relay+fp_relay_offset(FP_DINO_GOAL_PROVIDER_SITE);
    uintptr_t goal_provider_target=(uintptr_t)&dino_observe_goal_provider;
    memcpy(goal_provider_relay,goal_provider_args,sizeof(goal_provider_args));
    memcpy(code+2,&goal_provider_target,8);
    memcpy(goal_provider_relay+sizeof(goal_provider_args),code,sizeof(code));
    const unsigned char crossing_stream_argument[]={0x4c,0x8b,0xce}; /* mov r9,rsi */
    unsigned char *crossing_relay=relay+fp_relay_offset(FP_DINO_CROSSING_PUBLISH_SITE);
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
    return 1;
}
