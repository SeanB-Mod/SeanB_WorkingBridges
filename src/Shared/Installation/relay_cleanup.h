/* Release all unwind tables before releasing the relay memory. */
static void free_guest_relay(unsigned char *page){
    fphv_release_relay();
    if(actual_curve_table){RtlDeleteFunctionTable(actual_curve_table);actual_curve_table=NULL;}
    if(entity_route_table){RtlDeleteFunctionTable(entity_route_table);entity_route_table=NULL;}
    if(vp_prepare_table){RtlDeleteFunctionTable(vp_prepare_table);vp_prepare_table=NULL;}
    if(clearance_table){RtlDeleteFunctionTable(clearance_table);clearance_table=NULL;}
    if(final_gate_table){RtlDeleteFunctionTable(final_gate_table);final_gate_table=NULL;}
    if(vehicle_route_table){RtlDeleteFunctionTable(vehicle_route_table);vehicle_route_table=NULL;}
    if(vehicle_context_table){RtlDeleteFunctionTable(vehicle_context_table);vehicle_context_table=NULL;}
    if(vehicle_water_depth_table){RtlDeleteFunctionTable(vehicle_water_depth_table);vehicle_water_depth_table=NULL;}
    if(vehicle_slope_table){RtlDeleteFunctionTable(vehicle_slope_table);vehicle_slope_table=NULL;}
    if(scenery_function_table){RtlDeleteFunctionTable(scenery_function_table);scenery_function_table=NULL;}
    if(nature_function_table){RtlDeleteFunctionTable(nature_function_table);nature_function_table=NULL;}
    if(water_edge_function_table){RtlDeleteFunctionTable(water_edge_function_table);water_edge_function_table=NULL;}
    if(slope_function_table){RtlDeleteFunctionTable(slope_function_table);slope_function_table=NULL;}
    if(page==owned_relay){DWORD old;VirtualProtect(page,sizeof(owned_relay),PAGE_READWRITE,&old);}
    else VirtualFree(page,0,MEM_RELEASE);
    release_relay_groups();
}
