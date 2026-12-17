#include <stdatomic.h>
#include "dinosaur_profile.h"
#include "../Shared/bridge_math.h"
#define FP_DINOSAUR_FOOT_DECK_TOLERANCE 3.f
typedef uintptr_t (*PostLookup)(void *);
typedef uintptr_t (*MotionNotify)(void *,unsigned);
static PostLookup original_post_lookup;
static MotionNotify original_motion_notify;
typedef struct {
    atomic_ulong calls, sampled, on_span;
    atomic_ulong last_tick[256];
} DinosaurTrace;
static DinosaurTrace motion_trace, post_trace;
static DinosaurTrace pose_trace;
static atomic_ulong body_calls, body_matches, motion_handles;
static atomic_ulong joint_calls,joint_samples;
static atomic_ulong joint_last[64];
static atomic_ulong pose_rows;
static atomic_int capture_started, capture_active;

static __attribute__((unused)) VOID CALLBACK finish_dinosaur_capture(PVOID context, BOOLEAN fired){
    (void)context; (void)fired;
    atomic_store(&capture_active,0);
    char line[224];
    snprintf(line,sizeof(line),"FP166 end motion calls/samples/on_span=%lu/%lu/%lu post=%lu/%lu/%lu pose calls/lines=%lu/%lu\r\n",
        atomic_load(&motion_trace.calls),atomic_load(&motion_trace.sampled),atomic_load(&motion_trace.on_span),
        atomic_load(&post_trace.calls),atomic_load(&post_trace.sampled),atomic_load(&post_trace.on_span),atomic_load(&pose_trace.calls),atomic_load(&pose_rows));
    startup_log_line(line);
    snprintf(line,sizeof(line),"FP166 body totals calls=%lu matches=%lu\r\n",
        atomic_load(&body_calls),atomic_load(&body_matches));
    startup_log_line(line);
    snprintf(line,sizeof(line),"FP166 joint totals calls=%lu samples=%lu\r\n",
        atomic_load(&joint_calls),atomic_load(&joint_samples));
    startup_log_line(line);
}
static void start_dinosaur_capture(void){
    if(atomic_exchange(&capture_started,1))return;
#ifndef FP_LEGACY_DINOSAUR_TEST
    return; /* Arm only; world hook starts timing on the first supported dinosaur. */
#endif
    HANDLE timer=NULL;
    if(!CreateTimerQueueTimer(&timer,NULL,finish_dinosaur_capture,NULL,90000,0,WT_EXECUTEONLYONCE)){
        startup_log_line("FP166 timer failed\r\n");return;
    }
    atomic_store(&capture_active,1);
    startup_log_line("FP166 comparing movement and post-transform for 90 seconds\r\n");
}
static void sample_dinosaur_transform(DinosaurTrace *trace,uint64_t id,const float *transform,int kind){
    atomic_fetch_add(&trace->calls,1);
    uint64_t hash=id^(id>>32);
    atomic_ulong *slot=&trace->last_tick[(hash^(hash>>16)^(hash>>8)) & 255];
    unsigned long now=GetTickCount(),last=atomic_load(slot);
    if((unsigned long)(now-last)<750 || !atomic_compare_exchange_strong(slot,&last,now))return;
    float pos[3],deck=0.f;
    memcpy(pos,transform+4,sizeof(pos));
    if(!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]))return;
    unsigned long seq=atomic_fetch_add(&trace->sampled,1);
    int hit=cached_max_deck(cached_spans(),pos[0],pos[2],&deck);
    unsigned long match=hit?atomic_fetch_add(&trace->on_span,1):0;
    if(seq>=4 && (!hit || match>=128))return;
    char line[224];
    snprintf(line,sizeof(line),"FP166 %s id=%016llx tick=%lu kind=%d xyz=%.3f,%.3f,%.3f span=%d deck=%.3f\r\n",
        trace==&motion_trace?"motion":"post",(unsigned long long)id,now,kind,pos[0],pos[1],pos[2],hit,hit?deck:0.f);
    startup_log_line(line);
}

typedef struct { uint64_t id; float x,y,z; DWORD tick; } PoseLocation;
static PoseLocation pose_locations[64];
static SRWLOCK pose_location_lock=SRWLOCK_INIT;
static unsigned pose_slot(uint64_t id){return (unsigned)((id^(id>>32))&63);}
static void remember_pose_location(uint64_t id,const float *transform){
    if(!TryAcquireSRWLockExclusive(&pose_location_lock)){fp_profile_lock_miss();return;}
    pose_locations[pose_slot(id)]=(PoseLocation){id,transform[4],transform[5],transform[6],GetTickCount()};
    ReleaseSRWLockExclusive(&pose_location_lock);
}
static void bridge_pose_ground(const unsigned char *component,unsigned char *result){
    uint64_t id;
    memcpy(&id,component+0x18,sizeof(id));
    if(!id)return;
    if(!TryAcquireSRWLockShared(&pose_location_lock)){fp_profile_lock_miss();return;}
    PoseLocation location=pose_locations[pose_slot(id)];
    ReleaseSRWLockShared(&pose_location_lock);
    if(location.id!=id || GetTickCount()-location.tick>2000)return;
    float deck,normal[3];
    if(!cached_near_deck(cached_spans(),location.x,location.y,location.z,
                         FP_DINOSAUR_SUPPORT_TOLERANCE,&deck,normal))return;
    /* Ground result contains height, then its XYZ normal and a valid byte. */
    float ground[4]={deck,normal[0],normal[1],normal[2]};
    memcpy(result,ground,sizeof(ground));
    result[16]=1;
}

static uintptr_t observe_motion_publish(void *manager,unsigned row,uint64_t id,const float *transform){
    if(atomic_load(&capture_active) && atomic_fetch_add(&motion_handles,1)<12){
        char line[180];
        snprintf(line,sizeof(line),"FP166 motion handle id=%016llx manager=%llx row=%u\r\n",
            (unsigned long long)id,(unsigned long long)(uintptr_t)manager,row);
        startup_log_line(line);
    }
    if(fp_profile_enabled(2))remember_pose_location(id,transform);
    uintptr_t result=original_motion_notify(manager,row);
    if(atomic_load(&capture_active))sample_dinosaur_transform(&motion_trace,id,transform,-1);
    return result;
}
static uintptr_t observe_post_transform(void *lookup,uintptr_t index,uintptr_t record,uintptr_t transforms){
    uintptr_t result=original_post_lookup(lookup);
    if(!fp_profile_enabled(2) || !record || !transforms || index>65535)return result;
    /* These two adjacent batch fields supply the ID and transform at the same loop index. */
    const uint64_t *ids;
    const float *positions;
    const unsigned char *kinds;
    unsigned row;
    memcpy(&ids,(const void *)(transforms-sizeof(ids)),sizeof(ids));
    memcpy(&positions,(const void *)transforms,sizeof(positions));
    memcpy(&row,(const void *)(record+8),sizeof(row));
    memcpy(&kinds,(const char *)lookup+0xc8,sizeof(kinds));
    if(ids && positions && kinds && row!=UINT32_MAX){
        if(kinds[row]==6)remember_pose_location(ids[index],positions+index*8);
        if(atomic_load(&capture_active))
            sample_dinosaur_transform(&post_trace,ids[index],positions+index*8,kinds[row]);
    }
    return result;
}


/* Stock submits a 20-byte result for each participating animation component. */
__attribute__((used,noinline)) void fp_sample_pose(const unsigned char *component,unsigned char *result){
    if(!fp_profile_enabled(2))return;
    uint64_t stamp=fp_profile_begin(2);
    if(fp_profile_enabled(2))bridge_pose_ground(component,result);
    fp_profile_end(2,stamp);
    if(!atomic_load(&capture_active))return;
    atomic_fetch_add(&pose_trace.calls,1);
    if(atomic_load(&pose_rows)>=96)return;
    uint64_t id;
    memcpy(&id,component+0x18,sizeof(id));
    unsigned long now=GetTickCount();
    atomic_ulong *slot=&pose_trace.last_tick[(id^(id>>8)^(id>>32))&255];
    unsigned long last=atomic_load(slot);
    if(now-last<2000 || !atomic_compare_exchange_strong(slot,&last,now))return;
    unsigned long seq=atomic_load(&pose_rows);
    if(seq>=96 || !atomic_compare_exchange_strong(&pose_rows,&seq,seq+1))return;
    float raw[4]={0};
    if(result[16])memcpy(raw,result,sizeof(raw));
    char line[220];
    snprintf(line,sizeof(line),"FP166 pose key=%016llx tick=%lu valid=%u raw=%.4g,%.4g,%.4g,%.4g\r\n",
        (unsigned long long)id,now,(unsigned)result[16],raw[0],raw[1],raw[2],raw[3]);
    startup_log_line(line);
}

static atomic_ulong body_height_notes;
/* Borrow the exact manager and row used by AfterHybridTerrain's publication.
   Both its live vector and stored translation must agree when it resumes. */
__attribute__((noinline)) void fp_correct_body(void *manager,unsigned row,float *position){
    if(atomic_load(&capture_active)){
        unsigned long call=atomic_fetch_add(&body_calls,1);
        if(call<24){
            char line[200];
            snprintf(line,sizeof(line),"FP166 body entry manager=%llx row=%u xyz=%.3f,%.3f,%.3f\r\n",
                (unsigned long long)(uintptr_t)manager,row,position[0],position[1],position[2]);
            startup_log_line(line);
        }
    }
    if(!manager || row==UINT32_MAX || !isfinite(position[0]) || !isfinite(position[2]))return;
    float deck;
    if(!cached_near_deck(cached_spans(),position[0],position[1],position[2],
                         FP_DINOSAUR_SUPPORT_TOLERANCE,&deck,NULL))return;
    if(atomic_load(&capture_active))atomic_fetch_add(&body_matches,1);
    unsigned char *transforms;
    memcpy(&transforms,(const char *)manager+0x310,sizeof(transforms));
    if(!transforms)return;
    float prior=position[1];
    position[1]=deck;
    memcpy(transforms+(size_t)row*32+16,position,16);
    if(atomic_load(&capture_active)){
        unsigned long note=atomic_fetch_add(&body_height_notes,1);
        if(note<12){
            char line[224];
            snprintf(line,sizeof(line),"FP166 BODY row=%u x=%.3f z=%.3f before=%.3f after=%.3f\r\n",
                row,position[0],position[2],prior,deck);
            startup_log_line(line);
        }
    }
}

/* Inputs are borrowed directly from the joint worker; no retained game pointers. */
__attribute__((noinline)) void fp_sample_joint(const unsigned char *joint,void *output,const float *root,uint64_t id){
    (void)output;
    if(!fp_profile_enabled(3))return;
    /* Audited solver takes the non-planted branch when byte200 is zero.
       Its cached target is unused there; retain normal walking/rest animation. */
    if(!joint[0x200])return;
    float planted[4],root_deck,foot_deck;
    memcpy(planted,joint+0x1f0,16);
    /* Only touch a foot target if its owning root is physically supported by
       a nearby deck.  The foot may still point to lower terrain while the
       body is crossing, so compare foot deck to ROOT deck rather than foot Y. */
    if(root && isfinite(planted[0]) && isfinite(planted[1]) && isfinite(planted[2]) &&
       (planted[0]!=0 || planted[1]!=0 || planted[2]!=0) &&
       cached_near_deck(cached_spans(),root[4],root[5],root[6],
                        FP_DINOSAUR_SUPPORT_TOLERANCE,&root_deck,NULL) &&
       cached_near_deck(cached_spans(),planted[0],root_deck,planted[2],
                        FP_DINOSAUR_FOOT_DECK_TOLERANCE,&foot_deck,NULL)){
        memcpy((unsigned char *)joint+0x1f4,&foot_deck,4);
    }
    if(!atomic_load(&capture_active))return;
    atomic_fetch_add(&joint_calls,1);
    atomic_ulong *slot=&joint_last[(id^(id>>32))&63];
    unsigned long now=GetTickCount(),last=atomic_load(slot);
    if(now-last<1000 || !atomic_compare_exchange_strong(slot,&last,now))return;
    unsigned long seq=atomic_fetch_add(&joint_samples,1);
    if(seq>=96)return;
    float target[4],offset[4],deck=0;
    memcpy(target,joint+0x1c0,16);
    memcpy(offset,joint+0x1f0,16);
    int hit=cached_max_deck(cached_spans(),root[4],root[6],&deck);
    char line[360];
    snprintf(line,sizeof(line),"FP166 JOINT id=%016llx tick=%lu root=%.3f,%.3f,%.3f target=%.3f,%.3f,%.3f offset=%.3f,%.3f,%.3f span=%d deck=%.3f\r\n",
        (unsigned long long)id,now,root[4],root[5],root[6],target[0],target[1],target[2],
        offset[0],offset[1],offset[2],hit,deck);
    startup_log_line(line);
}

extern uintptr_t fp_foot_original;
typedef float *(*DinosaurFootSolve)(const unsigned char *,void *,const float *);
__attribute__((noinline)) float *fp_trace_foot_solve(const unsigned char *joint,void *out,const float *root,uint64_t id){
    unsigned long sampled=atomic_load(&joint_samples);
    uint64_t stamp=fp_profile_begin(3);
    fp_sample_joint(joint,out,root,id);
    fp_profile_end(3,stamp);
    float *result=((DinosaurFootSolve)fp_foot_original)(joint,out,root);
    if(atomic_load(&capture_active) && atomic_load(&joint_samples)>sampled && sampled<96){
        float deck=0,weight;
        float cached_rotation[4];
        memcpy(&weight,joint+0x240,4);memcpy(cached_rotation,joint+0x1e0,16);
        int hit=cached_max_deck(cached_spans(),root[4],root[6],&deck);
        char line[480];
        snprintf(line,sizeof(line),"FP166 SOLVED id=%016llx joint=%llx tick=%lu enabled=%u weight=%.3f root_y=%.3f cached_y=%.3f output=%.3f,%.3f,%.3f rotation=%.3f,%.3f,%.3f,%.3f cached_rotation=%.3f,%.3f,%.3f,%.3f span=%d deck=%.3f\r\n",
            (unsigned long long)id,(unsigned long long)(uintptr_t)joint,(unsigned long)GetTickCount(),
            (unsigned)joint[0x200],weight,root[5],((const float *)(joint+0x1f0))[1],
            result[4],result[5],result[6],result[0],result[1],result[2],result[3],
            cached_rotation[0],cached_rotation[1],cached_rotation[2],cached_rotation[3],hit,deck);
        startup_log_line(line);
    }
    return result;
}
