_Static_assert(sizeof(FPGuestContext)==64,"November guest capture layout");
extern float fp_guest_context_sample(const float*,void*,const FPGuestContext*,uintptr_t);
extern void fp_guest_context_relay(void);
__asm__(".text\n.globl fp_guest_context_relay\n.seh_proc fp_guest_context_relay\nfp_guest_context_relay:\n"
"subq $120,%rsp\n.seh_stackalloc 120\n.seh_endprologue\n"
"movups %xmm2,48(%rsp)\nmovups %xmm6,64(%rsp)\nmovups %xmm11,80(%rsp)\n"
"movq %rsi,96(%rsp)\nmovq %rbx,104(%rsp)\n"
"leaq 48(%rsp),%r8\nmovq 120(%rsp),%r9\ncallq fp_guest_context_sample\n"
"addq $120,%rsp\nret\n.seh_endproc\n");
