/* FP18 baseline: relax one PeopleOnPath cache-mask requirement in recorded spans.
   World-grid flags are never changed; selected cache-mask bytes are cleared. */
static volatile LONG trial_cells,trial_last_log;
static atomic_uint rebuilt_cost_samples;
static atomic_uint rebuilt_cost_tiles[32];
static unsigned prepare_bridge_cost_mask(void *views,void *owner,unsigned char *scratch,const FPSpan *local,unsigned count){
    if((uintptr_t)views<8||!readable((char*)views-8,0xa8))return 0;
    uint64_t key=read_pointer((char*)views-8,0);
    ranger_callback_key=key;
    if(!count)return 0;
    if((key>>32)!=14)return 0; /* Verified ObstructionGridType_PeopleOnPath. */
    if(!readable(owner,0xb8))return 0;
    void *grid=(void*)read_pointer(owner,0xb0);
    if(!readable(grid,0x4a8))return 0;
    unsigned nx=read_u32(grid,0x2fc),nz=read_u32(grid,0x300),tile=(unsigned)key;
    float step=read_float(grid,0x2ec),ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
    if(!nx||!nz||nx>4096||nz>4096||tile>=(uint64_t)nx*nz||!isfinite(step)||step<0.1f||step>16||!isfinite(ox)||!isfinite(oz))return 0;
    float x0=ox+(tile%nx)*16*step,z0=oz+(tile/nx)*16*step;int nearby=0;
    for(unsigned i=0;i<count;i++){
        const FPSpan *b=&local[i];float radius=b->half_width+FP_GUEST_EDGE_ALLOWANCE;
        if(fmaxf(b->ax,b->bx)+radius>=x0-step*.5f&&fminf(b->ax,b->bx)-radius<=x0+step*16.5f&&
           fmaxf(b->az,b->bz)+radius>=z0-step*.5f&&fminf(b->az,b->bz)-radius<=z0+step*16.5f){nearby=1;break;}
    }
    if(!nearby)return 0;
    unsigned char *mask=diagnostic_view(views,0x80,324);
    if(!mask)return 0;
    memcpy(scratch,mask,324);
    uintptr_t flag_base=read_pointer(grid,0x4a0);
    if(!flag_base)return 0;
    unsigned changed=0;int tx=(int)(tile%nx)*16,tz=(int)(tile/nx)*16;
    const FPSpan*water_bridge=NULL;
    if(!atomic_load(&rebuilt_cost_tiles[tile%32])&&atomic_load(&rebuilt_cost_samples)<32&&
       x0-step*.5f<=708.f&&x0+step*16.5f>=653.f&&
       z0-step*.5f<=-726.f&&z0+step*16.5f>=-783.f){
        for(unsigned i=0;i<count;i++){
            const FPSpan*b=&local[i];
            int forward=fabsf(b->ax-702.846f)<.1f&&fabsf(b->bz+731.845f)<.1f&&
                        fabsf(b->bx-658.480f)<.1f&&fabsf(b->bz+777.949f)<.1f;
            int reverse=fabsf(b->bx-702.846f)<.1f&&fabsf(b->bz+731.845f)<.1f&&
                        fabsf(b->ax-658.480f)<.1f&&fabsf(b->az+777.949f)<.1f;
            if(forward||reverse){water_bridge=b;break;}
        }
    }
    unsigned bridge_cells=0,masked_cells=0,missing_path=0,missing_access=0,cleared=0;
    /* Include the one-cell tile border so a bridge is not severed at tile seams. */
    for(unsigned row=0;row<18;row++)for(unsigned col=0;col<18;col++){
        unsigned index=row*18+col;if(!scratch[index]&&!water_bridge)continue;
        int gx=tx+(int)col-1,gz=tz+(int)row-1;
        if(gx<0||gz<0||gx>=(int)nx*16||gz>=(int)nz*16)continue;
        float x=ox+(gx+0.5f)*step,z=oz+(gz+0.5f)*step,height;
        float water_height;
        int on_water_bridge=water_bridge&&fp_span_height(water_bridge,x,z,-1000000.f,&water_height);
        if(!scratch[index]&&!on_water_bridge)continue;
        int hit=0;
        for(unsigned n=0;n<count;n++)if(fp_span_height(&local[n],x,z,-1000000,&height)){hit=1;break;}
        if(!hit)continue;
        size_t cell=((size_t)(gz>>4)*nx+(unsigned)(gx>>4))*256+(gz&15)*16+(gx&15);
        if(cell>(SIZE_MAX-flag_base)/4)continue;
        const uint32_t *flag=(const uint32_t*)(flag_base+cell*4);
        if(!readable(flag,4))continue;
        uint32_t f;memcpy(&f,flag,4);
        /* Stock channel14 requires 0x20000400. Keep its 0x400 requirement. */
        if(on_water_bridge){
            bridge_cells++;masked_cells+=scratch[index]!=0;
            missing_path+=(f&0x400)==0;missing_access+=(f&0x20000000)==0;
        }
        if(scratch[index]&&(f&0x400)&&!(f&0x20000000)){
            scratch[index]=0;changed++;cleared+=on_water_bridge;
        }
    }
    if(bridge_cells){
        unsigned slot=tile%32,expected=0;
        if(atomic_compare_exchange_strong(&rebuilt_cost_tiles[slot],&expected,tile+1)&&
           atomic_fetch_add(&rebuilt_cost_samples,1)<32){
            char line[230];
            snprintf(line,sizeof(line),
                "REBUILT COST tile=%u xz=%.1f,%.1f cells=%u masked=%u missing_path=%u missing_access=%u cleared=%u\r\n",
                tile,x0,z0,bridge_cells,masked_cells,missing_path,missing_access,cleared);
            startup_log_line(line);
        }
    }
    return changed;
}
static void crowd_cost_trial(void *views,void *parameters,void *inputs,void *owner){
    const FPSpanSnapshot *snapshot=cached_spans();
    const FPSpan *local=snapshot->spans;unsigned count=snapshot->count;
    unsigned char mask[324];
    FPReadableScope memory_scope;readable_scope_begin(&memory_scope);
    navigation_cost(views,owner,snapshot);
    vehicle_cost_capture(views,owner,snapshot);
    if(FP_PLACEMENT_DIAGNOSTICS)ranger_note_callback(views,count);
    ranger_callback_key=UINT64_MAX;
    unsigned changed=prepare_bridge_cost_mask(views,owner,mask,local,count);
    uint64_t ranger_key=ranger_callback_key;
    if(changed){
        /* The potential solver reads this persistent cache mask after cost
           generation (0x140fad43e..0x140fad454). Commit only selected clearings
           so cost calculation and later route expansion agree. */
        unsigned char *engine_mask=diagnostic_view(views,0x80,324);
        if(engine_mask)for(unsigned i=0;i<324;i++)if(engine_mask[i]&&!mask[i])engine_mask[i]=0;
        readable_scope_end(&memory_scope);
            original_cost(views,parameters,inputs);
        if(FP_PLACEMENT_DIAGNOSTICS){
        LONG total=InterlockedAdd(&trial_cells,(LONG)changed),now=(LONG)GetTickCount();
        LONG previous=InterlockedCompareExchange(&trial_last_log,0,0);
        if(total==(LONG)changed||(DWORD)(now-previous)>10000){
            if(InterlockedCompareExchange(&trial_last_log,now,previous)==previous){
                char message[180];
                snprintf(message,sizeof(message),"FP24: bridge-local route mask updated; %u cells this tile; %ld cumulative cell updates; cache-mask operation leaves source flags unchanged\r\n",changed,total);
                log_line(message);
            }
        }
        }
    }else{
        readable_scope_end(&memory_scope);
            original_cost(views,parameters,inputs);
    }
    if(FP_PLACEMENT_DIAGNOSTICS&&ranger_key!=UINT64_MAX)ranger_observe(ranger_key,views,owner,local,count);
    if(FP_PLACEMENT_DIAGNOSTICS){
        observe_bridge_edge_costs(views,owner,parameters,inputs,local,count);
        observe_source_survey(views,owner);
    }
}
