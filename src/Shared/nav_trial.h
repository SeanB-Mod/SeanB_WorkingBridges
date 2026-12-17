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
#if defined(FP_DINOSAUR_WATER_ROUTE_PROBE) && defined(FP_DINO_NARROW_STRIP_TRIAL)
static void dino_strip_stage(unsigned flag,const char *message){
    static atomic_uint reported;
    if(!(atomic_fetch_or(&reported,flag)&flag))startup_log_line(message);
}
/* Report each sampled span/tile once per profile and generation. A later
   update for that tile is logged separately if it actually clears cells. */
static void dino_strip_report(unsigned generation,unsigned span,unsigned profile,unsigned tile,
                              const FPSpan *deck,float x0,float z0,float step,const unsigned cells[3],const unsigned blocked[3],
                              const unsigned opened[3],const unsigned rows[18]){
    static _Atomic uint64_t seen[512];
    static atomic_uint reports;
    if(atomic_load(&reports)>=512)return;
    uint64_t key=((uint64_t)generation<<32)|((uint64_t)span<<21)|
                 ((uint64_t)profile<<17)|((uint64_t)tile<<1)|!!(opened[0]+opened[1]+opened[2]);
    key++;
    unsigned slot=(unsigned)((key^(key>>32))*UINT64_C(0x9e3779b1)>>23)&511;
    for(unsigned i=0;i<512;i++){
        uint64_t old=0;
        if(atomic_compare_exchange_strong(&seen[(slot+i)&511],&old,key))break;
        if(old==key||i==511)return;
    }
    if(atomic_fetch_add(&reports,1)>=512)return;
    char line[560];
    int used=snprintf(line,sizeof(line),
        "DINOSAUR STRIP TILE generation=%u span=%u profile=%u tile=%u ends=%.2f,%.2f->%.2f,%.2f "
        "origin=%.2f,%.2f step=%.2f bankA=%u/%u/%u mid=%u/%u/%u bankB=%u/%u/%u openedRows=",
        generation,span,profile,tile,deck->ax,deck->az,deck->bx,deck->bz,x0,z0,step,
        cells[0],blocked[0],opened[0],cells[1],blocked[1],opened[1],cells[2],blocked[2],opened[2]);
    if(used<0||(size_t)used>=sizeof(line)-128)return;
    for(unsigned i=0;i<18;i++)
        used+=snprintf(line+used,sizeof(line)-(size_t)used,"%s%05x",i?",":"",rows[i]);
    snprintf(line+used,sizeof(line)-(size_t)used,"\r\n");
    startup_log_line(line);
}
/* Trial the dinosaur cost cache only, leaving the source grid untouched. */
static unsigned prepare_dinosaur_strip(void *views,void *owner,unsigned char scratch[324],
                                       const FPSpanSnapshot *snapshot){
    uint64_t key=ranger_callback_key;
    unsigned profile=(unsigned)(key>>32),tile=(unsigned)key;
    if(profile>=14||!(atomic_load(&dino_strip_profiles)&(1u<<profile))||
       !atomic_load(&water_world_active)||!snapshot->count)return 0;
    if(!readable(owner,0xb8))return 0;
    void *world_grid=(void *)read_pointer(owner,0xb0);
    if((uintptr_t)world_grid!=atomic_load(&dino_scheduler_grid)
#ifdef FP_DINO_DIRECT_PASSABILITY_TRIAL
       &&(uintptr_t)world_grid!=atomic_load(&dino_strip_query_grids[profile])
#endif
       ){
        dino_strip_stage(1,"DINOSAUR CROSSING STRIP waiting for matching dinosaur navigation grid\r\n");
        return 0;
    }
    dino_strip_stage(2,"DINOSAUR CROSSING STRIP matched dinosaur cost callback\r\n");
    FPSurveyGrid grid;
    if(!world_grid||!survey_grid(world_grid,&grid)||!grid.nx||!grid.nz||
       tile>=(uint64_t)grid.nx*grid.nz)return 0;
    unsigned char *mask=diagnostic_view(views,0x80,324);
    if(!mask||!TryAcquireSRWLockShared(&dino_strip_lock))return 0;
    unsigned changed=0;
    if(dino_strip_generation==snapshot->generation&&
       dino_strip_world==atomic_load(&dino_route_stop_world)){
        memcpy(scratch,mask,324);
        int tx=(int)(tile%grid.nx)*16,tz=(int)(tile/grid.nx)*16;
        for(unsigned i=0;i<snapshot->count;i++){
            const FPSpan *span=&snapshot->spans[i];
            const float inset=.5f;
            if(span->half_width<=inset)continue;
            float radius=span->half_width-inset;
            float x0=grid.ox+(tx-.5f)*grid.step,z0=grid.oz+(tz-.5f)*grid.step;
            if(x0>fmaxf(span->ax,span->bx)+radius||x0+17*grid.step<fminf(span->ax,span->bx)-radius||
               z0>fmaxf(span->az,span->bz)+radius||z0+17*grid.step<fminf(span->az,span->bz)-radius)continue;
#ifndef FP_DINO_DIRECT_PASSABILITY_TRIAL
            if(!dino_strip_banks[i]){
                dino_strip_stage(4,"DINOSAUR CROSSING STRIP bank validation rejected a nearby span\r\n");
                continue;
            }
            dino_strip_stage(8,"DINOSAUR CROSSING STRIP reached a verified span\r\n");
#else
            dino_strip_stage(8,"DINOSAUR CROSSING STRIP direct passability trial reached a span\r\n");
#endif
            unsigned cells[3]={0},blocked[3]={0},opened[3]={0},rows[18]={0};
            float dx=span->bx-span->ax,dz=span->bz-span->az,length2=dx*dx+dz*dz;
            if(length2<=0.f)continue;
            for(unsigned row=0;row<18;row++)for(unsigned col=0;col<18;col++){
                unsigned cell=row*18+col;
                int gx=tx+(int)col-1,gz=tz+(int)row-1;
                if(gx<0||gz<0||gx>=(int)grid.nx*16||gz>=(int)grid.nz*16)continue;
                float height,x=x0+col*grid.step,z=z0+row*grid.step;
                if(!fp_span_height_with_padding(span,x,z,-1000000.f,-inset,&height))continue;
                float along=((x-span->ax)*dx+(z-span->az)*dz)/length2;
                unsigned band=along<=.2f?0:along>=.8f?2:1;
                cells[band]++;
                if(mask[cell])blocked[band]++;
                if(!scratch[cell])continue;
                scratch[cell]=0;
                changed++;
                opened[band]++;
                rows[row]|=1u<<col;
            }
            if(cells[0]+cells[1]+cells[2])
                dino_strip_report(snapshot->generation,i,profile,tile,span,x0,z0,grid.step,cells,blocked,opened,rows);
        }
    }
    ReleaseSRWLockShared(&dino_strip_lock);
    return changed;
}
/* The native cost kernel reads three synchronous typed views: one pair
   and two scalars per cell. Substitute neutral values in a local copy. */
typedef struct {
    const void *const *handle;
    size_t offset;
} FPDinoCostInput;

static const void *dino_cost_input_data(FPDinoCostInput input,size_t stride){
    if(!readable(input.handle,sizeof(*input.handle)))return NULL;
    uintptr_t base=(uintptr_t)*input.handle;
    if(!base||input.offset>(UINTPTR_MAX-base)/stride)return NULL;
    const void *data=(const void *)(base+input.offset*stride);
    return readable(data,324*stride)?data:NULL;
}

static int dino_cost_flat_surface(void *views,void *parameters,void *inputs,void *owner,
                                  uint64_t key,const FPSpanSnapshot *snapshot){
    unsigned profile=(unsigned)(key>>32),tile=(unsigned)key;
    if(profile>=14||!snapshot->count||!atomic_load(&water_world_active)||
       !(atomic_load(&dino_strip_profiles)&(1u<<profile))||
       !readable(owner,0xb8)||!readable(inputs,3*sizeof(FPDinoCostInput)))return 0;
    void *world_grid=(void *)read_pointer(owner,0xb0);
    if(!world_grid||((uintptr_t)world_grid!=atomic_load(&dino_scheduler_grid)&&
       (uintptr_t)world_grid!=atomic_load(&dino_strip_query_grids[profile])))return 0;
    FPSurveyGrid grid;
    if(!survey_grid(world_grid,&grid)||!grid.nx||tile>=(uint64_t)grid.nx*grid.nz)return 0;
    int tx=(int)(tile%grid.nx)*16,tz=(int)(tile/grid.nx)*16;
    unsigned char deck_cells[324]={0};
    unsigned cells=0;
    for(unsigned i=0;i<snapshot->count;i++){
        const FPSpan *span=&snapshot->spans[i];
        float x0=grid.ox+(tx-.5f)*grid.step,z0=grid.oz+(tz-.5f)*grid.step;
        float radius=span->half_width;
        if(x0>fmaxf(span->ax,span->bx)+radius||x0+17*grid.step<fminf(span->ax,span->bx)-radius||
           z0>fmaxf(span->az,span->bz)+radius||z0+17*grid.step<fminf(span->az,span->bz)-radius)continue;
        for(unsigned row=0;row<18;row++)for(unsigned col=0;col<18;col++){
            unsigned cell=row*18+col;
            float height;
            if(!deck_cells[cell]&&fp_span_height_with_padding(span,x0+col*grid.step,
                   z0+row*grid.step,-1000000.f,-.5f,&height)){
                deck_cells[cell]=1;
                cells++;
            }
        }
    }
    if(!cells)return 0;
    FPDinoCostInput source[3];
    memcpy(source,inputs,sizeof(source));
    _Alignas(16) float pair[324][2],scalar_a[324],scalar_b[324];
    const void *values[3]={pair,scalar_a,scalar_b};
    const size_t stride[3]={sizeof(pair[0]),sizeof(float),sizeof(float)};
    void *copies[3]={pair,scalar_a,scalar_b};
    FPDinoCostInput patched[3];
    for(unsigned stream=0;stream<3;stream++){
        const void *data=dino_cost_input_data(source[stream],stride[stream]);
        if(!data)return 0;
        memcpy(copies[stream],data,324*stride[stream]);
        patched[stream]=(FPDinoCostInput){&values[stream],0};
    }
    for(unsigned cell=0;cell<324;cell++){
        if(!deck_cells[cell])continue;
        pair[cell][0]=pair[cell][1]=scalar_a[cell]=scalar_b[cell]=0.f;
    }
    int revision_readable=readable(world_grid,0x828);
    unsigned revision=revision_readable?read_u32(world_grid,0x824):0;
    original_cost(views,parameters,patched);
    static SRWLOCK log_lock=SRWLOCK_INIT;
    static struct {uintptr_t grid;uint64_t key;unsigned revision,generation;} reports[512];
    static unsigned report_count;
    if(!revision_readable||!readable(world_grid,0x828)||revision!=read_u32(world_grid,0x824)||
       !TryAcquireSRWLockExclusive(&log_lock))return 1;
    unsigned pos=0;
    while(pos<report_count){
        if(reports[pos].grid==(uintptr_t)world_grid&&reports[pos].key==key&&
           reports[pos].revision==revision&&reports[pos].generation==snapshot->generation)break;
        pos++;
    }
    int report=pos==report_count&&report_count<sizeof(reports)/sizeof(reports[0]);
    if(report){
        reports[pos].grid=(uintptr_t)world_grid;
        reports[pos].key=key;
        reports[pos].revision=revision;
        reports[pos].generation=snapshot->generation;
        report_count++;
    }
    ReleaseSRWLockExclusive(&log_lock);
    if(report){
        char line[240];
        snprintf(line,sizeof(line),"DINOSAUR FLAT COST INPUTS generation=%u grid=%llx gridRevision=%u "
                 "tile=%u profile=%u cells=%u origin=%.2f,%.2f step=%.2f\r\n",
                 snapshot->generation,(unsigned long long)(uintptr_t)world_grid,revision,tile,profile,cells,
                 grid.ox+(tx-.5f)*grid.step,grid.oz+(tz-.5f)*grid.step,grid.step);
        startup_log_line(line);
    }
    return 1;
}
/* Capture the actual directed edges after the engine calculates costs.
   The masks encode two X streams and two Z streams in native order. */
static void dino_strip_edges(void *views,void *owner,uint64_t key,const FPSpanSnapshot *snapshot){
    unsigned profile=(unsigned)(key>>32),tile=(unsigned)key;
    if(profile>=14||!(atomic_load(&dino_strip_profiles)&(1u<<profile))||!snapshot->count||
       !atomic_load(&water_world_active)||!readable(owner,0xb8))return;
    void *world_grid=(void *)read_pointer(owner,0xb0);
    if(!world_grid||((uintptr_t)world_grid!=atomic_load(&dino_scheduler_grid)&&
       (uintptr_t)world_grid!=atomic_load(&dino_strip_query_grids[profile])))return;
    FPSurveyGrid grid;
    if(!survey_grid(world_grid,&grid)||!grid.nx||tile>=(uint64_t)grid.nx*grid.nz)return;
    int tx=(int)(tile%grid.nx)*16,tz=(int)(tile/grid.nx)*16;
    float x0=grid.ox+(tx-.5f)*grid.step,z0=grid.oz+(tz-.5f)*grid.step;
    const unsigned char *mask=diagnostic_view(views,0x80,324);
    const float *speeds[4]={edge_float_view(views,0),edge_float_view(views,0x10),
                           edge_float_view(views,0x40),edge_float_view(views,0x50)};
    const float *costs[4]={edge_float_view(views,0x20),edge_float_view(views,0x30),
                          edge_float_view(views,0x60),edge_float_view(views,0x70)};
    if(!mask)return;
    for(unsigned i=0;i<4;i++)if(!speeds[i]||!costs[i])return;
    static atomic_uint count;
    static _Atomic uint64_t seen[512];
    for(unsigned i=0;i<snapshot->count;i++){
        if(atomic_load(&count)>=512)return;
        const FPSpan *span=&snapshot->spans[i];
        float radius=span->half_width+6.f;
        if(x0>fmaxf(span->ax,span->bx)+radius||x0+17*grid.step<fminf(span->ax,span->bx)-radius||
           z0>fmaxf(span->az,span->bz)+radius||z0+17*grid.step<fminf(span->az,span->bz)-radius)continue;
        uint64_t tag=(((uint64_t)snapshot->generation<<32)|((uint64_t)i<<25)|
                      ((uint64_t)profile<<21)|tile)+1;
        unsigned start=(unsigned)((tag^(tag>>32))*UINT64_C(0x9e3779b1)>>23)&511;
        int fresh=0;
        for(unsigned j=0;j<512;j++){
            uint64_t old=0;
            if(atomic_compare_exchange_strong(&seen[(start+j)&511],&old,tag)){fresh=1;break;}
            if(old==tag)break;
        }
        if(!fresh||atomic_fetch_add(&count,1)>=512)continue;
        unsigned usable[4][18]={{0}},sampled=0,masked=0,zero=0,bad=0;
        for(unsigned axis=0;axis<2;axis++){
            unsigned rows=axis?17:18,cols=axis?18:17;
            for(unsigned row=0;row<rows;row++)for(unsigned col=0;col<cols;col++){
                float x=x0+(col+(axis?0.f:.5f))*grid.step;
                float z=z0+(row+(axis?.5f:0.f))*grid.step,h;
                if(!fp_span_height_with_padding(span,x,z,-1000000.f,-.5f,&h)){
                    float dx=span->bx-span->ax,dz=span->bz-span->az;
                    float length=hypotf(dx,dz);
                    if(length<=0.f)continue;
                    float along=((x-span->ax)*dx+(z-span->az)*dz)/length;
                    float lateral=fabsf(((x-span->ax)*dz-(z-span->az)*dx)/length);
                    if(lateral>span->half_width+1.f||
                       !((along>=-6.f&&along<0.f)||(along>length&&along<=length+6.f)))
                        continue;
                }
                unsigned a=row*18+col,b=a+(axis?18:1);
                unsigned index=axis?col*17+row:row*17+col;
                sampled+=2;
                if(mask[a]||mask[b]){masked+=2;continue;}
                for(unsigned dir=0;dir<2;dir++){
                    unsigned stream=axis*2+dir;
                    float speed=speeds[stream][index],cost=costs[stream][index];
                    int speed_bad=!isfinite(speed)||speed<=.000001f;
                    int cost_bad=!isfinite(cost)||cost<0.f||cost>=1e30f;
                    zero+=speed_bad;bad+=cost_bad;
                    if(!speed_bad&&!cost_bad)usable[stream][row]|=1u<<col;
                }
            }
        }
        if(!sampled)continue;
        char line[790];
        int used=snprintf(line,sizeof(line),"DINOSAUR STRIP EDGES generation=%u span=%u profile=%u tile=%u "
            "origin=%.2f,%.2f step=%.2f sampled=%u masked=%u zeroSpeed=%u badCost=%u usable=",
            snapshot->generation,i,profile,tile,x0,z0,grid.step,sampled,masked,zero,bad);
        if(used<0||(size_t)used>=sizeof(line)-440)continue;
        for(unsigned axis=0;axis<4;axis++)for(unsigned row=0;row<18;row++)
            used+=snprintf(line+used,sizeof(line)-(size_t)used,"%s%05x",
                           row?",":axis?"/":"",usable[axis][row]);
        snprintf(line+used,sizeof(line)-(size_t)used,"\r\n");
        startup_log_line(line);
    }
}
#endif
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
#if defined(FP_DINOSAUR_WATER_ROUTE_PROBE) && defined(FP_DINO_NARROW_STRIP_TRIAL)
    if(!changed){
        changed=prepare_dinosaur_strip(views,owner,mask,snapshot);
        static atomic_uint dinosaur_strip_logged;
        if(changed&&!atomic_exchange(&dinosaur_strip_logged,1))
            startup_log_line("DINOSAUR CROSSING STRIP opened cost-cache cells\r\n");
    }
#endif
    uint64_t ranger_key=ranger_callback_key;
    if(changed){
        /* The potential solver reads this persistent cache mask after cost
           generation (0x140fad43e..0x140fad454). Commit only selected clearings
           so cost calculation and later route expansion agree. */
        unsigned char *engine_mask=diagnostic_view(views,0x80,324);
        if(engine_mask)for(unsigned i=0;i<324;i++)if(engine_mask[i]&&!mask[i])engine_mask[i]=0;
        readable_scope_end(&memory_scope);
#if defined(FP_DINO_FLAT_COST_TRIAL) && defined(FP_DINOSAUR_WATER_ROUTE_PROBE) && defined(FP_DINO_NARROW_STRIP_TRIAL)
        if(!dino_cost_flat_surface(views,parameters,inputs,owner,ranger_key,snapshot))
#endif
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
#if defined(FP_DINO_FLAT_COST_TRIAL) && defined(FP_DINOSAUR_WATER_ROUTE_PROBE) && defined(FP_DINO_NARROW_STRIP_TRIAL)
        if(!dino_cost_flat_surface(views,parameters,inputs,owner,ranger_key,snapshot))
#endif
            original_cost(views,parameters,inputs);
    }
#if defined(FP_DINOSAUR_WATER_ROUTE_PROBE) && defined(FP_DINO_NARROW_STRIP_TRIAL)
    dino_strip_edges(views,owner,ranger_key,snapshot);
#endif
    if(FP_PLACEMENT_DIAGNOSTICS&&ranger_key!=UINT64_MAX)ranger_observe(ranger_key,views,owner,local,count);
    if(FP_PLACEMENT_DIAGNOSTICS){
        observe_bridge_edge_costs(views,owner,parameters,inputs,local,count);
        observe_source_survey(views,owner);
    }
}
