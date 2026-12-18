/* Metadata indexed by the shared executable profile's hook order.
   The profile supplies addresses and guards. The installer supplies targets
   and prepares exact replacement bytes before committing the patch. */
typedef enum { FP_HOOK_CODE, FP_HOOK_POINTER } FPHookKind;
typedef struct {
    unsigned short relay_offset;
    unsigned char width;
    FPHookKind kind;
} FPHookMetadata;
_Static_assert(FP_SITE_COUNT==WB_GUARDED_SITE_COUNT,"Hook metadata requires the full release feature set");
static const FPHookMetadata fp_hook_metadata[FP_SITE_COUNT]={
    {    0,  5, FP_HOOK_CODE }, /* 0 guest context height */
    {    0,  5, FP_HOOK_CODE }, /* 1 guest context height */
    {   16,  5, FP_HOOK_CODE }, /* 2 span annotation */
    {   32,  5, FP_HOOK_CODE }, /* 3 crowd navigation cost */
    {   48,  5, FP_HOOK_CODE }, /* 4 source terrain slope */
    {  512,  5, FP_HOOK_CODE }, /* 5 horizontal regional gate */
    { 1024,  5, FP_HOOK_CODE }, /* 6 vertical regional gate */
    {  320,  5, FP_HOOK_CODE }, /* 7 native region builder */
    { 2048,  8, FP_HOOK_CODE }, /* 8 nature seed preparation */
    { 2560,  6, FP_HOOK_CODE }, /* 9 nature seed consumption */
    { 4096,  6, FP_HOOK_CODE }, /* 10 scenery clearance prepare */
    { 4608,  6, FP_HOOK_CODE }, /* 11 scenery clearance consume */
    { 6144,  9, FP_HOOK_CODE }, /* 12 vehicle slope comparison */
    { 7200,  5, FP_HOOK_CODE }, /* 13 ranger preflight submit */
    { 7488,  5, FP_HOOK_CODE }, /* 14 regional reach observer */
    { 7776,  5, FP_HOOK_CODE }, /* 15 regional search observer */
    {  144,  5, FP_HOOK_CODE }, /* 16 vehicle avoidance height sample */
    { 2352,  5, FP_HOOK_CODE }, /* 17 vehicle target height sample */
    { 2880,  5, FP_HOOK_CODE }, /* 18 vehicle route height sample */
    { 3200,  5, FP_HOOK_CODE }, /* 19 car body update */
    { 3200,  5, FP_HOOK_CODE }, /* 20 car body update */
    { 3248,  5, FP_HOOK_CODE }, /* 21 wheel suspension query */
    { 3360,  5, FP_HOOK_CODE }, /* 22 dinosaur motion notification */
    { 3296,  5, FP_HOOK_CODE }, /* 23 dinosaur terrain pose */
    { 3312,  5, FP_HOOK_CODE }, /* 24 dinosaur post-motion pose */
    { 3400,  5, FP_HOOK_CODE }, /* 25 dinosaur foot solver */
    { 3424,  5, FP_HOOK_CODE }, /* 26 dinosaur ground solver */
    { 3504,  7, FP_HOOK_CODE }, /* 27 water depth comparison */
    { 3968,  5, FP_HOOK_CODE }, /* 28 guest travel transform */
    { 3984,  5, FP_HOOK_CODE }, /* 29 guest travel position */
    { 4000,  5, FP_HOOK_CODE }, /* 30 guest route preparation */
    { 4016,  5, FP_HOOK_CODE }, /* 31 crowd native update */
    { 4032,  5, FP_HOOK_CODE }, /* 32 crowd logical update */
    { 4048,  5, FP_HOOK_CODE }, /* 33 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 34 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 35 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 36 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 37 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 38 guest direction and pending step */
    { 4048,  5, FP_HOOK_CODE }, /* 39 guest direction and pending step */
    { 8000,  5, FP_HOOK_CODE }, /* 40 bridge collider transform */
    { 8024,  5, FP_HOOK_CODE }, /* 41 bridge collider interval generation */
    { 8024,  5, FP_HOOK_CODE }, /* 42 bridge collider interval generation */
    { 6720,  5, FP_HOOK_CODE }, /* 43 vehicle eligibility relay */
    { 8192,  7, FP_HOOK_CODE }, /* 44 vehicle clearance relay */
    { 8704,  7, FP_HOOK_CODE }, /* 45 vehicle clearance relay */
    { 9280,  5, FP_HOOK_CODE }, /* 46 vehicle shortcut query */
    { 9312,  9, FP_HOOK_CODE }, /* 47 connected vehicle preparation */
    { 9824,  9, FP_HOOK_CODE }, /* 48 entity vehicle route */
    {10304,  5, FP_HOOK_CODE }, /* 49 actual vehicle curve direction */
    {11000,  5, FP_HOOK_CODE }, /* 50 native feeder height */
    {11200,  6, FP_HOOK_CODE }, /* 51 ranger transform request */
    {11264,  6, FP_HOOK_CODE }, /* 52 ranger position request */
    {11400,  5, FP_HOOK_CODE }, /* 53 ranger route phase */
    {11416,  9, FP_HOOK_CODE }, /* 54 ranger route clear */
    {11432,  5, FP_HOOK_CODE }, /* 55 ranger request begin */
    {11500,  5, FP_HOOK_CODE }, /* 56 guest animation sample */
    {11532,  5, FP_HOOK_CODE }, /* 57 guest pose sample */
    {11564,  5, FP_HOOK_CODE }, /* 58 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 59 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 60 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 61 guest pose callback */
    {11596,  5, FP_HOOK_CODE }, /* 62 guest animation pose */
    {11564,  5, FP_HOOK_CODE }, /* 63 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 64 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 65 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 66 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 67 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 68 guest pose callback */
    {11564,  5, FP_HOOK_CODE }, /* 69 guest pose callback */
    {11628,  5, FP_HOOK_CODE }, /* 70 guest bone pose */
    {11660,  5, FP_HOOK_CODE }, /* 71 guest physics pose */
    {11692,  5, FP_HOOK_CODE }, /* 72 guest transfer deck pose */
    {11724,  5, FP_HOOK_CODE }, /* 73 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 74 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 75 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 76 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 77 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 78 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 79 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 80 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 81 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 82 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 83 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 84 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 85 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 86 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 87 guest start clip */
    {11724,  5, FP_HOOK_CODE }, /* 88 guest start clip */
    {11756,  5, FP_HOOK_CODE }, /* 89 guest collision ground */
    {11788,  5, FP_HOOK_CODE }, /* 90 guest collision sample */
    {11820,  5, FP_HOOK_CODE }, /* 91 guest detachment */
    {11820,  5, FP_HOOK_CODE }, /* 92 guest detachment */
    {11852,  5, FP_HOOK_CODE }, /* 93 guest attachment */
    {11884,  5, FP_HOOK_CODE }, /* 94 guest reaction reparent */
    {11916,  5, FP_HOOK_CODE }, /* 95 guest reaction source pose */
    {11884,  5, FP_HOOK_CODE }, /* 96 guest reaction reparent */
    {11952,  5, FP_HOOK_CODE }, /* 97 guest transfer terrain write */
    {11984, 13, FP_HOOK_CODE }, /* 98 guest body terrain write */
    {12016,  5, FP_HOOK_CODE }, /* 99 dinosaur water on route */
    {    0,  8, FP_HOOK_POINTER }, /* 100 FP_DINOSAUR_WATER_GOAL_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 101 FP_DINOSAUR_DRINK_CHECK_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 102 FP_DINO_CLAIM_START_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 103 FP_DINO_CLAIM_TICK_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 104 FP_DINO_MOVE_START_SITE */
    {12048, 11, FP_HOOK_CODE }, /* 105 FP_DINO_WAYPOINT_SITE */
    {12064,  5, FP_HOOK_CODE }, /* 106 FP_DINO_STREAM_PRIMARY_SITE */
    {12064,  5, FP_HOOK_CODE }, /* 107 FP_DINO_STREAM_ALTERNATE_SITE */
    {12080,  5, FP_HOOK_CODE }, /* 108 FP_DINO_BANK_TERRAIN_SITE */
    {12096,  5, FP_HOOK_CODE }, /* 109 FP_DINO_ROUTE_STOP_SITE */
    {12112,  5, FP_HOOK_CODE }, /* 110 FP_DINO_ROUTE_DISPATCH_SITE */
    {12128,  5, FP_HOOK_CODE }, /* 111 FP_DINO_MOVE_SETTINGS_SITE */
    {12144,  5, FP_HOOK_CODE }, /* 112 FP_DINO_FULL_QUERY_SITE */
    {12160,  5, FP_HOOK_CODE }, /* 113 FP_DINO_ROUTE_JOB_SITE */
    {12160,  5, FP_HOOK_CODE }, /* 114 FP_DINO_ROUTE_JOB_ALT_SITE */
    {12176,  5, FP_HOOK_CODE }, /* 115 FP_DINO_CONVERT_PRIMARY_SITE */
    {12176,  5, FP_HOOK_CODE }, /* 116 FP_DINO_CONVERT_SECONDARY_SITE */
    {12176,  5, FP_HOOK_CODE }, /* 117 FP_DINO_CONVERT_TERTIARY_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 118 FP_DINO_MOVE_TICK_SITE */
    {12192, 22, FP_HOOK_CODE }, /* 119 FP_DINO_CROSSING_PUBLISH_SITE */
    {12224,  5, FP_HOOK_CODE }, /* 120 FP_DINO_RESULT_HANDOFF_SITE */
    {12224,  5, FP_HOOK_CODE }, /* 121 FP_DINO_RESULT_HANDOFF_ALT_SITE */
    {12224,  5, FP_HOOK_CODE }, /* 122 FP_DINO_RESULT_HANDOFF_OTHER_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 123 FP_DINO_WANDER_EVAL_SITE */
    {12240,  5, FP_HOOK_CODE }, /* 124 FP_DINO_QUEUE_SOURCE_SITE */
    {12208,  6, FP_HOOK_CODE }, /* 125 FP_DINO_GOAL_PROVIDER_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 126 FP_DINO_REACH_TICK_SITE */
    {12276,  5, FP_HOOK_CODE }, /* 127 FP_DINO_REACH_SUBMIT_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 128 FP_DINO_REACH_START_SITE */
    {12288,  5, FP_HOOK_CODE }, /* 129 FP_DINO_REACH_INLINE_SITE */
    {12320,  5, FP_HOOK_CODE }, /* 130 FP_DINO_REACH_DIRECT_SITE */
    {12352,  5, FP_HOOK_CODE }, /* 131 FP_DINO_DISPATCH_GATE_SITE */
    {12384,  5, FP_HOOK_CODE }, /* 132 FP_DINO_QUEUE_TRANSFORM_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 133 FP_DINO_TRANSFORM_ACTION_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 134 FP_DINO_TRANSFORM_ACTION_ALT_SITE */
    {12448, 11, FP_HOOK_CODE }, /* 135 FP_DINO_STOP_QUEUE_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 136 FP_DINO_STOP_ACTION_SITE */
    {12608,  5, FP_HOOK_CODE }, /* 137 FP_DINO_JOINT_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 138 FP_DINO_GOAL_NEAR_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 139 FP_DINO_RUN_START_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 140 FP_DINO_RUN_TICK_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 141 FP_DINO_RUN_ABORT_SITE */
    {    0,  8, FP_HOOK_POINTER }, /* 142 FP_DINO_RUN_FINISH_SITE */
    {12640,  5, FP_HOOK_CODE }, /* 143 guest source classifier cleanup */
};
static int fp_pointer_site(unsigned i){return fp_hook_metadata[i].kind==FP_HOOK_POINTER;}
static unsigned fp_site_width(unsigned i){return fp_hook_metadata[i].width;}
static unsigned fp_relay_offset(unsigned i){return fp_hook_metadata[i].relay_offset;}
#include "Profiles/hook_original_bytes.h"
static void fp_expected_hook(unsigned char *out,uintptr_t base,unsigned i){
    memcpy(out,fp_original_bytes[wb_version][i],fp_site_width(i));
    if(fp_pointer_site(i)){
        uintptr_t target;
        memcpy(&target,out,sizeof(target));
        target=base+(target-0x140000000ULL);
        memcpy(out,&target,sizeof(target));
    }
}
#define FP_RELAY_BYTES 16384u
static int relay_interval(uintptr_t base,uintptr_t step,uintptr_t *low,uintptr_t *high){
    if(!step||(step&(step-1))||base>INT64_MAX-FP_EXPECTED_IMAGE_SIZE-INT32_MAX)return 0;
    int64_t lo=0,hi=INT64_MAX;
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        /* Full-width pointer replacements impose no relative reach limit. */
        if(fp_pointer_site(i))continue;
        int64_t origin=(int64_t)base+fp_sites[i]+5-fp_relay_offset(i);
        int64_t a=origin+INT32_MIN,b=origin+INT32_MAX;
        if(a>lo)lo=a;if(b<hi)hi=b;
    }
    if(lo<(int64_t)step)lo=(int64_t)step;
    if(hi<lo)return 0;
    *low=((uintptr_t)lo+step-1)&~(step-1);*high=(uintptr_t)hi&~(step-1);
    return *low<=*high;
}
/* Ask Windows to choose and reserve an address atomically within the exact
   all-call-site interval. No address-space scan, timing delay or park retry. */
typedef PVOID (WINAPI *FPVirtualAlloc2Fn)(HANDLE,PVOID,SIZE_T,ULONG,ULONG,MEM_EXTENDED_PARAMETER*,ULONG);
static FPVirtualAlloc2Fn resolve_relay_allocator(void){
    HMODULE module=GetModuleHandleW(L"KernelBase.dll");
    FARPROC proc=module?GetProcAddress(module,"VirtualAlloc2"):NULL;
    if(!proc){module=GetModuleHandleW(L"kernel32.dll");proc=module?GetProcAddress(module,"VirtualAlloc2"):NULL;}
    return (FPVirtualAlloc2Fn)proc;
}
#ifndef FP_RELAY_RESOLVE
#define FP_RELAY_RESOLVE resolve_relay_allocator
#endif
static uintptr_t relay_low,relay_high,relay_address;
/* Startup-only fallback. Query free regions,then reserve atomically;never
   overwrite occupied memory. Hard limits bound fragmentation/race handling. */
#ifndef FP_RELAY_QUERY
#define FP_RELAY_QUERY VirtualQuery
#define FP_RELAY_RESERVE VirtualAlloc
#endif
static void *reserve_free_relay(uintptr_t low,uintptr_t high,uintptr_t step){
 uintptr_t cursor=low;unsigned tries=0;
 for(unsigned query=0;query<4096&&cursor<=high&&tries<128;query++){
  MEMORY_BASIC_INFORMATION m={0};startup_queries++;
  if(!FP_RELAY_QUERY((void*)cursor,&m,sizeof(m)))break;
  uintptr_t region=(uintptr_t)m.BaseAddress;
  if(m.RegionSize>UINTPTR_MAX-region)break;
  uintptr_t end=region+m.RegionSize;if(end<=cursor)break;
  if(m.State==MEM_FREE){
   uintptr_t at=cursor;if(at<region)at=region;
   if(at>UINTPTR_MAX-(step-1))break;at=(at+step-1)&~(step-1);
   while(at<=high&&at<end&&end-at>=FP_RELAY_BYTES&&tries<128){
    tries++;startup_allocations++;
    void *p=FP_RELAY_RESERVE((void*)at,FP_RELAY_BYTES,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(p){if((uintptr_t)p==at)return p;VirtualFree(p,0,MEM_RELEASE);}
    if(at>UINTPTR_MAX-step)break;at+=step;
   }
  }
  if(end>UINTPTR_MAX-(step-1))break;cursor=(end+step-1)&~(step-1);
 }
 SetLastError(ERROR_NOT_ENOUGH_MEMORY);return NULL;
}
static const unsigned char absolute_jump[]={0xff,0x25,0,0,0,0};
#include "relay_groups.h"
static void *try_owned_relay(uintptr_t low,uintptr_t high){
    uintptr_t at=(uintptr_t)owned_relay;DWORD old;
    if(at<low||at>high||(at&4095u))return NULL;
    if(!VirtualProtect(owned_relay,16384,PAGE_READWRITE,&old))return NULL;
    relay_source="owned-DLL-pages";relay_address=at;return owned_relay;
}
static void *allocate_relay(uintptr_t base){
    SYSTEM_INFO si;GetSystemInfo(&si);
    uintptr_t step=si.dwAllocationGranularity,low,high;
    if(step<FP_RELAY_BYTES||!relay_interval(base,step,&low,&high)||high>UINTPTR_MAX-(step-1)){
        SetLastError(ERROR_INVALID_PARAMETER);return NULL;
    }
    uintptr_t minimum=(uintptr_t)si.lpMinimumApplicationAddress,maximum=(uintptr_t)si.lpMaximumApplicationAddress;
    if(low<minimum)low=(minimum+step-1)&~(step-1);
    if(maximum<step-1){SetLastError(ERROR_INVALID_PARAMETER);return NULL;}
    uintptr_t last=(maximum-(step-1))&~(step-1);if(high>last)high=last;
    if(low>high){SetLastError(ERROR_INVALID_ADDRESS);return NULL;}
    relay_low=low;relay_high=high;
    FPVirtualAlloc2Fn allocate=FP_RELAY_RESOLVE();

    MEM_ADDRESS_REQUIREMENTS requirements={0};
    requirements.LowestStartingAddress=(void*)low;
    requirements.HighestEndingAddress=(void*)(high+step-1);
    requirements.Alignment=step;
    MEM_EXTENDED_PARAMETER parameter={0};
    parameter.Type=MemExtendedParameterAddressRequirements;parameter.Pointer=&requirements;
    void *result=NULL;
    if(allocate){
        startup_allocations++;
        result=allocate(NULL,NULL,FP_RELAY_BYTES,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE,&parameter,1);
    }
    if(!result)result=reserve_free_relay(low,high,step);
    if(!result){
        void *owned=try_owned_relay(low,high);
        if(owned)return owned;
        owned=reserve_relay_groups(base,low,high,step,minimum,last);
        if(owned)return owned;
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);return NULL;
    }
    relay_source="separate-reservation";
    uintptr_t at=(uintptr_t)result;
    if(at<low||at>high||(at&(step-1))){VirtualFree(result,0,MEM_RELEASE);SetLastError(ERROR_INVALID_ADDRESS);return NULL;}
    relay_address=at;return result;
}
/* Reserve once at database setup, before park-load address-space pressure.
   Reservation does not inspect or modify any call sites. */
static unsigned char *prepared_relay;
static uintptr_t prepared_relay_base;
static INIT_ONCE prepare_relay_once=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK prepare_relay_callback(PINIT_ONCE once,PVOID parameter,PVOID *context){
    (void)once;(void)context;
    uintptr_t base=(uintptr_t)parameter;
    unsigned char *relay=allocate_relay(base);
    if(!relay)return FALSE;
    prepared_relay=relay;prepared_relay_base=base;return TRUE;
}
static unsigned char *acquire_guest_relay(uintptr_t base){
    if(prepared_relay&&prepared_relay_base==base){
        unsigned char *relay=prepared_relay;prepared_relay=NULL;return relay;
    }
    return allocate_relay(base);
}
