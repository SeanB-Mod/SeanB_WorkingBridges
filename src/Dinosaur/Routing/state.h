/* Shared command records, bank state and reset logic for this route pipeline. */
/* Live movement callbacks as well as diagnostics. The route probe flag also
   enables bank protection and water detours. Keep it enabled in release builds. */
#include "../dinosaur_route_exit.h"
#include "../dinosaur_bridge_crossing.h"
#include "../dinosaur_bank_runtime.h"
#include "../dinosaur_water_detour.h"
#include "../dinosaur_native_query.h"

typedef void (*FPDinoActionStart)(void *,const void *,const void *);
typedef unsigned char (*FPDinoActionTick)(void *,const void *,const void *);
typedef const float *(*FPDinoMoveGoal)(void *,const void *);
typedef void (*FPDinoWaypoint)(void *,uint64_t,const float *,uint64_t);
typedef void (*FPDinoStreamPublish)(void *,uint64_t,const void *);

static FPDinoActionStart stock_claim_start,stock_dino_move_start;
static FPDinoActionTick stock_claim_tick;
static FPDinoActionTick stock_dino_move_tick;
static FPDinoMoveGoal stock_dino_move_goal;
static FPDinoWaypoint stock_dino_waypoint;
static FPDinoStreamPublish stock_dino_stream_publish;
typedef float *(*FPDinoMotionSample)(void *,float *,uint64_t);
static FPDinoMotionSample stock_dino_motion_distance,stock_dino_motion_pose;
static void (*stock_dino_clear_movement)(void *,uint64_t,uint64_t);
static void (*stock_dino_dispatch_moves)(void *);
typedef void (*FPDinoQueuePosition)(void *,uint64_t,const float *,float,
                                    unsigned char,const void *,const void *,
                                    unsigned char,unsigned char);
static FPDinoQueuePosition stock_dino_queue_position;
static FPDinoQueuePosition stock_dino_queue_transform;
typedef void (*FPDinoConsumeMove)(void *,uint64_t,const float *,float,unsigned char,unsigned char,
                                  const void *,const void *,unsigned char);
static FPDinoConsumeMove stock_dino_consume_move;
typedef uint64_t *(*FPDinoEngineQuery)(void *,uint64_t *,const FPGNativeRequest *);
static FPDinoEngineQuery stock_dino_full_query;
static unsigned char (*stock_dino_cancel_query)(void *,uint64_t);
static void (*stock_dino_stop_command)(void *,uint64_t,unsigned char);
static unsigned *(*stock_dino_actor_row)(void *,unsigned *,uint64_t);
static void fpg_engine_release(void *,void *);
static void (*stock_dino_route_job)(void *,const void *);
static void (*stock_dino_append_waypoint)(FPGVector *,const void *);
static void *(*stock_dino_allocate_waypoints)(size_t);
static FPDinoWaypointConverter dino_stock_converter;
static FPDinoCorridorMethods dino_stock_corridor;
static FPDinoRegionReady dino_stock_region_ready;
static void (*stock_dino_apply_motion)(void *);
static const unsigned *dino_bank_grid_index,*dino_bank_terrain_index;
static FPDinosaurTerrainMethods dino_bank_methods;
static SRWLOCK dino_water_trace_lock=SRWLOCK_INIT;
static atomic_uint dino_water_trace_complete;
static atomic_uint dino_water_stream_trace_complete;
static atomic_uint dino_water_banks_ready;
static atomic_uint dino_water_trace_stages;
static void dino_sample_admissions(const FPDinosaurTerrainView *terrain);
static void dino_reset_admissions(void);
static void dino_retire_live_plan(int engine_live);
static const float dino_bridge_bank_approach=56.f;
static void dino_offer_crossing(uint64_t actor,void *publisher,const void *route);
static void dino_prepare_dispatched_crossing(void *dispatcher,uint64_t actor,uint64_t command);
static void dino_trace_crossing_move_tick(uint64_t actor,unsigned char result,const void *node,const void *frame);
static void dino_extend_crossing_timeout(uint64_t actor,const void *node,const void *frame,float delta,int drinking);
static void dino_poll_crossing_candidate(void *dispatcher,FPDinosaurTerrainView *terrain);
static void dino_poll_reach_banks(void *dispatcher,const void *registry,FPDinosaurTerrainView *terrain);
static FPGAPI dino_reach_ground_api(void);
static void dino_retire_crossing_candidate(int engine_live);
static uint64_t dino_current_route(void *dispatcher,uint64_t actor);
static int dino_admitted_bank(uint64_t actor,uint64_t geometry,FPDinosaurBankExit bank);
static void dino_retry_rejected_bank(uint64_t actor,uint64_t geometry);

typedef struct {
    /* Retain the stock caller's settings by value across the stop. */
    _Alignas(16) unsigned char origin_override[16],goal_settings[16];
    float scalar,position_w;
    unsigned char mode,flags,options;
    unsigned valid;
} FPDinoPositionSettings;

typedef struct {
    void *dispatcher;
    void *grid;
    uint64_t actor;
    uint64_t command;
    uint64_t route,query_handle;
    unsigned world,revision,bridge_entrance;
    double simulation;
    _Alignas(16) float target[8];
    FPDinoPositionSettings settings;
    FPGNativeRequest proof_template;
} FPDinoMoveContext;

typedef struct {
    void *movement;
    void *dispatcher;
    void *publisher;
    uint64_t actor,route;
    FPDinoWaterDetour detour;
    FPDinoPositionSettings settings;
    unsigned ready_to_dispatch;
    unsigned bank_response_pending;
    unsigned bank_route_accepted;
    unsigned bank_failed;
    _Alignas(16) float original_target[8];
    unsigned has_original_target;
} FPDinoRouteStop;

static FPDinoRouteStop dino_route_stops[256];
static FPDinoMoveContext dino_moves[256];
#include "../dinosaur_native_exit_state.h"
static FPDinoNativeExit dino_native_exits[256];
static void dino_request_native_exit(void *dispatcher,FPDinosaurTerrainView *terrain);
static SRWLOCK dino_route_stop_lock=SRWLOCK_INIT;
static atomic_uint dino_route_stop_world;
static atomic_uint dino_route_dispatch_ready;
static atomic_uint dino_observe_detour_pose;
static atomic_uint_fast64_t dino_command_serial;
static _Atomic uintptr_t dino_scheduler_grid;
static atomic_uint dino_terrain_ready,dino_admissions_waiting;

static atomic_uint dino_strip_profiles;
static _Atomic uintptr_t dino_strip_query_grids[14];
static SRWLOCK dino_strip_lock=SRWLOCK_INIT;
static unsigned dino_strip_generation,dino_strip_world;
static unsigned char dino_strip_banks[sizeof(((FPSpanSnapshot *)0)->spans)/sizeof(FPSpan)];

static void dino_refresh_strip_banks(FPDinosaurTerrainView *terrain){
    const FPSpanSnapshot *snapshot=cached_spans();
    unsigned world=atomic_load(&dino_route_stop_world);
    unsigned generation=snapshot->generation;
    if(!atomic_load(&dino_strip_profiles)||!snapshot->count||
       !TryAcquireSRWLockShared(&dino_strip_lock))return;
    int current=dino_strip_generation==generation&&dino_strip_world==world;
    ReleaseSRWLockShared(&dino_strip_lock);
    if(current)return;

    /* Native terrain callbacks can trigger cost generation. Do not call
       them while holding the lock used by that cost callback. */
    unsigned char verified[sizeof(dino_strip_banks)]={0};
    for(unsigned i=0;i<snapshot->count;i++){
        FPDinosaurBankExit banks[2];
        verified[i]=dinosaur_bank_exits(&snapshot->spans[i],dinosaur_dry_bank_y,terrain,banks)==2;
    }
    if(world!=atomic_load(&dino_route_stop_world)||generation!=atomic_load(&span_generation)||
       !TryAcquireSRWLockExclusive(&dino_strip_lock))return;
    memcpy(dino_strip_banks,verified,sizeof(verified));
    dino_strip_generation=generation;
    dino_strip_world=world;
    ReleaseSRWLockExclusive(&dino_strip_lock);
}

static void dino_reset_route_stops(void){
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    atomic_fetch_add(&dino_route_stop_world,1);
    atomic_store(&dino_route_dispatch_ready,0);
    atomic_store(&dino_observe_detour_pose,0);
    atomic_store(&dino_scheduler_grid,0);
    atomic_store(&dino_strip_profiles,0);
    for(unsigned i=0;i<14;i++)atomic_store(&dino_strip_query_grids[i],0);
    atomic_store(&dino_terrain_ready,0);
    memset(dino_route_stops,0,sizeof(dino_route_stops));
    memset(dino_moves,0,sizeof(dino_moves));
    memset(dino_native_exits,0,sizeof(dino_native_exits));
    dino_bank_stats=(FPDinoBankStats){0};
    for(unsigned i=0;i<8;i++)atomic_store(&dino_bank_active[i],0);
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
    dino_reset_admissions();
}
