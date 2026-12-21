/* One startup-only registration trial. No guest/render hooks are added.
   The stock file-loader wrapper owns stream creation and finalisation. */
#include <intrin.h>
#include "private_shader_manifest.h"
typedef struct {uint64_t count;void **items;uint64_t capacity,reserved;} FPFxVector;
typedef BOOL (*FPFxLoad)(void*,const char*,FPFxVector*,void*);
static FPFxVector fp_fx_retained;
static int fp_fx_accessible(const void *p,size_t n){
    uintptr_t at=(uintptr_t)p,end=at+n;
    if(at<65536||!n||end<at)return 0;
    for(uintptr_t cur=at;cur<end;){
        MEMORY_BASIC_INFORMATION m;
        if(!VirtualQuery((void*)cur,&m,sizeof(m))||m.State!=MEM_COMMIT||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
        uintptr_t next=(uintptr_t)m.BaseAddress+m.RegionSize;
        if(next<=cur)return 0;cur=next;
    }
    return 1;
}
static int fp_fx_read(const void *p,void *out,size_t n){
    if(!fp_fx_accessible(p,n))return 0;memcpy(out,p,n);return 1;
}
static int fp_fx_pointer(uintptr_t at,uintptr_t *out){return fp_fx_read((void*)at,out,sizeof(*out))&&*out>=65536;}
static uint64_t fp_fx_hash(const unsigned char *p,size_t n){
    uint64_t h=UINT64_C(14695981039346656037);
    for(size_t i=0;i<n;i++)h=(h^p[i])*UINT64_C(1099511628211);
    return h;
}
static int fp_fx_thread_allowed(int32_t current,uint32_t lock_owner,unsigned char worker_flag){
    return (uint32_t)current!=lock_owner&&current>=-1&&current<256&&worker_flag==0xff;
}
static int fp_fx_guards(uintptr_t base){
    IMAGE_DOS_HEADER dos;IMAGE_NT_HEADERS64 nt;
    if(!fp_fx_read((void*)base,&dos,sizeof(dos))||dos.e_magic!=IMAGE_DOS_SIGNATURE||
       dos.e_lfanew<0||dos.e_lfanew>4096||!fp_fx_read((void*)(base+dos.e_lfanew),&nt,sizeof(nt))||
       nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.TimeDateStamp!=FP_EXPECTED_TIMESTAMP||
       nt.OptionalHeader.SizeOfImage!=FP_EXPECTED_IMAGE_SIZE)return 0;
    unsigned char actual[24];
    const uintptr_t offsets[3]={wb_refs[350],wb_refs[351],wb_refs[352]};
    const unsigned char *expected[3]={fp_fx_load_guard,fp_fx_create_guard,fp_fx_finalize_guard};
    for(unsigned i=0;i<3;i++)if(!fp_fx_read((void*)(base+offsets[i]),actual,sizeof(actual))||memcmp(actual,expected[i],sizeof(actual)))return 0;
    return 1;
}
static const char *fp_fx_engine_path(void){
    return "/run_platform/ovldata/SeanB_WorkingBridges/FloatingPathsBridgeEffects.arc";
}
typedef struct {
    uint32_t references,padding;
    uint64_t opaque,count,capacity;
    void *storage;
    float load_factor;
    uint32_t padding2;
    void *manager;
} FPFxNameOwner;
_Static_assert(sizeof(FPFxNameOwner)==0x38,"stock registry owner size");
_Static_assert(offsetof(FPFxNameOwner,count)==0x10,"stock registry count offset");
static uint64_t fp_fx_family_before,fp_fx_family_after;
static int fp_fx_owner_shape(const FPFxNameOwner *owner,void *manager){
    return owner->references>0&&owner->references<1000000&&owner->manager==manager&&
        owner->count>0&&owner->count<=owner->capacity&&owner->capacity<=65536&&
        !(owner->capacity&(owner->capacity-1))&&owner->storage&&
        owner->load_factor>0&&owner->load_factor<1;
}
static BOOL fp_fx_invoke(FPFxLoad load,void *manager,const char *path,FPFxVector *effects,void *name_owner){
    /* Stock constructor 0x1418fdea0 allocates the0x38-byte owner at context+28.
       Stock loader 0x1419002b0 supplies owner+8,not context+8. */
    return load(manager,path,effects,(char*)name_owner+8);
}
static const char *fp_fx_register(HMODULE module){
    wchar_t path[MAX_PATH];DWORD chars=GetModuleFileNameW(module,path,MAX_PATH);
    if(!chars||chars>=MAX_PATH)return "module path unavailable";
    wchar_t *end=wcsrchr(path,L'\\');if(!end)return "module folder unavailable";
    size_t prefix=(size_t)(end+1-path);
    const wchar_t filename[]=L"FloatingPathsBridgeEffects.arc";
    if(prefix+sizeof(filename)/sizeof(wchar_t)>MAX_PATH)return "module path too long";
    memcpy(end+1,filename,sizeof(filename));
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return "archive unavailable";
    LARGE_INTEGER size;BOOL sized=GetFileSizeEx(file,&size);
    if(!sized||size.QuadPart!=FP_FX_BYTES){CloseHandle(file);return "archive size mismatch";}
    unsigned char *bytes=HeapAlloc(GetProcessHeap(),0,FP_FX_BYTES);
    if(!bytes){CloseHandle(file);return "archive check allocation failed";}
    DWORD got=0;BOOL ok=ReadFile(file,bytes,FP_FX_BYTES,&got,NULL);CloseHandle(file);
    uint64_t hash=ok&&got==FP_FX_BYTES?fp_fx_hash(bytes,FP_FX_BYTES):0;
    HeapFree(GetProcessHeap(),0,bytes);
    if(hash!=FP_FX_HASH)return "archive fingerprint mismatch";
    uintptr_t base=(uintptr_t)GetModuleHandleW(NULL);
    if(!fp_fx_guards(base))return "loader code mismatch";
    uintptr_t owner,renderer,device,manager,fx_owner,other,vtable;
    if(!fp_fx_pointer(base+wb_refs[389],&owner)||!fp_fx_pointer(owner+0x88,&renderer)||
       !fp_fx_pointer(renderer,&vtable)||vtable!=base+wb_refs[358]||
       !fp_fx_pointer(renderer+0x260,&device)||!fp_fx_pointer(device+0xe0,&manager)||
       !fp_fx_pointer(manager,&vtable)||vtable!=base+wb_refs[387]||
       !fp_fx_pointer(device+0x118,&fx_owner)||!fp_fx_pointer(fx_owner+0x30,&other)||other!=manager)return "renderer chain unavailable";
    uintptr_t name_owner;
    FPFxNameOwner snapshot;
    if(!fp_fx_pointer(fx_owner,&vtable)||vtable!=base+wb_refs[386]||
       !fp_fx_pointer(fx_owner+0x28,&name_owner)||
       !fp_fx_read((void*)name_owner,&snapshot,sizeof(snapshot))||
       !fp_fx_owner_shape(&snapshot,(void*)manager))return "material registry shape mismatch";
    size_t table_bytes=((snapshot.capacity+63)/64)*8+snapshot.capacity*0x58;
    if(!fp_fx_accessible(snapshot.storage,table_bytes))return "material registry storage unavailable";
    if(snapshot.capacity-snapshot.count<2)return "insufficient material slots";
    fp_fx_family_before=snapshot.count;
    int32_t current=-1;
    if(IsThreadAFiber()){
        uintptr_t fiber=(uintptr_t)__readgsqword(0x20),context;
        if(!fp_fx_pointer(fiber,&context)||!fp_fx_read((void*)context,&current,sizeof(current)))return "fiber context unavailable";
    }
    if(current < -1||current>=256)return "fiber index outside known bounds";
    uint32_t lock_owner;unsigned char worker_flag;
    if(!fp_fx_read((void*)(manager+0x38),&lock_owner,sizeof(lock_owner))||
       !fp_fx_read((void*)(base+wb_refs[390]+(intptr_t)current),&worker_flag,1)||
       !fp_fx_thread_allowed(current,lock_owner,worker_flag))return "not in permitted effects-loading context";
    /* The verified engine helper at 0x141767035 rejects a drive-letter
       path before opening: first character must be / or backslash.
       Stock platform assets are mounted beneath /run_platform/. The absolute
       module path above remains solely for our Windows integrity check. */
    const char *engine_path=fp_fx_engine_path();
    /* Correct registry owner verified against the stock constructor and a live
      154-entry/256-slot table. Engine code performs the actual insertion. */
    FPFxLoad load=(FPFxLoad)(base+wb_refs[350]);
    if(!fp_fx_invoke(load,(void*)manager,engine_path,&fp_fx_retained,(void*)name_owner))return "engine archive load returned false";
    if(fp_fx_retained.count!=4||!fp_fx_retained.items)return "unexpected registered-effect count";
    if(!fp_fx_read((void*)(name_owner+0x10),&fp_fx_family_after,sizeof(fp_fx_family_after))||
       fp_fx_family_after!=fp_fx_family_before+2)return "unexpected material-family count";
    return "registered private bridge material family";
}
static BOOL fp_private_shader_trial(HMODULE module){
    const char *status=fp_fx_register(module);char line[240];
    snprintf(line,sizeof(line),"Working Bridges 1.2: private materials: %s;effects=%llu;families=%llu->%llu;thread=%lu\r\n",status,
             (unsigned long long)fp_fx_retained.count,(unsigned long long)fp_fx_family_before,(unsigned long long)fp_fx_family_after,(unsigned long)GetCurrentThreadId());
    failure_log_line(line);
    return !strcmp(status,"registered private bridge material family");
}
