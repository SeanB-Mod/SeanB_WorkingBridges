#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../Shared/patch_transaction.h"

typedef DWORD (WINAPI *FPTestLoop)(volatile LONG *);
static FPTestLoop loop_fn;
static volatile LONG stop_loop;
#ifdef WB_TEST_THREAD_START
static int simulate_start;
void wb_test_before_commit(void){if(simulate_start)fp_note_thread_start();}
#endif
static HANDLE entered;
static DWORD WINAPI looping_worker(void *unused){
    (void)unused;
    SetEvent(entered);
    return loop_fn(&stop_loop);
}
static DWORD WINAPI waiting_worker(void *event){
    return WaitForSingleObject(event,5000);
}
int main(void){
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    unsigned char *page=VirtualAlloc(NULL,info.dwPageSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(page);
    const unsigned char loop[]={0x8b,0x01,0x85,0xc0,0x74,0xfa,0xc3};
    memcpy(page,loop,sizeof(loop));
    DWORD old;
    assert(VirtualProtect(page,info.dwPageSize,PAGE_EXECUTE_READ,&old));
    assert(FlushInstructionCache(GetCurrentProcess(),page,sizeof(loop)));
    FPPatch patch={.address=page,.width=6};
    memcpy(patch.original,page,patch.width);
    memset(patch.replacement,0x90,patch.width);
    unsigned char *pages[]={page};
    DWORD protections[1];
    unsigned ready=0;
    loop_fn=(FPTestLoop)page;
    entered=CreateEventW(NULL,TRUE,FALSE,NULL);
    HANDLE worker=CreateThread(NULL,0,looping_worker,NULL,0,NULL);
    assert(worker && WaitForSingleObject(entered,5000)==WAIT_OBJECT_0);
    Sleep(20);
    assert(fp_commit_patches(&patch,1,pages,1,info.dwPageSize,protections,&ready)==FP_PATCH_BUSY);
    assert(!ready && !memcmp(page,patch.original,patch.width));
    InterlockedExchange(&stop_loop,1);
    assert(WaitForSingleObject(worker,5000)==WAIT_OBJECT_0);
    CloseHandle(worker);
    CloseHandle(entered);
    /* The stack heuristic excludes the first address and the end of the
       overwritten range, but rejects a possible return into its interior. */
    uintptr_t stack_word=(uintptr_t)(page+2);
    volatile uintptr_t *volatile address=&stack_word;
    assert(!fp_patch_stack_clear((uintptr_t)address,&patch,1));
    /* The rejected transaction resumed the worker. The next one must
       reject a changed guard before writing, then commit successfully. */
    HANDLE done=CreateEventW(NULL,TRUE,FALSE,NULL);
    worker=CreateThread(NULL,0,waiting_worker,done,0,NULL);
    assert(worker);
    patch.original[0]^=1;
    assert(fp_commit_patches(&patch,1,pages,1,info.dwPageSize,protections,&ready)==FP_PATCH_CHANGED);
    assert(!ready && page[0]==loop[0]);
    patch.original[0]^=1;
#ifdef WB_TEST_THREAD_START
    simulate_start=1;
    assert(fp_commit_patches(&patch,1,pages,1,info.dwPageSize,protections,&ready)==FP_PATCH_BUSY);
    assert(!ready && !memcmp(page,patch.original,patch.width));
    MEMORY_BASIC_INFORMATION deferred;
    assert(VirtualQuery(page,&deferred,sizeof(deferred)) && deferred.Protect==PAGE_EXECUTE_READ);
    simulate_start=0;
    puts("PASS late thread notification, deferred write and restored protection");
#endif
    assert(fp_commit_patches(&patch,1,pages,1,info.dwPageSize,protections,&ready)==FP_PATCH_INSTALLED);
    assert(ready && !memcmp(page,patch.replacement,patch.width));
    MEMORY_BASIC_INFORMATION memory;
    assert(VirtualQuery(page,&memory,sizeof(memory)) && memory.Protect==PAGE_EXECUTE_READ);
    SetEvent(done);
    assert(WaitForSingleObject(worker,5000)==WAIT_OBJECT_0);
    CloseHandle(worker);
    CloseHandle(done);
    VirtualFree(page,0,MEM_RELEASE);
    puts("PASS busy instruction, changed bytes, successful transaction, RX restoration and resumed workers");
    return 0;
}
