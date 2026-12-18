/* Install validated bridge hooks through a single patch transaction. */
#include "patch_transaction.h"
#include "Installation/layout_validation.h"
#include "Installation/relay_setup.h"

static int install_guest_calls(void){
    unsigned char *base=(unsigned char*)GetModuleHandleW(NULL);
    if(!validate_hook_layout(base))return 0;
    unsigned char *relay=acquire_guest_relay((uintptr_t)base);
    if(!relay)return startup_failure("relay allocation");
    if(!prepare_hook_relays(base,relay))return 0;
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
    FPPatch patches[FP_SITE_COUNT];
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        FPPatch *patch=&patches[i];
        patch->address=base+fp_sites[i];
        patch->width=fp_site_width(i);
        fp_expected_hook(patch->original,(uintptr_t)base,i);
        memcpy(patch->replacement,patch->original,patch->width);
    }
    /* Invoked once during startup database setup, before loading a park. */
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    stock_dino_queue_position=(FPDinoQueuePosition)(relay+12256);
    stock_dino_queue_transform=(FPDinoQueuePosition)(relay+12416);
    stock_dino_stop_command=(void (*)(void *,uint64_t,unsigned char))(relay+12480);
#endif
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        unsigned char *replacement=patches[i].replacement;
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
            memcpy(replacement,&target,sizeof(target));
            continue;
        }
        if(i==5||i==6||i>=8)replacement[0]=(i==53||i==54)?0xe9:0xe8;
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
        if(i==FP_DINO_QUEUE_SOURCE_SITE||i==FP_DINO_QUEUE_TRANSFORM_SITE||i==FP_DINO_STOP_QUEUE_SITE)replacement[0]=0xe9;
#endif
        memcpy(replacement+1,&displacements[i],4);
        if(fp_site_width(i)>5)memset(replacement+5,0x90,fp_site_width(i)-5);
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
        if(i==FP_DINO_WAYPOINT_SITE){
            /* The feeder increments the cursor only after submitting. A
               hold uses stock's unfinished-route exit at wb_refs[267]. */
            const unsigned char hold[]={0x84,0xc0,0x74,0x34,0x90,0x90};
            memcpy(replacement+5,hold,sizeof(hold));
        }
        if(i==FP_DINO_CROSSING_PUBLISH_SITE){
            /* Restore xmm6 from the stock distance sample and jump to
               the original worker continuation returned by the helper. */
            const unsigned char resume[]={0x0f,0x28,0x75,0x97,0xff,0xe0};
            memcpy(replacement+5,resume,sizeof(resume));
        }
#endif
    }
    FPPatchResult result=fp_commit_patches(patches,FP_SITE_COUNT,pages,page_count,si.dwPageSize,protections,&fphv_ready);
    if(result!=FP_PATCH_INSTALLED && result!=FP_PATCH_INSTALLED_PROTECTION_WARNING){
        if(result==FP_PATCH_BUSY){SetLastError(ERROR_BUSY);startup_failure("hook threads busy");}
        else if(result==FP_PATCH_CHANGED)startup_failure("hook bytes changed");
        else if(result==FP_PATCH_CACHE_FAILED)startup_failure("hook instruction cache");
        else if(result==FP_PATCH_ROLLBACK_CACHE_FAILED){
            /* Keep relays pinned: cache coherency after rollback is uncertain. */
            return startup_failure("hook rollback instruction cache");
        }
        else startup_failure("hook page protection");
        free_guest_relay(relay);
        return 0;
    }
    if(result==FP_PATCH_INSTALLED_PROTECTION_WARNING)
        failure_log_line("Working Bridges: hook installed but a page protection could not be restored\r\n");
    return 1;
}
