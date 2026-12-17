/* Historical vehicle diagnostics are opt-in, never production work. */
#ifndef FP_VEHICLE_OBSERVATIONS
#define FP_VEHICLE_OBSERVATIONS FP_PLACEMENT_DIAGNOSTICS
#endif
/* Diagnostic only: five tile pairs identified in the paired FP137 snapshots. */
static int ranger_readable(const void *pointer,size_t bytes);
static const unsigned vehicle_seam_pairs[5][2]={{6702,6703},{6574,6702},{6573,6574},{6314,6442},{6313,6314}};
static int vehicle_seam_target(unsigned tile){for(unsigned i=0;i<5;i++)if(tile==vehicle_seam_pairs[i][0])return 1;return 0;}
typedef struct {uint32_t w[12];} FPSeamKey;
static FPSeamKey vehicle_seam_seen[256];static _Atomic unsigned vehicle_seam_count;
static SRWLOCK vehicle_seam_lock=SRWLOCK_INIT;
static void observe_vehicle_seam(uint32_t flags,void *view,unsigned a,unsigned b,int vertical){
 if(!FP_VEHICLE_OBSERVATIONS)return;
 if(!regional_context.valid||!vehicle_seam_target(regional_context.tile)||vehicle_seam_count>=256)return;
 FPSurveyGrid g;int valid=0;
 if(TryAcquireSRWLockShared(&water_grid_lock)){
  valid=atomic_load(&water_world_active)&&regional_context.epoch==water_world_epoch&&regional_context.owner==water_grid_owner;
  g=water_grid_geometry;ReleaseSRWLockShared(&water_grid_lock);
 }
 if(!valid||!g.nx||!g.nz||g.nx>4096||g.nz>4096||!isfinite(g.step)||g.step<=0||!isfinite(g.ox)||!isfinite(g.oz))return;
 unsigned tile=regional_context.tile,neighbor=tile+(vertical?g.nx:1),which=5;
 for(unsigned i=0;i<5;i++)if(tile==vehicle_seam_pairs[i][0]&&neighbor==vehicle_seam_pairs[i][1]){which=i;break;}
 if(which==5||neighbor>=(uint64_t)g.nx*g.nz||(!vertical&&tile/g.nx!=neighbor/g.nx))return;
 unsigned ax=a&15,az=(a>>4)&15,bx=b&15,bz=(b>>4)&15;
 if(vertical){if(az!=0||bz!=15||ax!=bx||a/256!=b/256+1)return;}
 else if(ax!=0||bx!=15||az!=bz||a/256<=b/256)return;
 float x0=g.ox+((tile%g.nx+(vertical?0:1))*16+ax+.5f)*g.step;
 float z0=g.oz+((tile/g.nx+(vertical?1:0))*16+az+.5f)*g.step;
 float x1=g.ox+((tile%g.nx)*16+bx+.5f)*g.step,z1=g.oz+((tile/g.nx)*16+bz+.5f)*g.step;
 int inside=0;const FPSpanSnapshot *sp=cached_spans();
 for(unsigned i=0;i<sp->count;i++){float h0,h1;if(cached_span_height(sp,i,x0,z0,-1000000,&h0)&&cached_span_height(sp,i,x1,z1,-1000000,&h1)){inside=1;break;}}
 FPSeamKey key={{tile,neighbor,a&255,b&255,flags,0,0,0,0,(unsigned)inside,0,0}};

 if(a<=4194304&&b<=4194304&&ranger_readable(view,16)){
  uintptr_t data=read_pointer(view,8);
  if(data>=65536&&a<=(UINTPTR_MAX-data)/4&&b<=(UINTPTR_MAX-data)/4&&ranger_readable((void*)(data+(uintptr_t)a*4),4)&&ranger_readable((void*)(data+(uintptr_t)b*4),4)){
   key.w[5]=read_u32((void*)data,(size_t)a*4);key.w[6]=read_u32((void*)data,(size_t)b*4);key.w[10]=1;
  }
 }
 size_t ga=(size_t)neighbor*256+(a&255),gb=(size_t)tile*256+(b&255);
 if(g.flags>=65536&&ga<=(UINTPTR_MAX-g.flags)/4&&gb<=(UINTPTR_MAX-g.flags)/4&&ranger_readable((void*)(g.flags+ga*4),4)&&ranger_readable((void*)(g.flags+gb*4),4)){
  key.w[7]=read_u32((void*)g.flags,ga*4);key.w[8]=read_u32((void*)g.flags,gb*4);key.w[11]=1;
 }

 if(!TryAcquireSRWLockExclusive(&vehicle_seam_lock))return;
 for(unsigned i=0;i<vehicle_seam_count;i++)if(!memcmp(&key,&vehicle_seam_seen[i],sizeof(key))){ReleaseSRWLockExclusive(&vehicle_seam_lock);return;}
 unsigned slot=vehicle_seam_count;if(slot<256)vehicle_seam_seen[vehicle_seam_count++]=key;ReleaseSRWLockExclusive(&vehicle_seam_lock);if(slot>=256)return;
 char line[500];snprintf(line,sizeof(line),"FP138 SEAM sample=%u pair=%u,%u local=%u,%u inside=%u flags=%08x missing=%08x local_valid=%u local_flags=%08x,%08x global_valid=%u global_flags=%08x,%08x A=%.3f,%.3f B=%.3f,%.3f;source unchanged\r\n",slot+1,tile,neighbor,a&255,b&255,inside,flags,0x10001001u&~flags,key.w[10],key.w[5],key.w[6],key.w[11],key.w[7],key.w[8],x0,z0,x1,z1);startup_log_line(line);
}
