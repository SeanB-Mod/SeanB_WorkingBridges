/* Session types, actor storage and shared proof state. */
/* Actor-scoped hybrid routing. Native queries/commands run outside this
   module's locks. Only the local-path preparation scope may write inputs. */
#include "../Integration/route_session.h"
#include "../Integration/route_owner.h"
#include "../Integration/ground_query_native.h"
#include "../deck_feed_native.h"
#include "../preflight_ground_set.h"
#include "../Integration/traffic_staging.h"
#include "../Integration/deck_stream.h"
#define FPHV_ACTORS 32u
#ifndef FPHV_NOW
#define FPHV_NOW GetTickCount64
#endif
#ifndef FPHV_BODY_COPY
#define FPHV_BODY_COPY vehicle_physical_position
#endif
typedef unsigned*(*FPHVIndex)(void*,unsigned*,uint64_t);
typedef void(*FPHVCallback)(void*,unsigned);
typedef void(*FPHVCommand)(void*,uint64_t);
typedef struct {FPSpan span;float bank_y[2];unsigned extend[2],state;} FPHVProof;
typedef struct {unsigned stage,part,sample,phase;int hits;float x,y,z,distance,normal;unsigned detail,world_hit;uint64_t entity;int terrain_hits;float hx,hy,hz,nx,nz,terrain_distance;} FPHVFailure;
typedef struct {unsigned state;float offset;unsigned continuous;} FPHVLane;
typedef struct {
 uint64_t serial,intent,observed_at;unsigned epoch,world,revision,native_revision,count,valid;
 uintptr_t grid;
 FPHVProof proof[FPH_BRIDGES];FPHVFailure failure[FPH_BRIDGES];FPHVLane lane[FPH_BRIDGES];
} FPHVProofSet;
typedef struct {FPHBridge edge;FPHNode core_a,core_b;FPSpan span;unsigned source;} FPHVBridge;
typedef struct {
 const FPHVCallback*vtable;
 _Atomic uint64_t uid,published,command,event,stop_token,stop_ack;
 _Atomic unsigned active,manual,phase,stop_kind,proof_waiting;
 void*provider,*service,*manager;const void*record;void*callback;
 unsigned epoch,world;FPNativePose32 pending_goal,goal;float pending_scalar,scalar;unsigned pending_mode,mode;
 uint64_t processed;FPHIdentity identity;uintptr_t grid;uint32_t native_revision;
 FPSession session;FPHPSet query_adapter;FPOwner owner;FPHVBridge bridge[FPH_BRIDGES];unsigned bridges,initialized,planned,reason;
 unsigned events,queries,legs,deck_inputs,deck_prefix,bank_approach;uint64_t phase_started;
 uint64_t last_ground_arrival;
 _Atomic unsigned report_reason,report_plan,report_leg,report_queries,report_decks,report_native_revision;
 _Atomic uint64_t report_processed;
 _Atomic unsigned report_stop_seen,report_stop_state,idle_stops,stop_notifies;
 _Atomic uint64_t report_stop_queue;
 _Atomic unsigned native_failure,report_request_mode;
 _Atomic uint64_t native_failure_command;
 _Atomic uint32_t report_original_goal[3];
 _Atomic unsigned exit_clears,bank_position_requests,ground_cells_known,early_entries,early_exits,cleanup_notifications,unmatched_cleanup,provider_clears,cleanup_phase,cleanup_kind;
 _Atomic uint64_t cleanup_command,cleanup_event;
 _Atomic unsigned fast_bank_stops,queued_bank_stops,same_update_feeds,deck_proof_waits;
 _Atomic uint64_t bank_stop_at,bank_ack_at,bank_feed_at;
 FPNativePose32 deferred_goal;float deferred_scalar;unsigned deferred_mode;
 _Atomic unsigned traffic_deferred,traffic_admitted,traffic_waiting,traffic_holds,traffic_gone,traffic_fault;
 _Atomic uint64_t traffic_blocker;_Atomic uint64_t traffic_offer_intent;uint64_t traffic_poll_at,traffic_try_at;
 _Atomic unsigned split_starts;_Atomic uint32_t restart_geometry[3];
 _Atomic uint32_t ground_source_cell,ground_target_cell,ground_source_flags,ground_target_flags;
 _Atomic uint32_t report_body[3],report_origin[3],report_target[3];
 _Atomic unsigned report_flow_flags,report_flow_sent,report_flow_count,report_group_first,report_group_end,report_stage_state,report_stage_leg,report_stage_ready,report_stage_queries;
 _Atomic int report_stage_slot;_Atomic uint32_t report_flow_values[3];

 FPSTBay bay[FPH_LEGS];FPGBroker staging_broker;FPHPSet staging_adapter;void*staging_certificate[FPH_LEGS][2];int staging_slot;
 unsigned staging_initialized,staging_ready,staging_index,staging_half,staging_ground,staging_leg,staging_pending_leg,staging_queries;
 uint32_t staging_revision;FPHIdentity staging_identity;uint64_t staging_started;
 FPHVBridge lane_original[FPH_BRIDGES];unsigned char lane_portals[FPH_BRIDGES];
 unsigned lane_plan_attempted,lane_restart_pending,lane_fallback;FPHNode lane_start,lane_goal;
 _Atomic unsigned report_session_status,report_initialized,report_planned,report_next_pair;
 _Atomic unsigned report_commit,report_entered,report_portals,report_lane_fallback;_Atomic uint64_t coalesced_updates;
 FPTSpan committed_span;_Atomic unsigned crossing_committed,crossing_entered;
 unsigned traffic_offer_leg,traffic_group_end;
 FPDStream stream;unsigned streaming,stream_paused;uint32_t stream_revision;uint64_t stream_pause_at,stream_proof_serial;

} FPHVActor;
static FPHVActor fphv_actor[FPHV_ACTORS];
typedef struct {uint64_t uid,target;unsigned kind,active;} FPHVTaskTag;
static FPHVTaskTag fphv_task_tag[FPHV_ACTORS];
static SRWLOCK fphv_task_tag_lock=SRWLOCK_INIT;
static unsigned fphv_task_tag_epoch,fphv_task_tag_world,fphv_task_tag_overflow;

static SRWLOCK fphv_request_lock=SRWLOCK_INIT,fphv_proof_lock=SRWLOCK_INIT;
static SRWLOCK fphv_traffic_lock=SRWLOCK_INIT;static FPTraffic fphv_traffic;static FPFlow fphv_flow;
static FPHVProofSet fphv_proofs,fphv_pending_proofs;
/* The local-service callback can run on a 128 KiB game stack. Its route
   work is sequential and no pointer into this workspace escapes the tick.
   Skip a reentrant tick instead of waiting on game callbacks. */
static SRWLOCK prepare_lock=SRWLOCK_INIT;
static struct {
 FPHVProofSet proof;
 FPHBridge edges[FPH_BRIDGES];
 FPHNode nodes[FPH_NODES];
 FPTSpan traffic[FPH_BRIDGES];
} prepare_work;
static FPHVProofSet *prepare_proofs(void){
 AcquireSRWLockShared(&fphv_proof_lock);
 memcpy(&prepare_work.proof,&fphv_proofs,sizeof(prepare_work.proof));
 ReleaseSRWLockShared(&fphv_proof_lock);
 return &prepare_work.proof;
}
static _Atomic uint64_t fphv_intent;
static _Atomic unsigned fphv_proof_needed,fphv_proof_background;
