/* At RVA wb_refs[263] only. Preserve the measured slope and all other comparisons.
   A relay changes CF for the guest/source-bit predicate, then resumes after the
   original seven-byte COMISS. Existing non-slope blocks in SIL remain intact. */
typedef float (*SlopeFn)(const float *,void *);
static SlopeFn original_slope;
static volatile LONG slope_calls,slope_allowed,slope_near_calls,slope_reason_logged;
typedef struct { int inside;unsigned reason;uint32_t flags;float limit; } SlopeObservation;
static int permit_guest_slope(const float *xz,void *grid,uintptr_t prior,float slope,SlopeObservation *observation){
#define FP_SLOPE_DECLINE(code) do{if(observation)observation->reason=(code);return 0;}while(0)
    if(!isfinite(slope)||!xz)FP_SLOPE_DECLINE(2);
    float x=xz[0],z=xz[1],deck;int inside=0;
    const FPSpanSnapshot *snapshot=cached_spans();
    for(unsigned i=0;i<snapshot->count;i++)if(cached_span_height(snapshot,i,x,z,-1000000,&deck)){inside=1;break;}
    if(!inside)FP_SLOPE_DECLINE(3);
    if(observation)observation->inside=1;
    if(prior&255)FP_SLOPE_DECLINE(1); /* Existing block cannot be relaxed. */
    if(!readable(grid,0x820))FP_SLOPE_DECLINE(4);
    float limit=read_float(grid,0x818),step=read_float(grid,0x2ec);
    float ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
    unsigned nx=read_u32(grid,0x2fc),nz=read_u32(grid,0x300);
    if(observation)observation->limit=limit;
    /* The audited classifier initializes this threshold with tan(35 degrees).
       Unexpected tuning/layout falls back to the original comparison. */
    if(!isfinite(limit)||fabsf(limit-0.70020753f)>0.0001f||
       !nx||!nz||nx>4096||nz>4096||!isfinite(step)||step<0.1f||step>16||
       !isfinite(ox)||!isfinite(oz))FP_SLOPE_DECLINE(5);
    if(slope<limit)FP_SLOPE_DECLINE(6);
    float fx=floorf((x-ox)/step),fz=floorf((z-oz)/step);
    if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=nx*16.0f||fz>=nz*16.0f)FP_SLOPE_DECLINE(7);
    unsigned cx=(unsigned)fx,cz=(unsigned)fz;
    size_t index=((size_t)(cz>>4)*nx+(cx>>4))*256+(cz&15)*16+(cx&15);
    uintptr_t flags=read_pointer(grid,0x4a0);
    if(!flags||index>(UINTPTR_MAX-flags)/4)FP_SLOPE_DECLINE(8);
    const void *cell=(const void*)(flags+index*4);
    if(!readable(cell,4))FP_SLOPE_DECLINE(8);
    uint32_t value=read_u32(cell,0);
    if(observation)observation->flags=value;
    if(!(value&0x400))FP_SLOPE_DECLINE(9);
    /* The classifier clears derived walkability in its staging output first.
       grid+0x4a0 is the published generation: a previously walkable cell still
       needs this scoped predicate on EVERY recalculation, not just the first. */
    return 1;
#undef FP_SLOPE_DECLINE
}
/* FP190: the guarded stock reader computes a height-field gradient magnitude,
   not an angle. Substitute the supporting deck gradient only in registered
   bridge/path source cells. Later per-class comparisons and prior bits remain. */
static int source_bridge_gradient(const float*xz,void*grid,float*out){
 if(!xz||!out||!readable(grid,0x820))return 0;
 FPSurveyGrid g;if(!survey_grid(grid,&g))return 0;
 float profile=read_float(grid,0x818);
 if(!isfinite(profile)||fabsf(profile-.70020753f)>.0001f)return 0;
 float fx=floorf((xz[0]-g.ox)/g.step),fz=floorf((xz[1]-g.oz)/g.step);
 if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=g.nx*16.f||fz>=g.nz*16.f)return 0;
 unsigned x=(unsigned)fx,z=(unsigned)fz;size_t cell=((size_t)(z>>4)*g.nx+(x>>4))*256+(z&15)*16+(x&15);
 if(cell>(UINTPTR_MAX-g.flags)/4||!readable((void*)(g.flags+cell*4),4)||(read_u32((void*)(g.flags+cell*4),0)&0x400)==0)return 0;
 const FPSpanSnapshot*sp=cached_spans();int found=0;float best=0;
 for(unsigned i=0;i<sp->count;i++){
  float h;if(!cached_span_height(sp,i,xz[0],xz[1],-1000000,&h))continue;
  const FPSpan*p=&sp->spans[i];float dx=p->bx-p->ax,dz=p->bz-p->az,dy=p->by-p->ay;
  float length=sqrtf(dx*dx+dz*dz);if(!isfinite(length)||length<.5f||!isfinite(dy))continue;
  float gradient=fabsf(dy)/length;if(!isfinite(gradient))continue;
  best=fmaxf(best,gradient);found=1;
 }
 if(found)*out=best;return found;
}
static uint64_t source_slope_sample(const float *xz,void *field,void *grid,uintptr_t prior,const void *frame){
    if(FP_PLACEMENT_DIAGNOSTICS&&!slope_calls&&InterlockedCompareExchange(&slope_calls,1,0)==0)
        log_line("FP24: source slope predicate callback reached\r\n");
    float result=original_slope(xz,field);
    vehicle_source_capture(xz,grid,frame,result); /* Exactly once, original two arguments. */
    FPReadableScope memory_scope;readable_scope_begin(&memory_scope);
    if(FP_PLACEMENT_DIAGNOSTICS)observe_bridge_objects(xz,grid,prior,frame);
    observe_bridge_water_grid(grid,xz,GetTickCount());
#ifdef FP_DINO_REGION_DECK
    /* Native classifier reads this exact staging word at 16f6bff and ORs
       size permissions at 16f6ccc/dd/ee. Do not change the shared slope,
       published grid or any other class. Respect pre-existing obstruction. */
    if(xz&&frame&&!(prior&255)&&atomic_load(&water_world_active)&&isfinite(result)&&result>0){
        const FPSpanSnapshot *sp=cached_spans();
        for(unsigned n=0;n<sp->count;n++){
            float deck;
            if(!dino_region_connected(sp->spans,sp->count,n,xz[0],xz[1],&deck))continue;
            if(!readable(grid,0x820)||!readable(frame,0x678)||
               read_pointer(frame,0x630)!=(uintptr_t)grid)break;
            float limits[]={read_float(grid,0x818),read_float(grid,0x814),read_float(grid,0x810)};
            unsigned bits=dino_region_grade(&sp->spans[n],result,limits);
            if(!bits)continue;
            uintptr_t view=read_pointer(frame,0x670);
            unsigned idx=read_u32(frame,0x640);
            if(!readable((void*)view,16)||idx>=(uint64_t)read_u32(grid,0x2fc)*read_u32(grid,0x300)*256)break;
            uintptr_t words=read_pointer((void*)view,8);
            if(!words||words%4||idx>(UINTPTR_MAX-words)/4||!readable((void*)(words+4ull*idx),4))break;
            uint32_t *cell=(uint32_t*)words+idx;
            if((*cell&bits)!=bits&&sp->generation==atomic_load(&span_generation)){
                *cell|=bits;
                atomic_fetch_add(&dino_deck_slopes,1);
            }
            break;
        }
    }
#endif
    float bridge_gradient;
    if(!FP_HYBRID_STOCK_GROUND&&source_bridge_gradient(xz,grid,&bridge_gradient)){navigation_gradient(xz,result,bridge_gradient,grid);result=bridge_gradient;}
    uint32_t bits;memcpy(&bits,&result,4);
    if(!isfinite(result)||result<0.70010753f){readable_scope_end(&memory_scope);return bits;}
    SlopeObservation observation={0,0,0,NAN};
    int permit=permit_guest_slope(xz,grid,prior,result,&observation);
    if(FP_PLACEMENT_DIAGNOSTICS&&observation.inside){
        LONG count=InterlockedIncrement(&slope_near_calls);
        LONG mask=(LONG)(1u<<observation.reason);
        if(!(InterlockedOr(&slope_reason_logged,mask)&mask)){
            static const char *reasons[]={"allowed","prior-block","invalid-sample","outside","invalid-grid","unexpected-layout","below-threshold","outside-grid","unreadable-flags","no-path","already-walkable"};
            char line[320];
            snprintf(line,sizeof(line),"FP24: steep bridge decision tick=%lu x=%.3f z=%.3f measured=%.6f limit=%.6f prior-block=%u flags=%08x decision=%s near-count=%ld\r\n",
                     (unsigned long)GetTickCount(),xz[0],xz[1],result,observation.limit,(unsigned)(prior&255),observation.flags,reasons[observation.reason],count);
            log_line(line);
        }
    }
    if(FP_PLACEMENT_DIAGNOSTICS&&permit){
        LONG count=InterlockedIncrement(&slope_allowed);
        if(count==1){
            char line[240];
            snprintf(line,sizeof(line),"FP24: guest source slope predicate applied tick=%lu x=%.3f z=%.3f measured=%.6f limit=%.6f\r\n",
                     (unsigned long)GetTickCount(),xz[0],xz[1],result,observation.limit);
            log_line(line);
        }
    }
    readable_scope_end(&memory_scope);
    return (uint64_t)bits|((uint64_t)(unsigned)permit<<32);
}
static size_t emit_slope_relay(unsigned char *out,uintptr_t destination){
    /* Entry RSP has the return address of the game's original CALL.
       r8=world grid in R12, r9=prior guest blocking byte at RBP+0x698.
       Fifth argument is the audited classifier RBP, diagnostic reads only.
       Allocate Windows x64 shadow space, call packed-result wrapper, restore
       slope to XMM0, advance return past original COMISS, reproduce comparison.
       Only permitted cells force CF=1 so SETAE below returns zero.
       Other threshold comparisons receive the original XMM0 unchanged. */
    static const unsigned char code[]={
        0x4d,0x8b,0xc4, 0x44,0x0f,0xb6,0x8d,0x98,0x06,0,0,
        0x48,0x83,0xec,0x38, 0x48,0x89,0x6c,0x24,0x20, 0x48,0xb8,0,0,0,0,0,0,0,0,
        0xff,0xd0,
        0x66,0x0f,0x6e,0xc0, 0x48,0xc1,0xe8,0x20,
        0x48,0x83,0x44,0x24,0x38,0x09, 0x85,0xc0, 0x74,0x0c,
        0x41,0x0f,0x2f,0x84,0x24,0x18,0x08,0,0, 0xf9,0xeb,0x09,
        0x41,0x0f,0x2f,0x84,0x24,0x18,0x08,0,0,
        0x41,0x0f,0x92,0xc2, 0x48,0x83,0xc4,0x38,
        0x41,0x0f,0xba,0xe2,0, 0xc3
    };
    memcpy(out,code,sizeof(code));memcpy(out+22,&destination,8);return sizeof(code);
}
/* Register the stack-allocated portion only. After offset 79 RSP is restored,
   and the flag-restoring BT/RET tail is an ordinary leaf for unwinding. */
static PRUNTIME_FUNCTION slope_function_table;
static int register_slope_unwind(unsigned char *page,DWORD code_offset){
    PRUNTIME_FUNCTION table=(PRUNTIME_FUNCTION)(void*)(page+384);
    table->BeginAddress=code_offset;table->EndAddress=code_offset+79;table->UnwindData=400;
    const unsigned char unwind[]={1,15,1,0,15,0x62,0,0}; /* UWOP_ALLOC_SMALL: 56 bytes. */
    memcpy(page+400,unwind,sizeof(unwind));
    if(!RtlAddFunctionTable(table,1,(DWORD64)(uintptr_t)page))return 0;
    slope_function_table=table;return 1;
}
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
