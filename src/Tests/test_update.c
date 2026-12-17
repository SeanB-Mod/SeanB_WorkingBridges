static int notice_count;
#define FP_COMPAT_NOTICE(body) ((void)(body),++notice_count)
#include "../guest_height.c"
static int audit(unsigned char *base){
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

    return 1;
}
static int audit_hybrid(uintptr_t base){
 for(unsigned i=0;i<sizeof(fphv_guards)/sizeof(fphv_guards[0]);i++)if(memcmp((void*)(base+fphv_guards[i].rva),fphv_guards[i].bytes,fphv_guards[i].size))return 0;
 if(read_pointer((void*)(base+wb_refs[383]),0x88)!=base+wb_refs[241]||read_pointer((void*)(base+wb_refs[383]),0x90)!=base+wb_refs[240]||read_pointer((void*)(base+wb_refs[383]),0x78)!=base+wb_refs[239]||read_pointer((void*)(base+wb_refs[384]),0)!=base+wb_refs[234])return 0;

    return 1;
}
int main(int argc,char **argv){
 fp_compat_notice(0,1,0,1);
 fp_compat_notice(0,0,1,1);
 if(notice_count)return 21;
 fp_compat_notice(1,0,0,0);fp_compat_notice(1,0,0,0);
 if(notice_count!=1)return 22;
 puts("PASS compatibility notice suppressed on success and retry, shown once on mismatch");
 if(argc!=3)return 2;
 FILE *f=fopen(argv[1],"rb");
 if(!f)return 3;
 unsigned char *raw=malloc(0x3700000);
 if(!raw)return 3;
 DWORD count=(DWORD)fread(raw,1,0x3700000,f);
 rewind(f);
 const char *reason=wb_resolve(raw,count,NULL);
 if(!strcmp(argv[2],"reject")){
    if(!reason||wb_ready||attached)return 23;
    printf("PASS safely inactive: %s\n",reason);
    return 0;
 }
 if(reason||strcmp(argv[2],wb_layouts[wb_version].name)){printf("Wrong layout %s\n",reason?reason:"version");return 24;}
 printf("PASS %s 357 code and 38 data references\n",argv[2]);
 if(!wb_resolve(raw,128,NULL))return 25;
 raw[0x100000]^=1;
 if(!wb_resolve(raw,count,NULL))return 26;
 raw[0x100000]^=1;
 IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64*)(raw+((IMAGE_DOS_HEADER*)raw)->e_lfanew);
 nt->FileHeader.TimeDateStamp^=1;
 if(wb_resolve(raw,count,NULL))return 27;
 nt->FileHeader.TimeDateStamp^=1;
 if(wb_resolve(raw,count,NULL))return 29;
 unsigned long test[395];
 memcpy(raw+1024+wb_layouts[0].references[0]-4096+2048,wb_anchors[0].signature,16);
 if(wb_scan(raw+1024,test))return 28;
 puts("PASS truncation, modified code, timestamp-only rebuild and duplicate signature");
 free(raw);wb_ready=TRUE;
 unsigned char *base=calloc(1,0x3600000);
 if(!base||fread(base,1,1024,f)!=1024||fread(base+4096,1,0x35a0000,f)!=0x35a0000)return 4;
 fclose(f);
 for(unsigned r=0x3100000;r<0x3340000;r+=8){
    uintptr_t *v=(uintptr_t*)(base+r);
    if(*v>=0x140001000ull&&*v<0x142785000ull)*v=*v-0x140000000ull+(uintptr_t)base;
 }
 float water;
 memcpy(&water,base+wb_refs[388],4);
 if(water!=1.1f)return 10;
 if(!register_vehicle_water_depth(owned_relay,(uintptr_t)base))return 11;
 if(memcmp(owned_relay+3936,base+wb_refs[388],4))return 12;
 free_guest_relay(owned_relay);
 if(!audit(base)){printf("FAIL %s\\n",startup_stage);return 5;}
 if(!audit_hybrid((uintptr_t)base))return 6;
 if(!vehicle_physical_layout_valid((uintptr_t)base))return 7;
 if(!vehicle_route_layout_valid((uintptr_t)base))return 8;
 if(!fp_fx_guards((uintptr_t)base))return 9;
 printf("PASS offline startup, renderer, hybrid and physical layouts, %u sites\\n",FP_SITE_COUNT);
 free(base);return 0;
}
