/* Read-only evidence AFTER native general eligibility is decided.
   Three span-publication windows maximum; no retained native pointer. */
#define FP_FINAL_GATE_CAP 24u
typedef struct {
 uint32_t generation,epoch,index,count_low,count_high,readable,stage_before,stage_after,published,prior,blocked,final_block,solid,special,predicted,actual,overlaps,bitmap,preset_mask,preset_mode,grid_tag;
 float x,z,low,high,reference,limit,bridge_gradient,query[8];
} FPFinalGateEvidence;
_Static_assert(sizeof(FPFinalGateEvidence)==144,"FP210 reader layout");
static FPFinalGateEvidence final_gate_evidence[FP_FINAL_GATE_CAP];
static _Atomic unsigned final_gate_count,final_gate_calls,final_gate_attempts,final_gate_stopped=1;
static volatile LONG final_gate_arms;
static SRWLOCK final_gate_lock=SRWLOCK_INIT;
static void final_gate_arm(void){
 if(atomic_load(&final_gate_count)>=FP_FINAL_GATE_CAP)return;
 LONG n=InterlockedCompareExchange(&final_gate_arms,0,0);if(n>=3||InterlockedCompareExchange(&final_gate_arms,n+1,n)!=n)return;
 atomic_store(&final_gate_calls,0);atomic_store(&final_gate_attempts,0);atomic_store(&final_gate_stopped,0);
}
static void final_gate_capture(const void*frame,unsigned blocked,unsigned final_block,unsigned stage){
 if(atomic_load(&final_gate_stopped)||!attached||!atomic_load(&water_world_active))return;
 if(atomic_fetch_add(&final_gate_calls,1)>=262144){atomic_store(&final_gate_stopped,1);return;}
 uintptr_t fp=(uintptr_t)frame;if(fp<0x10100)return;float x=read_float(frame,0x70),z=read_float(frame,0x74);if(!isfinite(x)||!isfinite(z))return;
 const FPSpanSnapshot*sp=cached_spans();unsigned overlaps=0;float low=INFINITY,high=-INFINITY,gradient=0;
 for(unsigned i=0;i<sp->count;i++){float y;if(cached_span_height(sp,i,x,z,-1000000,&y)){overlaps++;low=fminf(low,y);high=fmaxf(high,y);const FPSpan*p=&sp->spans[i];float length=hypotf(p->bx-p->ax,p->bz-p->az);if(length>.5f)gradient=fmaxf(gradient,fabsf(p->by-p->ay)/length);}}
 if(!overlaps)return;
 if(atomic_fetch_add(&final_gate_attempts,1)>=8192){atomic_store(&final_gate_stopped,1);return;}
 if(!TryAcquireSRWLockExclusive(&final_gate_lock))return;
 if(atomic_load(&final_gate_stopped))goto finish;
 unsigned count=atomic_load(&final_gate_count);if(count>=FP_FINAL_GATE_CAP){atomic_store(&final_gate_stopped,1);goto finish;}
 unsigned solid=*((const unsigned char*)frame-0xb9),special=*((const unsigned char*)frame-0xa0);
 unsigned predicted=(stage&1)||((solid!=0)&&(special==0))||!(final_block&255);
 for(unsigned i=0;i<count;i++){const FPFinalGateEvidence*e=&final_gate_evidence[i];if(e->generation==sp->generation&&e->predicted==predicted&&e->blocked==(blocked&255)&&e->overlaps==overlaps&&floorf(e->x/16)==floorf(x/16)&&floorf(e->z/16)==floorf(z/16))goto finish;}
 FPFinalGateEvidence e={0};e.generation=sp->generation;e.epoch=atomic_load(&nature_world_epoch);e.x=x;e.z=z;e.low=low;e.high=high;e.bridge_gradient=gradient;e.reference=read_float((void*)(fp-0x68),0);e.prior=*((const unsigned char*)frame-0xc0);e.blocked=blocked&255;e.final_block=final_block&255;e.solid=solid;e.special=special;e.predicted=predicted;e.overlaps=overlaps;e.stage_before=stage;e.index=read_u32(frame,0x640);memcpy(e.query,(char*)frame+0x30,32);
 uintptr_t grid=read_pointer(frame,0x630);FPSurveyGrid g;
 if(readable((void*)grid,0xa00)&&survey_grid((void*)grid,&g)){
  e.grid_tag=fp_grid_tag(grid);e.limit=read_float((void*)grid,0x81c);e.bitmap=nature_raw_hits(frame,(void*)grid);
  uintptr_t output=read_pointer(frame,0x670);
  /* The guarded caller just read/wrote this exact borrowed vector index.
     Do not impose the obsolete65536-index diagnostic limit. */
  if(readable((void*)output,24)){
   uint64_t size=read_pointer((void*)output,0);e.count_low=(unsigned)size;e.count_high=(unsigned)(size>>32);uintptr_t words=read_pointer((void*)output,8);
   if(e.index<(uint64_t)g.nx*g.nz*256&&e.index<=(UINTPTR_MAX-words)/4&&readable((void*)(words+(size_t)e.index*4),4)){e.stage_after=read_u32((void*)(words+(size_t)e.index*4),0);e.actual=e.stage_after&1;e.readable=1;}
  }
  float fx=floorf((x-g.ox)/g.step),fz=floorf((z-g.oz)/g.step);
  if(fx>=0&&fz>=0&&fx<g.nx*16.f&&fz<g.nz*16.f){unsigned xx=(unsigned)fx,zz=(unsigned)fz;size_t cell=((size_t)(zz>>4)*g.nx+(xx>>4))*256+(zz&15)*16+(xx&15);if(cell<=(UINTPTR_MAX-g.flags)/4&&readable((void*)(g.flags+cell*4),4))e.published=read_u32((void*)(g.flags+cell*4),0);}
  uintptr_t cfg=read_pointer((void*)grid,0x448);e.preset_mode=UINT32_MAX;
  if(readable((void*)cfg,0x900)){unsigned mode=*((unsigned char*)cfg+0x328);if(mode==5)mode=*((unsigned char*)cfg+0x2ec);if(mode<=5){if(mode!=5&&!read_pointer((void*)cfg,0x468+mode*0xe0))mode=0;e.preset_mode=mode;e.preset_mask=read_u32((void*)cfg,0x2c0+mode*4);unsigned fallback=*((unsigned char*)cfg+0x2d0+mode);if(fallback<5)e.preset_mask|=read_u32((void*)cfg,0x2c0+fallback*4);}}
 }
 if(e.generation==atomic_load(&span_generation)&&e.epoch==atomic_load(&nature_world_epoch)&&atomic_load(&water_world_active)){
  final_gate_evidence[count]=e;atomic_store_explicit(&final_gate_count,count+1,memory_order_release);
  if(count+1>=16)atomic_store(&final_gate_stopped,1);
 }
finish:ReleaseSRWLockExclusive(&final_gate_lock);
}
static PRUNTIME_FUNCTION final_gate_table;
static size_t emit_final_gate(unsigned char*out,uintptr_t target,unsigned*prefix_end,unsigned*fast,unsigned*slow,unsigned*body_end){
 size_t n=0,jumps[3],jump_slow;
#define FEMIT(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define FDWORD(v) do{uint32_t b=(v);memcpy(out+n,&b,4);n+=4;}while(0)
 FEMIT(0x53);uintptr_t checks[3]={(uintptr_t)&final_gate_stopped,(uintptr_t)&water_world_active,(uintptr_t)&span_count};
 for(unsigned i=0;i<3;i++){FEMIT(0x48,0xbb);memcpy(out+n,&checks[i],8);n+=8;FEMIT(0x83,0x3b,0,(unsigned char)(i?0x74:0x75),0);jumps[i]=n-1;}
 FEMIT(0x5b);*prefix_end=(unsigned)n;FEMIT(0xeb,0);jump_slow=n-1;*fast=(unsigned)n;FEMIT(0x5b,0x80,0x7c,0x24,0x4a,0,0xc3);*slow=(unsigned)n;out[jump_slow]=(unsigned char)(n-jump_slow-1);for(unsigned i=0;i<3;i++)out[jumps[i]]=(unsigned char)(*fast-jumps[i]-1);
 FEMIT(0x48,0x81,0xec,0xc8,0,0,0);
 const unsigned char prefix[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c},mods[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){FEMIT(prefix[i],0x89,mods[i],0x24);FDWORD(0x20+i*8);}
 for(unsigned i=0;i<6;i++){FEMIT(0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24);FDWORD(0x60+i*16);}
 FEMIT(0x48,0x89,0xe9,0x44,0x0f,0xb6,0x44,0x24,0x30,0x0f,0xb6,0xd3,0x45,0x89,0xd1,0x48,0xb8);memcpy(out+n,&target,8);n+=8;FEMIT(0xff,0xd0);
 for(unsigned i=0;i<6;i++){FEMIT(0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24);FDWORD(0x60+i*16);}
 for(unsigned i=0;i<7;i++){FEMIT(prefix[i],0x8b,mods[i],0x24);FDWORD(0x20+i*8);}
 FEMIT(0x48,0x81,0xc4,0xc8,0,0,0);*body_end=(unsigned)n;FEMIT(0x80,0x7c,0x24,0x4a,0,0xc3);
#undef FEMIT
#undef FDWORD
 return n;
}
static int register_final_gate(unsigned char*page){
 unsigned end,fast,slow,body;size_t size=emit_final_gate(page+6720,(uintptr_t)&final_gate_capture,&end,&fast,&slow,&body);if(size>384)return 0;
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+7104);t[0]=(RUNTIME_FUNCTION){6720,6720+end,7144};t[1]=(RUNTIME_FUNCTION){6720+fast,6720+fast+1,7152};t[2]=(RUNTIME_FUNCTION){6720+slow,6720+body,7160};
 const unsigned char a[]={1,1,1,0,1,0x30,0,0},b[]={1,0,1,0,0,0x30,0,0},c[]={1,7,2,0,7,1,25,0};memcpy(page+7144,a,8);memcpy(page+7152,b,8);memcpy(page+7160,c,8);
 if(!RtlAddFunctionTable(t,3,(DWORD64)(uintptr_t)page))return 0;final_gate_table=t;return 1;
}
