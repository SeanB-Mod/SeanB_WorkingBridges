/* Permission-only terminal set. Never used by the driving coordinator.
   Each native Boolean in the target vector remains subject to stock ground
   restrictions. One approved target proves reachability to the foundation. */
typedef struct FPHPSet FPHPSet;
typedef struct {FPHPSet*set;unsigned expected;FPGSlot*receiver;} FPHPSetSlot;
struct FPHPSet {FPGNative*native;const uint32_t*goals;unsigned count;FPSession*session;void*grid;FPHPSetSlot slot[FPG_SLOTS];};
static FPHPSet fphp_target_set;
static _Atomic unsigned fphp_region_checks,fphp_region_rejected;

static int fphp_set_copy(void*c,const void*p,FPGResult*out){
 FPHPSetSlot*s=c;FPGNative*n=s->set->native;
 if(!p||!out||!readable(p,0x88)||read_pointer(p,0)!=n->result_vtable)return 0;
 if(*((const uint8_t*)p+0x50)&&(!s->set->session||!s->set->session->certificates.current))return 0;
 uint64_t count=read_pointer(p,0x10)&UINT64_C(0x3fffffffffffffff),capacity=read_pointer(p,0x20);uintptr_t data=read_pointer(p,0x18);
 if(!s->expected||s->expected>64||count!=s->expected||capacity<count||capacity>1048576||!readable((void*)data,(size_t)count))return 0;
 unsigned reachable=0;for(unsigned i=0;i<count;i++){unsigned b=((const uint8_t*)data)[i];if(b>1)return 0;reachable|=b;}
 if(s->receiver&&s->set->session&&s->set->session->certificates.current&&read_pointer(p,0x78)==s->receiver->cookie&&
    (atomic_load(&s->receiver->state)==FPG_PENDING||atomic_load(&s->receiver->state)==FPG_SUBMITTING)){
  InterlockedIncrement((volatile LONG*)((unsigned char*)p+8));s->receiver->certificate=(void*)p;
 }
 *out=(FPGResult){read_pointer(p,0x78),read_pointer(p,0x80),read_u32(p,0x54),1,reachable};return 1;
}
static void fphp_set_release(void*c,void*p){FPHPSetSlot*s=c;fpg_engine_release(s->set->native,p);}
static void fphp_set_cancel(void*c,void*grid,uint64_t handle){FPHPSetSlot*s=c;fpg_engine_cancel(s->set->native,grid,handle);}
static uint64_t*fphp_set_submit(void*c,void*grid,uint64_t*out,const FPGNativeRequest*request){
 FPHPSet*set=c;FPGSlot*slot=request->callback;unsigned index=FPG_SLOTS;
 for(unsigned i=0;i<FPG_SLOTS;i++)if(slot==&set->session->broker.slot[i]){index=i;break;}
 if(index==FPG_SLOTS)return NULL;
 FPHPSetSlot*context=&set->slot[index];context->set=set;context->expected=1;context->receiver=slot;set->grid=grid;
 FPGNativeRequest copy=*request;
 if(set->goals&&set->count&&slot->proof.to==2){context->expected=set->count;copy.destination=(FPGVector){set->count,set->goals,set->count};}
 /* Set the stable per-slot completion context before an immediate callback. */
 slot->api.context=context;return set->native->submit(grid,out,&copy);
}
static FPGAPI fphp_adapter_api(FPHPSet*set){return(FPGAPI){set,fphp_set_submit,fphp_set_cancel,fphp_set_copy,fphp_set_release};}

static int fphp_certificate_current(void*c,void*p){
 FPHPSet*set=c;if(!fpg_native_validate||!set->grid||!readable(set->grid,0x828)||!p||!readable(p,0xa0)||read_pointer(p,0)!=set->native->result_vtable)return 0;
 /* Native1636D10 consumes one passed shared reference on EVERY branch.
    Keep our certificate reference and pass it a separately incremented copy. */
 InterlockedIncrement((volatile LONG*)((unsigned char*)p+8));void*copy=p;atomic_fetch_add(&fphp_region_checks,1);int valid=fpg_native_validate(set->grid,&copy)!=0;if(!valid)atomic_fetch_add(&fphp_region_rejected,1);return valid;
}
static void fphp_certificate_release(void*c,void*p){FPHPSet*set=c;fpg_engine_release(set->native,p);}
static void fphp_adapter_init(FPHPSet*set,FPSession*session,FPGNative*native){
 set->native=native;set->session=session;
 if(fpg_native_validate)session->certificates=(FPSCertificates){set,fphp_certificate_current,fphp_certificate_release};
}
static FPGAPI fphp_set_api(void){return fphp_adapter_api(&fphp_target_set);}
