/* Preserve the starting surface across local and world pose writes. */
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
static const float *(*original_transfer_local_pose)(void *, uint64_t);
static void (*original_transfer_pose_write)(void *, uint64_t, const float *);
static void (*original_body_pose_changed)(void *);

/* Match the starting surface first so ground traffic and stacked decks keep
   their own height. Use that same span to evaluate the destination. */
static int transfer_support_height(const float *source,float x,float z,
                                   float requested_y,float *deck){
    if(!isfinite(source[0])||!isfinite(source[1])||!isfinite(source[2])||
       !isfinite(x)||!isfinite(z)||!isfinite(requested_y)||
       source[1]-requested_y<.35f)return 0;
    const FPSpanSnapshot *snapshot=cached_spans();
    float best_error=.25f;
    int found=0;
    for(unsigned i=0;i<snapshot->count;i++){
        float origin_deck,destination_deck;
        if(!cached_span_height(snapshot,i,source[0],source[2],-1000000.f,&origin_deck)||
           !cached_span_height(snapshot,i,x,z,-1000000.f,&destination_deck))continue;
        float error=fabsf(origin_deck-source[1]);
        if(error>=best_error)continue;
        best_error=error;
        *deck=destination_deck;
        found=1;
    }
    return found&&*deck-requested_y>=.35f;
}

static void guest_transfer_terrain_write(void *pool, uint64_t entity,
                                        const float *pose, const unsigned char *frame){
    const float *source=(const float *)(frame+0x10);
    const float *world_xz=(const float *)(frame+0x2e0);
    if(!atomic_load(&water_world_active)){
        original_transfer_pose_write(pool,entity,pose);
        return;
    }
    float before=FP_WIDE_TRACE_ENABLED?original_transfer_local_pose(pool,entity)[5]:0.f;
    float requested=pose[5];
    _Alignas(16) float corrected[8];
    unsigned adjusted=0;
    /* Native Y is sampled terrain minus the source's world Y. Substitute
       the deck only when the source is already supported by that same span. */
    float target_deck;
    if(transfer_support_height(source,world_xz[0],world_xz[1],source[1]+requested,&target_deck)){
        memcpy(corrected,pose,sizeof(corrected));
        corrected[5]=target_deck-source[1];
        pose=corrected;
        adjusted=1;
    }
    original_transfer_pose_write(pool,entity,pose);
    float after=FP_WIDE_TRACE_ENABLED?original_transfer_local_pose(pool,entity)[5]:0.f;
    fp_wide_record_entity(FP_WIDE_TRANSFER_WRITE,(uintptr_t)pool,0,entity,
        world_xz[0],after,world_xz[1],before,requested,adjusted);
}

static void trace_body_terrain_write(void *body,uint64_t low,uint64_t high){
    unsigned char *translation=(unsigned char *)body+0xc0;
    const uint64_t packed[2]={low,high};
    float position[4];
    memcpy(position,packed,sizeof(position));
    float source[4],requested=position[1];
    unsigned adjusted=0;
    int active=atomic_load(&water_world_active);
    if(active){
        memcpy(source,translation,sizeof(source));
        if(isfinite(source[1])&&source[1]-requested>=.35f){
            const FPSpanSnapshot *snapshot=cached_spans();
            float best_error=.25f;
            for(unsigned i=0;i<snapshot->count;i++){
                float source_deck;
                if(!cached_span_height(snapshot,i,source[0],source[2],-1000000.f,&source_deck))
                    continue;
                float error=fabsf(source[1]-source_deck);
                if(error>=best_error)continue;
                float candidate[3];
                memcpy(candidate,packed,sizeof(candidate));
                if(!fp_guest_reaction_edge(&snapshot->spans[i],source,candidate))continue;
                best_error=error;
                memcpy(position,candidate,sizeof(candidate));
                adjusted=2;
            }
            if(!adjusted){
                adjusted=transfer_support_height(source,position[0],position[2],requested,&position[1]);
                if(!adjusted)position[1]=requested;
            }
        }
    }
    memcpy(translation,position,sizeof(position));
    original_body_pose_changed(body);
    if(active)
        fp_wide_record(FP_WIDE_BODY_WRITE,0,(uintptr_t)body,
            position[0],position[1],position[2],source[1],requested,1u+adjusted);
}
#endif

