/* Include in the Windows runtime after native_memory.h and the broker.
   Binding does not submit queries. Only the serialized vehicle scheduler may
   invoke the resulting API, outside all of this DLL's owner locks. */
#ifndef FP_GROUND_QUERY_NATIVE_H
#define FP_GROUND_QUERY_NATIVE_H
typedef uint64_t *(*FPGEngineSubmit)(void*,uint64_t*,const FPGNativeRequest*);
typedef unsigned char (*FPGEngineCancel)(void*,uint64_t);
typedef unsigned char(*FPGEngineValidate)(void*,void**);
static FPGEngineValidate fpg_native_validate;
typedef struct {FPGEngineSubmit submit;FPGEngineCancel cancel;uintptr_t result_vtable;} FPGNative;
static uint64_t*fpg_engine_submit(void*c,void*grid,uint64_t*out,const FPGNativeRequest*r){FPGNative*n=c;return n->submit(grid,out,r);}
static void fpg_engine_cancel(void*c,void*grid,uint64_t handle){FPGNative*n=c;(void)n->cancel(grid,handle);}
static int fpg_engine_copy(void*c,const void*p,FPGResult*out){
 FPGNative*n=c;if(!p||!out||!readable(p,0x88)||read_pointer(p,0)!=n->result_vtable||*((const uint8_t*)p+0x50)!=0)return 0;
 uint64_t count=read_pointer(p,0x10)&UINT64_C(0x3fffffffffffffff),capacity=read_pointer(p,0x20);uintptr_t bytes=read_pointer(p,0x18);
 if(count!=1||capacity<count||capacity>1048576||!readable((void*)bytes,1))return 0;
 uint8_t outcome=*(const uint8_t*)bytes;if(outcome>1)return 0;
 *out=(FPGResult){read_pointer(p,0x78),read_pointer(p,0x80),read_u32(p,0x54),1,outcome};return 1;
}
static void fpg_engine_release(void*c,void*p){
 (void)c;if(!p)return;
 /* Dispatcher1632FDD passes one owning shared reference. The result is alive
    throughout this call; copy failure must still release that reference. */
 if(InterlockedDecrement((volatile LONG*)((unsigned char*)p+8))==0){
  typedef void(*Destroy)(void*,unsigned);Destroy destroy=*(Destroy*)(*(uintptr_t*)p);destroy(p,1);
 }
}
static FPGAPI fpg_native_api(FPGNative*n){return(FPGAPI){n,fpg_engine_submit,fpg_engine_cancel,fpg_engine_copy,fpg_engine_release};}
#endif
