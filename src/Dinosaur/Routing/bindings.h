/* Validate native layouts and bind the movement callbacks for this executable. */
static int dino_water_route_layout(uintptr_t base){
    return *(const uintptr_t *)(base+wb_refs[365])==base+wb_refs[84]&&
           *(const uintptr_t *)(base+wb_refs[366])==base+wb_refs[85]&&
           *(const uintptr_t *)(base+wb_refs[374])==base+wb_refs[96]&&
           *(const uintptr_t *)(base+wb_refs[375])==base+wb_refs[97]&&
           *(const uintptr_t *)(base+wb_refs[376])==base+wb_refs[74];
}

static void dino_water_route_bind(uintptr_t base){
    stock_claim_start=(FPDinoActionStart)(base+wb_refs[84]);
    stock_claim_tick=(FPDinoActionTick)(base+wb_refs[85]);
    stock_dino_move_start=(FPDinoActionStart)(base+wb_refs[96]);
    stock_dino_move_tick=(FPDinoActionTick)(base+wb_refs[97]);
    stock_dino_move_goal=(FPDinoMoveGoal)(base+wb_refs[74]);
    stock_dino_waypoint=(FPDinoWaypoint)(base+wb_refs[43]);
    stock_dino_stream_publish=(FPDinoStreamPublish)(base+wb_refs[326]);
    stock_dino_motion_distance=(FPDinoMotionSample)(base+wb_refs[44]);
    stock_dino_motion_pose=(FPDinoMotionSample)(base+wb_refs[45]);
    stock_dino_clear_movement=(void (*)(void *,uint64_t,uint64_t))(base+wb_refs[321]);
    stock_dino_dispatch_moves=(void (*)(void *))(base+wb_refs[305]);
    stock_dino_queue_position=(FPDinoQueuePosition)(base+wb_refs[313]);
    stock_dino_queue_transform=(FPDinoQueuePosition)(base+wb_refs[311]);
    stock_dino_consume_move=(FPDinoConsumeMove)(base+wb_refs[315]);
    stock_dino_full_query=(FPDinoEngineQuery)(base+wb_refs[285]);
    stock_dino_cancel_query=(unsigned char (*)(void *,uint64_t))(base+wb_refs[286]);
    stock_dino_stop_command=(void (*)(void *,uint64_t,unsigned char))(base+wb_refs[317]);
    stock_dino_actor_row=(unsigned *(*)(void *,unsigned *,uint64_t))(base+wb_refs[29]);
    stock_dino_reach_tick=(FPDinoActionTick)(base+wb_refs[83]);
    stock_dino_wander_eval=(FPDinoWanderEval)(base+wb_refs[81]);
    stock_dino_replace_movement=(FPDinoReplaceMovement)(base+wb_refs[327]);
    stock_dino_route_job=(void (*)(void *,const void *))(base+wb_refs[329]);
    stock_dino_append_waypoint=(void (*)(FPGVector *,const void *))(base+wb_refs[32]);
    stock_dino_allocate_waypoints=(void *(*)(size_t))(base+wb_refs[6]);
    dino_stock_converter=(FPDinoWaypointConverter){
        (FPDinoNativeConvert)(base+wb_refs[182]),(FPDinoNativeFreeVector)(base+wb_refs[2])
    };
    dino_stock_region_ready=(FPDinoRegionReady)(base+wb_refs[181]);
    dino_stock_corridor=(FPDinoCorridorMethods){
        (void (*)(void *,unsigned char,void *,const FPGVector *,uint32_t,
                  unsigned char,FPDinoNativeCorridor *))(base+wb_refs[179]),
        (void (*)(void *,FPDinoNativeCorridor *))(base+wb_refs[180]),
        (void (*)(void *))(base+wb_refs[2])
    };
    stock_dino_apply_motion=(void (*)(void *))(base+wb_refs[42]);
    dino_bank_grid_index=(const unsigned *)(base+wb_refs[393]);
    dino_bank_terrain_index=(const unsigned *)(base+wb_refs[392]);
    dino_bank_methods=(FPDinosaurTerrainMethods){
        (unsigned char (*)(const float *,void *))(base+wb_refs[293]),
        (float (*)(const float *,void *,void *))(base+wb_refs[294]),
        (unsigned char (*)(const float *,void *,float *))(base+wb_refs[298])
    };
}
