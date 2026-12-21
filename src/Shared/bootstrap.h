/* Coordinate module lifetime, independent material setup and bounded startup retries. */
/* Loaded once by ACSE during initial database setup, before a park runs.
   No proxy DLL or per-frame loader is required. Pin the module so Lua-state
   shutdown cannot unload code while native call sites still reference it. */
static HMODULE own_module;
static INIT_ONCE helper_once=INIT_ONCE_STATIC_INIT;
static const char *startup_source="direct";
static unsigned startup_runs;
static int fp_transient_install_failure(void){
    return startup_stage&&
        ((startup_error==ERROR_NOT_ENOUGH_MEMORY&&!strcmp(startup_stage,"relay allocation"))||
         (startup_error==ERROR_BUSY&&!strcmp(startup_stage,"hook threads busy")));
}
static int fp_bootstrap_retryable(void){
    return !attached&&startup_runs<3&&fp_transient_install_failure();
}
#include "bridge_materials.h"
static INIT_ONCE private_material_once=INIT_ONCE_STATIC_INIT;
static BOOL private_material_ready;
#ifndef FP_PRIVATE_MATERIAL_INSTALL
#define FP_PRIVATE_MATERIAL_INSTALL fp_private_shader_trial
#endif
#ifndef FP_BOOTSTRAP_INSTALL
#define FP_BOOTSTRAP_INSTALL install_guest_calls
#endif
__declspec(dllexport) int FP_Initialize(void *state);
static BOOL initialize_log_path(HMODULE pinned){
    DWORD n=GetModuleFileNameW(own_module?own_module:pinned,log_path,MAX_PATH);
    if(!n||n>=MAX_PATH)return FALSE;
    wchar_t *end=wcsrchr(log_path,L'\\');if(!end)return FALSE;end[1]=0;
    if((size_t)(end+1-log_path)+sizeof(L"FloatingPathsGuestHeight.log")/sizeof(wchar_t)>MAX_PATH)return FALSE;
    lstrcatW(log_path,L"FloatingPathsGuestHeight.log");
    return TRUE;
}
static BOOL CALLBACK initialize_helper(PINIT_ONCE once,PVOID parameter,PVOID *context){
    (void)once;(void)parameter;(void)context;
    HMODULE pinned=NULL;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                          (LPCWSTR)(uintptr_t)&FP_Initialize,&pinned))return FALSE;
    if(!initialize_log_path(pinned))return FALSE;
    startup_stage="installer";startup_error=0;startup_queries=startup_allocations=0;
    startup_runs++;
    int compatible=wb_initialize();
    char resolution[200];
    snprintf(resolution,sizeof(resolution),"Working Bridges resolver: %s %s\r\n",compatible?"357 code, 38 data, 144 sites verified from profile":"inactive",compatible?wb_profile_name():wb_reason);
    failure_log_line(resolution);
    attached=compatible?FP_BOOTSTRAP_INSTALL():startup_failure("game version");
    char message[400];
    if(attached)snprintf(message,sizeof(message),"Working Bridges 1.2: %u guarded sites attached;queries=%u;allocations=%u;allocator=VirtualAlloc2;relay=%llx;range=%llx-%llx;source=%s\r\n",FP_SITE_COUNT,startup_queries,startup_allocations,(unsigned long long)relay_address,(unsigned long long)relay_low,(unsigned long long)relay_high,relay_source);
    else snprintf(message,sizeof(message),"Working Bridges 1.2: native initialization failed;stage=%s;error=%lu;queries=%u;allocations=%u;allocator=VirtualAlloc2;range=%llx-%llx;call sites untouched\r\n",startup_stage,(unsigned long)startup_error,startup_queries,startup_allocations,(unsigned long long)relay_low,(unsigned long long)relay_high);
    failure_log_line(message);
    snprintf(message,sizeof(message),"Working Bridges 1.2: pid=%lu;bootstrap event=%s;attempt=%u;retryable=%u\r\n",(unsigned long)GetCurrentProcessId(),startup_source,startup_runs,fp_bootstrap_retryable()?1u:0u);
    failure_log_line(message);
    /* Allocation and busy-thread failures leave sites untouched. Allow
       a bounded retry on a later frontend event. Other failures stay sealed. */
    return fp_bootstrap_retryable()?FALSE:TRUE;
}
static BOOL CALLBACK initialize_private_materials(PINIT_ONCE once,PVOID parameter,PVOID *context){
    (void)once;(void)context;
    private_material_ready=FP_PRIVATE_MATERIAL_INSTALL((HMODULE)parameter);
    return TRUE;
}
/* This is called from the game's Lua startup callback, never from DllMain.
   Warn once after the InitOnce callbacks have finished. Never alter a save. */
#ifndef FP_COMPAT_NOTICE
#define FP_COMPAT_NOTICE(body) MessageBoxW(NULL,body,L"Working Bridges - compatibility warning",MB_OK|MB_ICONWARNING|MB_SETFOREGROUND|MB_TASKMODAL)
#endif
static void fp_compat_notice(int incompatible,int ready,int retrying,int materials){
    static LONG warned;
    if(!incompatible && (ready || retrying) && materials)return;
    if(InterlockedCompareExchange(&warned,1,0))return;
    FP_COMPAT_NOTICE(incompatible?
      L"Working Bridges could not verify this game build.\n\n"
      L"Bridge support is inactive. Avoid opening or saving parks that use bridges until you install a compatible mod update.":
      L"Working Bridges could not start all bridge features.\n\n"
      L"Avoid loading or saving parks that use bridges. Check FloatingPathsGuestHeight.log for details.");
}
static int fp_initialize_from(void *state,const char *source){
    /* Lua supplies false,true. One result returns true on success;
       two results return false,true for retryable failure;zero is terminal.
       This uses existing argument slots and imports no Lua APIs. */
    (void)state;startup_source=source;
    InitOnceExecuteOnce(&helper_once,initialize_helper,NULL,NULL);
    /* Never call the old material loader on an unrecognised game image. */
    int incompatible=!attached && startup_stage && !strcmp(startup_stage,"game version");
    if(!incompatible && log_path[0])InitOnceExecuteOnce(&private_material_once,initialize_private_materials,
                       own_module?own_module:GetModuleHandleW(NULL),NULL);
    fp_compat_notice(incompatible,attached,fp_bootstrap_retryable(),private_material_ready);
    return attached?1:(fp_bootstrap_retryable()?2:0);
}
#ifndef FP_PREPARE_GAME_BASE
#define FP_PREPARE_GAME_BASE() ((uintptr_t)GetModuleHandleW(NULL))
#endif
__declspec(dllexport) int FP_PrepareRelay(void *state){
    (void)state;
    if(!wb_initialize())return 0;
    uintptr_t base=FP_PREPARE_GAME_BASE();
    if(!base)return 0;
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER*)base;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>4096)return 0;
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64*)(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||!wb_ready||nt->OptionalHeader.SizeOfImage!=wb_size)return 0;
    HMODULE pinned=NULL;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                          (LPCWSTR)(uintptr_t)&FP_PrepareRelay,&pinned))return 0;
    if(!initialize_log_path(pinned))return 0;
    DWORD saved=ERROR_SUCCESS;
    BOOL ok=InitOnceExecuteOnce(&prepare_relay_once,prepare_relay_callback,(PVOID)base,NULL);
    if(!ok)saved=GetLastError();
    char message[280];
    snprintf(message,sizeof(message),"Working Bridges 1.2: early relay reservation=%s;error=%lu;hooks remain inactive;range=%llx-%llx\r\n",
             ok?"ready":"unavailable",(unsigned long)saved,(unsigned long long)relay_low,(unsigned long long)relay_high);
    failure_log_line(message);
    return ok?1:0;
}
__declspec(dllexport) int FP_Initialize(void *state){return fp_initialize_from(state,"direct");}
__declspec(dllexport) int FP_InitializeFromConfigure(void *state){return fp_initialize_from(state,"first-world-configure");}
__declspec(dllexport) int FP_InitializeFromSave(void *state){return fp_initialize_from(state,"save");}
__declspec(dllexport) int FP_InitializeFromTransition(void *state){return fp_initialize_from(state,"transition");}
/* Explicit menu-only retry. Lua verifies current+active frontend worlds;
   native also refuses any known live park/span context. Fatal guard/protection
   failures never reset. No worker thread or in-park patching. */
static unsigned manual_attempts;
static SRWLOCK manual_lock=SRWLOCK_INIT;
__declspec(dllexport) int FP_RetryFromMenu(void *state){
    if(attached)return 1;
    if(atomic_load(&water_world_active)||span_count||manual_attempts>=8)return 0;
    if(!TryAcquireSRWLockExclusive(&manual_lock))return 0;
    int result=0;
    if(!attached&&(!startup_runs||fp_transient_install_failure())){
        manual_attempts++;
        if(startup_runs){InitOnceInitialize(&helper_once);startup_runs=0;}
        result=fp_initialize_from(state,"manual-F8-main-menu");
    }
    ReleaseSRWLockExclusive(&manual_lock);return result;
}
/* Automatic recovery shares the explicit F8 safety gates, but has its own
   bounded budget. Lua calls only from the current AND active start screen.
   Waiting checks do not scan memory. No background worker or in-park retry. */
#ifndef FP_MENU_CLOCK
#define FP_MENU_CLOCK() GetTickCount64()
#endif
static unsigned auto_attempts;
static ULONGLONG auto_next;
static BOOL auto_clock_started;
__declspec(dllexport) int FP_AutoRetryFromMenu(void *state){
    if(attached)return 1;
    if(atomic_load(&water_world_active)||span_count||auto_attempts>=12)return 0;
    if(startup_runs&&!fp_transient_install_failure())return 0;
    ULONGLONG now=FP_MENU_CLOCK();
    if(!auto_clock_started){auto_clock_started=TRUE;auto_next=now+2000;return 2;}
    if(now<auto_next)return 2;
    if(!TryAcquireSRWLockExclusive(&manual_lock))return 2;
    int result=0;
    if(!attached&&!atomic_load(&water_world_active)&&!span_count&&auto_attempts<12&&
       (!startup_runs||fp_transient_install_failure())){
        auto_attempts++;auto_next=now+2000;
        if(startup_runs){InitOnceInitialize(&helper_once);startup_runs=0;}
        result=fp_initialize_from(state,"automatic-main-menu");
        if(result==2&&auto_attempts>=12)result=0;
    }
    ReleaseSRWLockExclusive(&manual_lock);return result;
}
/* F8 edge detection is queried only by the main-menu script, and only accepts
   input while this process owns the foreground window. No global hotkey. */
__declspec(dllexport) int FP_MenuRetryKey(void *state){
    (void)state;static int was_down;DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    int down=pid==GetCurrentProcessId()&&(GetAsyncKeyState(VK_F8)&0x8000)!=0;
    int pressed=down&&!was_down;was_down=down;return pressed?1:0;
}
/* Rendering and the native hooks report readiness independently. A visible
   bridge alone cannot tell the caller whether navigation is attached. */
__declspec(dllexport) BOOL FP_IsAttached(void){return attached;}
__declspec(dllexport) int FP_MaterialsReady(void *state){(void)state;return private_material_ready?1:0;}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved){
    (void)reserved;if(reason==DLL_PROCESS_ATTACH){own_module=module;}
    else if(reason==DLL_THREAD_ATTACH)fp_note_thread_start();
    return TRUE;
}
