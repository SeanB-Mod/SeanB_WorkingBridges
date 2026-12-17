/* Native DLL entry point. The subsystem headers share file-local state in this
   translation unit. Keep their declaration order when moving implementations.
   Shared owns span data and executable checks. Actor-specific callbacks live
   under Guest, Vehicle and Dinosaur. Tests compile separately. */
#ifndef FP_PLACEMENT_DIAGNOSTICS
#define FP_PLACEMENT_DIAGNOSTICS 0
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "Shared/bridge_math.h"
#include "Vehicle/vehicle_ground_policy.h"
#define FP_GUEST_AVOIDANCE_CAPTURE 1
#define FP_DINOSAUR_WATER_GOALS 1
#include "Shared/guest_sites.h"

typedef float (*SampleFn)(const float*,void*);
typedef void (*AnnotationFn)(const char*,const char*);
static SampleFn original_sample;
static AnnotationFn original_annotation;
static FPSpan spans[128];
static unsigned span_count;
static SRWLOCK span_lock=SRWLOCK_INIT;
static wchar_t log_path[MAX_PATH];
static BOOL attached;
static uintptr_t guest_context_base;
/* Dedicated pages owned by this DLL;never reuse game-owned storage. */
_Alignas(4096) static unsigned char owned_relay[16384]={0xa5};
static const char *relay_source="none";
static const char *startup_stage="not started";
static DWORD startup_error;
static unsigned startup_queries,startup_allocations;
static int startup_failure(const char *stage){startup_stage=stage;startup_error=GetLastError();return 0;}
static volatile LONG first_height_logged;
static volatile LONG span_log_tick;

/* Working Bridges 1.0 writes startup failures only. Development builds
   can opt into the full log and explicit panel captures. */
#ifndef FP_DEVELOPMENT_LOGS
#define FP_DEVELOPMENT_LOGS 0
#endif
static void failure_log_line(const char *line){
    HANDLE f=CreateFileW(log_path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
                         NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(f!=INVALID_HANDLE_VALUE){DWORD n;WriteFile(f,line,(DWORD)strlen(line),&n,NULL);CloseHandle(f);}
}
static inline void startup_log_line(const char *line){
    if(FP_DEVELOPMENT_LOGS)failure_log_line(line);
}
static void log_line(const char *line){
    if(FP_PLACEMENT_DIAGNOSTICS)startup_log_line(line);
}
#include "Dinosaur/dinosaur_profile.h"
#include "Shared/span_cache.h"
#include "Shared/native_memory.h"
#include "Shared/source_survey.h"
#include "Guest/guest_context_math.h"
static void wheel_capture_reset(void);
static void route_trace_reset(void);
static void bank_reset(void);
static void fphv_release_relay(void);
#include "Guest/guest_route_support.h"
#include "Guest/guest_deck_continuity.h"
#include "Guest/guest_bank_planner.h"
#include "Guest/guest_transit_trial.h"
#include "Guest/guest_exit_layout.h"
#include "Guest/guest_exit_trial.h"
#include "Guest/guest_step_trial.h"
static _Atomic unsigned water_depth_sample_ready;
static int water_depth_sample_x,water_depth_sample_z;
static unsigned water_depth_sample_index;
static float water_depth_sample_depth,water_depth_sample_floor;
static _Atomic unsigned vehicle_water_promotions;
static _Atomic unsigned vehicle_water_reasons[8],vehicle_water_stage[8],vehicle_water_published[8];
#include "Shared/navigation_probe.h"
#include "Guest/guest_context_relay.h"
static void ranger_grid_update(void *grid);
#include "Shared/bridge_water_trial.h"
#include "Shared/cost_observer.h"
#include "Vehicle/vehicle_cost_evidence.h"
#include "Vehicle/ranger_observer.h"
#include "Shared/reachability_probe.h"
#include "Shared/regional_reach_probe.h"
#include "Shared/regional_graph_probe.h"
#include "Guest/guest_wide_capture.h"
#include "Vehicle/vehicle_height_probe.h"
#include "Dinosaur/dinosaur_height_probe.h"
#include "Dinosaur/dinosaur_deck_contact.h"
#define FP_DINOSAUR_DECK_CONTACT 1
#include "Dinosaur/dinosaur_world.h"
#include "Dinosaur/dinosaur_water_goal_runtime.h"
#ifdef FP_DINO_DECK_ANIMATION
#include "Dinosaur/dinosaur_deck_animation.h"
#endif
#include "Shared/pose_relay.h"
#include "Vehicle/vehicle_combined_probe.h"
static _Atomic unsigned nature_world_epoch;
#include "Vehicle/vehicle_route_height.h"
static int fpnf_native_read(void*ctx,uintptr_t source,void*out,size_t length);
#include "Vehicle/vehicle_actual_curve.h"
#include "Vehicle/vehicle_body_probe.h"
#include "Vehicle/vehicle_wheel_trial.h"
#include "Shared/nav_trial.h"
#include "Shared/obstacle_observer.h"
#include "Vehicle/vehicle_obstruction_floor.h"
#include "Shared/bridge_nature_trial.h"
#include "Shared/bridge_scenery_trial.h"
#include "Guest/guest_route_trace.h"
#include "Shared/bridge_prop_surface.h"
#include "Vehicle/vehicle_final_gate.h"
#include "Vehicle/vehicle_clearance.h"
#include "Vehicle/vehicle_shortcut.h"
#include "Vehicle/vehicle_slope_trial.h"
#include "Vehicle/vehicle_water_depth.h"
#include "Vehicle/vehicle_route_capture.h"
static unsigned char *relay_groups[2];
static void release_relay_groups(void);
#include "Shared/source_slope_trial.h"
#include "Vehicle/hybrid_vehicle_runtime.h"
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
static FPGAPI dino_reach_ground_api(void){return fpg_native_api(&fphv_ground_native);}
#endif

/* The order below follows shared state, actor callbacks, then installation. */
#include "Shared/span_updates.h"
#include "Guest/deck_support.h"
#include "Guest/pose_and_collision.h"
#include "Guest/reaction_transfer.h"
#include "Guest/parent_transition.h"
#include "Guest/terrain_write.h"
#include "Shared/relay_allocation.h"
#include "Shared/hook_installation.h"
#include "Shared/bootstrap.h"
