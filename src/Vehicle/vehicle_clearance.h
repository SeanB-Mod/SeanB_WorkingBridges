/* Preserve original general eligibility across the native class-6
   neighbour halo only when both cells have support on the same bridge.
   The class-6 clearance bit and every original general obstruction survive.
   Work runs only inside native rebuilds. No park edits or idle surveys. */
#define FP_CLEARANCE_CELLS (2048u*2048u)
typedef struct {
 unsigned valid,generation,epoch,count,width,height;
 int x0,z0;
 float ox,oz,step;
 uintptr_t frame_tag,output_tag;
 unsigned char allowed[FP_CLEARANCE_CELLS/8];
} FPClearanceScope;
static _Thread_local FPClearanceScope clearance_scope;
/* Own aggregate counters only; no per-frame writes or log stream. */
static _Atomic unsigned clearance_scopes,clearance_preserved;
static uintptr_t clearance_tag(uintptr_t p){return p^(p>>17)^((uintptr_t)0x9e3779b9u<<19);}
static void clearance_begin(void*grid,const int*bounds,const int*extent,const void*output,uintptr_t entry_sp){
 (void)bounds;FPClearanceScope*c=&clearance_scope;c->valid=0;
 if(FP_HYBRID_STOCK_GROUND)return;
 if(!atomic_load(&water_world_active)||!cached_spans()->count)return;
 FPSurveyGrid g;if(!survey_grid(grid,&g)||!readable(extent,16)||!readable(output,24))return;
 int v[4];memcpy(v,extent,16);
 int64_t w=(int64_t)v[2]-v[0],h=(int64_t)v[3]-v[1];
 if(w<=0||h<=0||w>2048||h>2048||(w&15)||(h&15))return;
 uint64_t n=(uint64_t)w*h,size=read_pointer(output,0);uintptr_t words=read_pointer(output,8);
 if(n>FP_CLEARANCE_CELLS||size<n||size>FP_CLEARANCE_CELLS||!words||n>(UINTPTR_MAX-words)/4||!readable((void*)words,(size_t)n*4))return;
 if(v[0]<0||v[1]<0||v[2]>(int)g.nx*16||v[3]>(int)g.nz*16)return;
 c->generation=atomic_load(&span_generation);c->epoch=atomic_load(&nature_world_epoch);
 c->count=(unsigned)n;c->width=(unsigned)w;c->height=(unsigned)h;c->x0=v[0];c->z0=v[1];c->ox=g.ox;c->oz=g.oz;c->step=g.step;
 c->frame_tag=clearance_tag(entry_sp-0x4e8);c->output_tag=clearance_tag((uintptr_t)output);
 const uint32_t*a=(const uint32_t*)words;
 for(unsigned i=0;i<n;i+=8){unsigned b=0;for(unsigned k=0;k<8;k++)b|=(a[i+k]&1)<<k;c->allowed[i>>3]=(unsigned char)b;}
 if(c->generation==atomic_load(&span_generation)&&c->epoch==atomic_load(&nature_world_epoch)&&atomic_load(&water_world_active)){c->valid=1;atomic_fetch_add(&clearance_scopes,1);atomic_fetch_add(&vp_surface_revision,1);}
}
static void clearance_xz(const FPClearanceScope*c,unsigned i,float*x,float*z){
 unsigned tile=i>>8,tx=tile/(c->width>>4),tz=tile%(c->width>>4);
 /* Native vectors are tile-major, X tiles run fastest. */
 *x=c->ox+(c->x0+tz*16+(i&15)+.5f)*c->step;
 *z=c->oz+(c->z0+tx*16+((i>>4)&15)+.5f)*c->step;
}
static unsigned clearance_mask(const void*frame,unsigned source,unsigned target,unsigned word,const void*output){
 unsigned result=word&0xffffffbeu;FPClearanceScope*c=&clearance_scope;
 if(FP_HYBRID_STOCK_GROUND)return result;
 if(!(word&1)||!c->valid||!atomic_load(&water_world_active)||c->generation!=atomic_load(&span_generation)||c->epoch!=atomic_load(&nature_world_epoch)||c->frame_tag!=clearance_tag((uintptr_t)frame)||source>=c->count||target>=c->count)return result;
 if(c->output_tag!=clearance_tag((uintptr_t)output))return result;
 if(!(c->allowed[source>>3]&(1u<<(source&7)))||!(c->allowed[target>>3]&(1u<<(target&7))))return result;
 float sx,sz,tx,tz;clearance_xz(c,source,&sx,&sz);clearance_xz(c,target,&tx,&tz);
 if(fabsf(sx-tx)>c->step*1.01f||fabsf(sz-tz)>c->step*1.01f)return result;
 const FPSpanSnapshot*sp=cached_spans();
 for(unsigned i=0;i<sp->count;i++){
  const FPSpan*p=&sp->spans[i];if(!(fabsf(p->half_width-2)<.01f||fabsf(p->half_width-3)<.01f||fabsf(p->half_width-4)<.01f))continue;
  float a,b;if(cached_span_height(sp,i,sx,sz,-1000000,&a)&&cached_span_height(sp,i,tx,tz,-1000000,&b)){atomic_fetch_add(&clearance_preserved,1);return result|1;}
 }
 return result;
}
static PRUNTIME_FUNCTION clearance_table;
static size_t emit_clearance(unsigned char*out,unsigned kind,unsigned*body_end){
 size_t n=0;
#define CEMIT(...) do{const unsigned char b[]={__VA_ARGS__};memcpy(out+n,b,sizeof(b));n+=sizeof(b);}while(0)
#define CDWORD(v) do{uint32_t b=(v);memcpy(out+n,&b,4);n+=4;}while(0)
 CEMIT(0x48,0x81,0xec,(unsigned char)(kind?0xc8:0xd0),0,0,0);
 const unsigned char pre[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c},mod[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){CEMIT(pre[i],0x89,mod[i],0x24);CDWORD(0x28+i*8);}
 for(unsigned i=0;i<6;i++){CEMIT(0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24);CDWORD(0x60+i*16);}
 uintptr_t fn;
 if(!kind){
  CEMIT(0x48,0x8d,0x84,0x24,0xd8,0,0,0,0x48,0x89,0x44,0x24,0x20);fn=(uintptr_t)&clearance_begin;
 }else{
  CEMIT(0x48,0x89,0xe9,0x8b,0x94,0x24,0x24,0x01,0,0,0x41,0x89,0xf8,0x44,0x8b,0x4c,0x24,0x28,0x4c,0x89,0x6c,0x24,0x20);fn=(uintptr_t)&clearance_mask;
 }
 CEMIT(0x48,0xb8);memcpy(out+n,&fn,8);n+=8;CEMIT(0xff,0xd0);
 if(kind)CEMIT(0x89,0xc0,0x48,0x89,0x44,0x24,0x28);
 for(unsigned i=0;i<6;i++){CEMIT(0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24);CDWORD(0x60+i*16);}
 for(unsigned i=0;i<7;i++){CEMIT(pre[i],0x8b,mod[i],0x24);CDWORD(0x28+i*8);}
 CEMIT(0x48,0x81,0xc4,(unsigned char)(kind?0xc8:0xd0),0,0,0);*body_end=(unsigned)n;
 if(!kind)CEMIT(0x48,0x8d,0x44,0x24,0x08,0x4c,0x89,0x40,0x18);
 else CEMIT(0x89,0x7c,0x24,0x50,0x85,0xc0);
 CEMIT(0xc3);
#undef CEMIT
#undef CDWORD
 return n;
}
static int register_clearance(unsigned char*page){
 unsigned ends[2];for(unsigned i=0;i<2;i++)if(emit_clearance(page+8192+i*512,i,&ends[i])>512)return 0;
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+9216);
 for(unsigned i=0;i<2;i++)t[i]=(RUNTIME_FUNCTION){8192+i*512,8192+i*512+ends[i],9248+i*8};
 const unsigned char info[]={1,7,2,0,7,1,26,0,1,7,2,0,7,1,25,0};memcpy(page+9248,info,16);
 if(!RtlAddFunctionTable(t,2,(DWORD64)(uintptr_t)page))return 0;clearance_table=t;return 1;
}
