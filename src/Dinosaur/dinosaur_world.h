
typedef float *(*DinosaurWorldReader)(void *,float *,unsigned);
static DinosaurWorldReader original_dinosaur_world;
#include "dinosaur_orientation.h"
#include "dinosaur_profile.h"

static _Thread_local unsigned fp_world_depth;
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
static void dino_note_detour_pose(uint64_t actor,const float *position,int supported);
static int dino_crossing_deck_support(const FPSpanSnapshot *snapshot,const void *manager,
    unsigned row,uint64_t actor,const float *pose,int supported,float *deck,float normal[3]);
#endif
/* Resolve support for this animal's world sample. Keep pose adjustments
   separate from the native choice of roaming destination. */
__attribute__((noinline)) float *fp_dinosaur_world_impl(void *manager,float *out,unsigned row,uint64_t id){
    float *result=original_dinosaur_world(manager,out,row);
    if(row==UINT32_MAX || !manager || !result)return result;
    float deck,normal[3],target[2]={result[4],result[6]};
#ifdef FP_DINOSAUR_DECK_CONTACT
    int supported=dinosaur_deck_support(cached_spans(),manager,row,id,result,&deck,normal,target);
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    if(target[0]==result[4]&&target[1]==result[6])supported=dino_crossing_deck_support(cached_spans(),manager,row,id,result,supported,&deck,normal);
    float accepted[3]={target[0],result[5],target[1]};
    dino_note_detour_pose(id,accepted,supported);
#endif
    if(!supported)return result;
#else
    if(!cached_near_deck(cached_spans(),result[4],result[5],result[6],
                         FP_DINOSAUR_SUPPORT_TOLERANCE,&deck,normal))return result;
#endif
    fp_profile_start();
    float *local_buffer;
    memcpy(&local_buffer,(char *)manager+0x310,sizeof(local_buffer));
    if(!local_buffer)return result;
    float *local=local_buffer+(size_t)row*8;
    float world_delta[3]={target[0]-result[4],deck-result[5],target[1]-result[6]},intermediate[3],delta[3];
    if(!isfinite(world_delta[1]))return result;
    for(unsigned i=0;i<4;i++)if(!isfinite(local[i]) || !isfinite(result[i]))return result;
    float corrected_rotation[4];
    int rotate=fp_profile_enabled(1) && bridge_dinosaur_rotation_normal(result,local,normal,corrected_rotation);
    if(!rotate && !world_delta[0] && !world_delta[2] && fabsf(world_delta[1])<.001f)return result;
    /* inverse(parent rotation) = local rotation * inverse(world rotation). */
    rotate_dinosaur_delta(result,world_delta,intermediate,1);
    rotate_dinosaur_delta(local,intermediate,delta,0);
    for(unsigned i=0;i<3;i++)local[4+i]+=delta[i];
    if(rotate){
        /* parent = world * inverse(local), before changing the local value. */
        float inverse_local[4]={-local[0],-local[1],-local[2],local[3]},parent[4],desired[4];
        dinosaur_quaternion_product(result,inverse_local,parent);
        dinosaur_quaternion_product(parent,corrected_rotation,desired);
        memcpy(local,corrected_rotation,sizeof(corrected_rotation));
        memcpy(result,desired,sizeof(desired));
    }
    original_motion_notify(manager,row);
    result[4]=target[0];result[5]=deck;result[6]=target[1];
    fp_profile_notification();
    static atomic_ulong notes;
    if(atomic_load(&capture_active) && atomic_fetch_add(&notes,1)<12){
        char line[220];
        snprintf(line,sizeof(line),"FP166 WORLD id=%016llx row=%u requested=%.3f result=%.3f delta=%.3f\r\n",
          (unsigned long long)id,row,deck,result[5],world_delta[1]);
        startup_log_line(line);
    }
    return result;
}

/* Notifications can synchronously visit animation readers. Never recursively
   correct/notify that nested read. Stock reader is called exactly once. */
__attribute__((noinline)) float *fp_dinosaur_world(void *manager,float *out,unsigned row,uint64_t id){
    if(fp_world_depth){fp_profile_recursion();return original_dinosaur_world(manager,out,row);}
    uint64_t stamp=fp_profile_begin(0);++fp_world_depth;
    float *result=fp_dinosaur_world_impl(manager,out,row,id);
    --fp_world_depth;fp_profile_end(0,stamp);return result;
}
