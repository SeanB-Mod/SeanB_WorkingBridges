extern void fp_pose_relay(void);
__asm__(".text\n.globl fp_pose_relay\nfp_pose_relay:\nmovq 0x18(%rsi),%r9\njmp fp_dinosaur_world\n");

#if defined(FP_LEGACY_DINOSAUR_TEST) || defined(FP_DINO_DECK_ANIMATION)
extern void fp_foot_relay(void);
uintptr_t fp_foot_original;
__asm__(
".text\n.globl fp_foot_relay\n.seh_proc fp_foot_relay\nfp_foot_relay:\n"
"subq $88,%rsp\n.seh_stackalloc 88\n.seh_endprologue\n"
"movq %rcx,32(%rsp)\nmovq %rdx,40(%rsp)\nmovq %r8,48(%rsp)\nmovq %r9,56(%rsp)\nmovaps %xmm5,64(%rsp)\n"
"movq 0x3a0(%r14),%rax\nmovq (%rax,%rbp,8),%rax\nmovq 0x18(%rax),%r9\n"
#ifdef FP_DINO_DECK_ANIMATION
"callq fp_deck_foot_solve\n"
#else
"callq fp_trace_foot_solve\n"
#endif
"movaps 64(%rsp),%xmm5\nmovq 56(%rsp),%r9\nmovq 48(%rsp),%r8\nmovq 40(%rsp),%rdx\nmovq 32(%rsp),%rcx\n"
"addq $88,%rsp\nret\n.seh_endproc\n");

extern void fp_ground_relay(void);
uintptr_t fp_ground_original;
__asm__(
".text\n"
".globl fp_ground_relay\n"
".seh_proc fp_ground_relay\n"
"fp_ground_relay:\n"
"subq $88, %rsp\n"
".seh_stackalloc 88\n"
".seh_endprologue\n"
"movq %rcx,32(%rsp)\n"
"movq %rdx,40(%rsp)\n"
"movq %r8,48(%rsp)\n"
"movq %r9,56(%rsp)\n"
"movaps %xmm5,64(%rsp)\n"
#ifdef FP_DINO_DECK_ANIMATION
"callq fp_deck_ground\n"
#else
"callq fp_sample_pose\n"
#endif
"movaps 64(%rsp),%xmm5\n"
"movq 56(%rsp),%r9\n"
"movq 48(%rsp),%r8\n"
"movq 40(%rsp),%rdx\n"
"movq 32(%rsp),%rcx\n"
"addq $88,%rsp\n"
"jmpq *fp_ground_original(%rip)\n"
".seh_endproc\n");

#else
uintptr_t fp_foot_original,fp_ground_original;
extern void fp_foot_relay(void);
extern void fp_ground_relay(void);
__asm__(".text\n.globl fp_foot_relay\nfp_foot_relay:\njmpq *fp_foot_original(%rip)\n"
        ".globl fp_ground_relay\nfp_ground_relay:\njmpq *fp_ground_original(%rip)\n");
#endif
