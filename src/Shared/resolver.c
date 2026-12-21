/* Resolve a reviewed native executable layout before using game addresses.
   This module owns the registry, resolved references and initialization gate. */
#define WIN32_LEAN_AND_MEAN
#include "resolver.h"
#include <bcrypt.h>
#include <string.h>
struct WBProfile {
    const char *name;
    DWORD length;
    unsigned char digest[32];
    DWORD sections[3][4];
    unsigned long references[395];
};
#include "Profiles/registry.h"
unsigned wb_version;
DWORD wb_size,wb_stamp;
BOOL wb_ready;
const char *wb_reason="not initialized";
static INIT_ONCE wb_once=INIT_ONCE_STATIC_INIT;

static int wb_hash(const unsigned char *p,DWORD n,unsigned char out[32]){
    BCRYPT_ALG_HANDLE h=NULL;
    if(BCryptOpenAlgorithmProvider(&h,BCRYPT_SHA256_ALGORITHM,NULL,0)<0)return 0;
    NTSTATUS result=BCryptHash(h,NULL,0,(PUCHAR)p,n,out,32);
    BCryptCloseAlgorithmProvider(h,0);
    return result>=0;
}
const char *wb_resolve(const unsigned char *file,DWORD bytes,const IMAGE_NT_HEADERS64 *live){
    if(bytes<4096)return "short file";
    const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)file;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||dos->e_lfanew>3000)return "invalid DOS header";
    const IMAGE_NT_HEADERS64 *nt=(const IMAGE_NT_HEADERS64*)(file+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||
       nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt->FileHeader.NumberOfSections<3||
       nt->FileHeader.SizeOfOptionalHeader!=sizeof(IMAGE_OPTIONAL_HEADER64)||
       nt->OptionalHeader.ImageBase!=0x140000000ULL||nt->OptionalHeader.SizeOfImage<0x3700000)return "invalid PE";
    if(live&&(live->Signature!=nt->Signature||live->FileHeader.TimeDateStamp!=nt->FileHeader.TimeDateStamp||
        live->OptionalHeader.SizeOfImage!=nt->OptionalHeader.SizeOfImage||
        live->FileHeader.SizeOfOptionalHeader!=nt->FileHeader.SizeOfOptionalHeader||
        live->FileHeader.NumberOfSections!=nt->FileHeader.NumberOfSections||
        memcmp(IMAGE_FIRST_SECTION(live),IMAGE_FIRST_SECTION(nt),3*sizeof(IMAGE_SECTION_HEADER))))
        return "disk and process differ";
    const IMAGE_SECTION_HEADER *sec=IMAGE_FIRST_SECTION(nt);
    if(!(sec->Characteristics&IMAGE_SCN_MEM_EXECUTE))return "non-executable section";
    DWORD hashed=0;
    unsigned char digest[32];
    for(unsigned v=0;v<3;v++){
        const struct WBProfile *p=&wb_layouts[v];
        if(p->length>bytes-1024)continue;
        unsigned i=0;
        for(;i<3;i++)if(memcmp(&sec[i].Misc.VirtualSize,p->sections[i],16))break;
        if(i!=3)continue;
        if(hashed!=p->length){
            if(!wb_hash(file+1024,p->length,digest))return "hash unavailable";
            hashed=p->length;
        }
        if(memcmp(digest,p->digest,32))continue;
        /* The cryptographic digest authenticates the complete reviewed
           layout. The offline migration tool discovers relocated references.
           Scanning for the same already-verified addresses at runtime adds
           no independent evidence. */
        for(i=0;i<WB_PROFILE_SITE_COUNT;i++)fp_sites[i]=p->references[wb_site_index[i]];
        /* All reviewed 1.6 layouts have the same classifier-relative cleanup
           call. Its complete local sequence is independently guarded. */
        fp_sites[WB_GUEST_SOURCE_SITE]=fp_sites[4]+WB_GUEST_SOURCE_DELTA;
        memcpy(wb_refs,p->references,sizeof(wb_refs));
        wb_version=v;
        wb_size=nt->OptionalHeader.SizeOfImage;wb_stamp=nt->FileHeader.TimeDateStamp;
        return NULL;
    }
    return "unverified game layout";
}
static BOOL CALLBACK wb_start(PINIT_ONCE o,PVOID arg,PVOID *ctx){
    (void)o;(void)arg;(void)ctx;
    static wchar_t path[32768]; /* Initialised once under wb_once. */
    DWORD len=GetModuleFileNameW(NULL,path,32768);
    wb_reason="executable unavailable";
    if(!len||len>=32768)return TRUE;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if(h==INVALID_HANDLE_VALUE)return TRUE;
    DWORD size=0x3700000,got=0;
    unsigned char *data=HeapAlloc(GetProcessHeap(),0,size);
    if(data&&ReadFile(h,data,size,&got,NULL)){
        const unsigned char *base=(const unsigned char*)GetModuleHandleW(NULL);
        if(base){
            const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)base;
            if(dos->e_lfanew>=64&&dos->e_lfanew<=3000)
                wb_reason=wb_resolve(data,got,(const IMAGE_NT_HEADERS64*)(base+dos->e_lfanew));
        }
    }
    if(data)HeapFree(GetProcessHeap(),0,data);
    CloseHandle(h);
    wb_ready=wb_reason==NULL;
    return TRUE;
}
BOOL wb_initialize(void){
    return InitOnceExecuteOnce(&wb_once,wb_start,NULL,NULL)&&wb_ready;
}

const char *wb_profile_name(void){return wb_layouts[wb_version].name;}
