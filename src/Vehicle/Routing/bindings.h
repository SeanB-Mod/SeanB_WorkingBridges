/* Validate native bindings and maintain the request relay registration. */
#include "../hybrid_binding_guards.h"
static PRUNTIME_FUNCTION fphv_function_table;
static void fphv_release_relay(void){if(fphv_function_table){RtlDeleteFunctionTable(fphv_function_table);fphv_function_table=NULL;}fphv_ready=0;}
static size_t fphv_emit_request(unsigned char*out,uintptr_t function){
 /* RSI is the current record; R14 is already restored and is NOT a manager.
    The receiving wrapper obtains the manager from the earlier TLS capture. Original
    RCX/RDX/R8/XMM3 are unchanged. Fifth argument is a borrowed context. */
 const unsigned char code[]={0x48,0x83,0xec,0x48,0x4c,0x89,0x74,0x24,0x30,0x48,0x89,0x74,0x24,0x38,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x20,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0,0x48,0x83,0xc4,0x48,0xc3};
 memcpy(out,code,sizeof(code));memcpy(out+26,&function,8);return sizeof(code);
}
static int fphv_layout_valid(uintptr_t base){
 for(unsigned i=0;i<sizeof(fphv_guards)/sizeof(fphv_guards[0]);i++)if(memcmp((void*)(base+fphv_guards[i].rva),fphv_guards[i].bytes,fphv_guards[i].size))return 0;
 if(read_pointer((void*)(base+wb_refs[383]),0x88)!=base+wb_refs[241]||read_pointer((void*)(base+wb_refs[383]),0x90)!=base+wb_refs[240]||read_pointer((void*)(base+wb_refs[383]),0x78)!=base+wb_refs[239]||read_pointer((void*)(base+wb_refs[384]),0)!=base+wb_refs[234])return 0;
 return 1;
}
static int fphv_register_relays(unsigned char*page,uintptr_t base){
 if(!fphv_layout_valid(base))return 0;
 fpg_native_validate=(FPGEngineValidate)(base+wb_refs[270]);
 fphv_begin_original=(void(*)(void*,void*))(base+wb_refs[245]);
 fphv_index=(FPHVIndex)(base+wb_refs[29]);fphv_register=(FPNativeRegisterNotify)(base+wb_refs[203]);fphv_original_callback=(FPHVCallback)(base+wb_refs[234]);fphv_clear=(FPHVCommand)(base+wb_refs[202]);
 fphv_input=(FPNativeWaypointInput)(base+wb_refs[19]);fphv_terminal=(FPNativeTerminalInput)(base+wb_refs[10]);fphv_clear_input=(FPNativeClearInput)(base+wb_refs[24]);
 fphv_ground_native=(FPGNative){(FPGEngineSubmit)(base+wb_refs[285]),(FPGEngineCancel)(base+wb_refs[286]),base+wb_refs[385]};
 fpd_local_update_original=(FPDLocalUpdate)(base+wb_refs[211]);fpd_prepare_work=fphv_prepare;
 unsigned starts[2]={11200,11264};uintptr_t targets[2]={(uintptr_t)&fphv_request_transform,(uintptr_t)&fphv_request_position};
 PRUNTIME_FUNCTION table=(PRUNTIME_FUNCTION)(void*)(page+11328);
 for(unsigned i=0;i<2;i++){size_t size=fphv_emit_request(page+starts[i],targets[i]);if(size>64)return 0;table[i]=(RUNTIME_FUNCTION){starts[i],starts[i]+(DWORD)size,11360};}
 const unsigned char unwind[]={1,4,1,0,4,0x82,0,0};memcpy(page+11360,unwind,8);
 if(!RtlAddFunctionTable(table,2,(DWORD64)(uintptr_t)page))return 0;fphv_function_table=table;
 unsigned char jump[]={0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xe0};uintptr_t phase=(uintptr_t)&fpd_local_update,clear=(uintptr_t)&fphv_provider_clear;
 uintptr_t begin=(uintptr_t)&fphv_begin_request;memcpy(jump+2,&begin,8);memcpy(page+11432,jump,sizeof(jump));
 memcpy(jump+2,&phase,8);memcpy(page+11400,jump,12);memcpy(jump+2,&clear,8);memcpy(page+11416,jump,12);return 1;
}
