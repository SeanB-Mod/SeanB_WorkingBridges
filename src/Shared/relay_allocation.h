/* Calculate relay reach for every active site and reserve DLL-owned memory. */
static const unsigned relay_offsets[FP_SITE_COUNT]={0,0,16,32,48,512,1024,320,2048,2560,4096,4608,6144,7200,7488,7776,144,2352,2880,3200,3200,3248,3360,3296,3312,3400,3424,3504,3968,3984,4000,4016,4032,4048,4048,4048,4048,4048,4048,4048,8000,8024,8024,6720,8192,8704,9280,9312,9824,10304,11000,11200,11264,11400,11416,11432,11500,11532,11564,11564,11564,11564,11596,11564,11564,11564,11564,11564,11564,11564,11628,11660,11692,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11724,11756,11788,11820,11820,11852,11884,11916,11884
#ifdef FP_GUEST_AVOIDANCE_CAPTURE
,11952,11984,12016,0,0
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
,0,0,0,12048,12064,12064,12080,12096,12112,12128,12144,12160,12160,12176,12176,12176,0,12192,12224,12224,12224,0,12240,12208,0,12276,0,12288,12320,12352,12384,0,0,12448,0
#ifdef FP_DINO_JOINT_DECK
,12608
#endif
#endif
#endif
};
static int fp_pointer_site(unsigned i){
#ifdef FP_DINO_JOINT_DECK
    if(i==FP_DINO_JOINT_SITE)return 0;
#endif
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    if(i==FP_DINO_DISPATCH_GATE_SITE||i==FP_DINO_REACH_INLINE_SITE||i==FP_DINO_REACH_DIRECT_SITE||i==FP_DINO_REACH_SUBMIT_SITE||i==FP_DINO_WAYPOINT_SITE||i==FP_DINO_CROSSING_PUBLISH_SITE||i==FP_DINO_RESULT_HANDOFF_SITE||
       i==FP_DINO_RESULT_HANDOFF_ALT_SITE||i==FP_DINO_RESULT_HANDOFF_OTHER_SITE||i==FP_DINO_QUEUE_SOURCE_SITE||i==FP_DINO_QUEUE_TRANSFORM_SITE||i==FP_DINO_STOP_QUEUE_SITE||i==FP_DINO_GOAL_PROVIDER_SITE||i==FP_DINO_STREAM_PRIMARY_SITE||
       i==FP_DINO_STREAM_ALTERNATE_SITE||i==FP_DINO_BANK_TERRAIN_SITE||
       i==FP_DINO_ROUTE_STOP_SITE||i==FP_DINO_ROUTE_DISPATCH_SITE||
       (i>=FP_DINO_MOVE_SETTINGS_SITE&&i<=FP_DINO_CONVERT_TERTIARY_SITE))return 0;
#endif
    return i>=FP_DINOSAUR_WATER_GOAL_SITE;
}
static unsigned fp_site_width(unsigned i){
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
    if(i==FP_DINO_STOP_QUEUE_SITE)return 11;
    if(i==FP_DINO_WAYPOINT_SITE)return 11;
    if(i==FP_DINO_GOAL_PROVIDER_SITE)return 6;
    if(i==FP_DINO_CROSSING_PUBLISH_SITE)return 22;
#endif
    if(fp_pointer_site(i))return sizeof(uintptr_t);if(i==98)return 13;if(i==47||i==48||i==54)return 9;if(i==8)return 8;if(i==9)return 6;if(i==12)return 9;if(i==8||i==12||i==27||i==44||i==45)return 7;if(i==10||i==11||i==51||i==52)return 6;return 5;}
#define FP_RELAY_BYTES 16384u
static int relay_interval(uintptr_t base,uintptr_t step,uintptr_t *low,uintptr_t *high){
    if(!step||(step&(step-1))||base>INT64_MAX-FP_EXPECTED_IMAGE_SIZE-INT32_MAX)return 0;
    int64_t lo=0,hi=INT64_MAX;
    for(unsigned i=0;i<FP_SITE_COUNT;i++){
        /* Full-width pointer replacements impose no relative reach limit. */
        if(fp_pointer_site(i))continue;
        int64_t origin=(int64_t)base+fp_sites[i]+5-relay_offsets[i];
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
