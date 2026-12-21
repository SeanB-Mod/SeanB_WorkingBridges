/* Native patch transactions use independent Windows synchronization.
   Keep actor state, allocations and relay construction outside this module. */
#define WIN32_LEAN_AND_MEAN
#include "patch_transaction.h"
#include <tlhelp32.h>
#include <string.h>

#define FP_PATCH_MAX_THREADS 1024u
typedef struct {
    DWORD id;
    HANDLE handle;
} FPPausedThread;

typedef struct {
    unsigned count, suspended;
    LONG epoch;
    FPPausedThread threads[FP_PATCH_MAX_THREADS];
} FPPause;

static BOOL fp_patch_intersects(const FPPatch *patches,unsigned count,uintptr_t ip){
    for(unsigned i=0;i<count;i++){
        uintptr_t start=(uintptr_t)patches[i].address;
        if(ip>=start && ip-start<patches[i].width)return TRUE;
    }
    return FALSE;
}

/* A suspended thread may be inside a function called from an instruction
   whose return address is in a multi-instruction patch. Conservatively
   reject any matching value in its active committed stack. This may defer
   installation for a coincidental value, but never guesses a return address. */
BOOL fp_patch_stack_clear(uintptr_t sp,const FPPatch *patches,unsigned count){
    MEMORY_BASIC_INFORMATION region;
    if(!VirtualQuery((void*)sp,&region,sizeof(region)))return FALSE;
    if(region.State!=MEM_COMMIT || (region.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return FALSE;
    uintptr_t end=(uintptr_t)region.BaseAddress+region.RegionSize;
    if(end<sp || end-sp>1024u*1024u)return FALSE;
    uintptr_t values[512];
    while(sp<end){
        SIZE_T size=end-sp<sizeof(values)?end-sp:sizeof(values), got=0;
        if(!ReadProcessMemory(GetCurrentProcess(),(const void*)sp,values,size,&got)||got!=size)return FALSE;
        for(unsigned j=0;j<got/sizeof(uintptr_t);j++){
            for(unsigned i=0;i<count;i++){
                uintptr_t start=(uintptr_t)patches[i].address;
                if(values[j]>start && values[j]-start<patches[i].width)return FALSE;
            }
        }
        sp+=size;
    }
    return TRUE;
}

static void fp_resume_threads(FPPause *pause){
    /* Restore every worker before closing handles. A rejected transaction
       can own handles for threads it never suspended. */
    while(pause->suspended) ResumeThread(pause->threads[--pause->suspended].handle);
    while(pause->count) CloseHandle(pause->threads[--pause->count].handle);
}

static volatile LONG thread_epoch;
void fp_note_thread_start(void){ InterlockedIncrement(&thread_epoch); }

/* Open every handle before pausing anyone. A thread arriving during
   enumeration or stack checks invalidates this attempt. The epoch detects
   DLL attach notifications, it cannot prevent starts during the final write. */
static BOOL fp_pause_threads(FPPause *pause,const FPPatch *patches,unsigned count){
    DWORD process=GetCurrentProcessId(),current=GetCurrentThreadId();
    pause->epoch=InterlockedCompareExchange(&thread_epoch,0,0);
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if(snapshot==INVALID_HANDLE_VALUE)return FALSE;
    THREADENTRY32 entry={.dwSize=sizeof(entry)};
    BOOL self_seen=FALSE,complete=FALSE;
    if(Thread32First(snapshot,&entry)){
        do {
            if(entry.th32OwnerProcessID==process){
                DWORD id=entry.th32ThreadID;
                if(id==current)self_seen=TRUE;
                else {
                    if(pause->count==FP_PATCH_MAX_THREADS)goto collected;
                    HANDLE h=OpenThread(THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION,FALSE,id);
                    if(!h)goto collected;
                    pause->threads[pause->count++]=(FPPausedThread){id,h};
                    if(GetProcessIdOfThread(h)!=process)goto collected;
                }
            }
            entry.dwSize=sizeof(entry);
        }while(Thread32Next(snapshot,&entry));
        complete=GetLastError()==ERROR_NO_MORE_FILES;
    }
collected:
    CloseHandle(snapshot);
    if(!complete||!self_seen)goto busy;
    for(unsigned i=0;i<pause->count;i++){
        if(SuspendThread(pause->threads[i].handle)==(DWORD)-1)goto busy;
        pause->suspended++;
    }
    for(unsigned i=0;i<pause->count;i++){
        CONTEXT context={.ContextFlags=CONTEXT_CONTROL};
        if(!GetThreadContext(pause->threads[i].handle,&context)||
           fp_patch_intersects(patches,count,(uintptr_t)context.Rip)||
           !fp_patch_stack_clear((uintptr_t)context.Rsp,patches,count))goto busy;
    }
    if(pause->epoch==InterlockedCompareExchange(&thread_epoch,0,0))return TRUE;
busy:
    fp_resume_threads(pause);
    return FALSE;
}

/* The caller supplies distinct pages for all patches. No page is modified
   until all threads have paused and all original bytes have been rechecked.
   Flush before resuming; on a cache failure restore the original bytes
   before restoring page protections. */
FPPatchResult fp_commit_patches(const FPPatch *patches,unsigned count,
                                       unsigned char **pages,unsigned page_count,DWORD page_size,
                                       DWORD *protections,unsigned *ready){
    FPPause pause={0};
    if(!fp_pause_threads(&pause,patches,count))return FP_PATCH_BUSY;
    FPPatchResult result=FP_PATCH_CHANGED;
    unsigned writable=0;
    for(unsigned i=0;i<count;i++)
        if(memcmp(patches[i].address,patches[i].original,patches[i].width))goto end;
    result=FP_PATCH_PROTECTION_FAILED;
    for(;writable<page_count;writable++)
        if(!VirtualProtect(pages[writable],page_size,PAGE_EXECUTE_READWRITE,&protections[writable]))goto restore;
#ifdef WB_TEST_THREAD_START
    extern void wb_test_before_commit(void);
    wb_test_before_commit();
#endif
    /* Check again after all page protection work and before the first write. */
    if(pause.epoch!=InterlockedCompareExchange(&thread_epoch,0,0)){
        result=FP_PATCH_BUSY;goto restore;
    }
    for(unsigned i=0;i<count;i++)memcpy(patches[i].address,patches[i].replacement,patches[i].width);
    result=FP_PATCH_INSTALLED;
    for(unsigned i=0;i<count;i++){
        if(!FlushInstructionCache(GetCurrentProcess(),patches[i].address,patches[i].width)){
            result=FP_PATCH_CACHE_FAILED;
            for(unsigned j=0;j<count;j++)memcpy(patches[j].address,patches[j].original,patches[j].width);
            for(unsigned j=0;j<count;j++)
                if(!FlushInstructionCache(GetCurrentProcess(),patches[j].address,patches[j].width))
                    result=FP_PATCH_ROLLBACK_CACHE_FAILED;
            break;
        }
    }
restore:
    for(unsigned i=0;i<writable;i++){
        DWORD previous;
        if(!VirtualProtect(pages[i],page_size,protections[i],&previous)&&result==FP_PATCH_INSTALLED)
            result=FP_PATCH_INSTALLED_PROTECTION_WARNING;
    }
end:
    if(result==FP_PATCH_INSTALLED||result==FP_PATCH_INSTALLED_PROTECTION_WARNING)*ready=1;
    fp_resume_threads(&pause);
    return result;
}
