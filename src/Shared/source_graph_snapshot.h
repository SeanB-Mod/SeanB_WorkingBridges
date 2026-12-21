/* Explicit anchor-attempt snapshot only. Copies our graph and bounded source
   tiles for offline replay. No planner predicate, route, key or actor writes. */
#ifndef FP_SOURCE_GRAPH_SNAPSHOT_H
#define FP_SOURCE_GRAPH_SNAPSHOT_H
#define FPSG_TILES 128u
#define FPSG_VISITS 8192u
#define FPSG_VERSION 1u
typedef int (*FPSGRead)(void*,uintptr_t,void*,size_t);
typedef void (*FPSGWrite)(void*,const char*);
typedef struct {unsigned cell;uint32_t flags[256];} FPSGTile;
typedef struct {
 unsigned attempted,valid,partial,unstable,tiles,visits,read_failures,limit_reason;
 int native_origin_x,native_origin_z;FPSurveyGrid geometry;
 FPBankGraph graph;FPSGTile tile[FPSG_TILES];
} FPSGSnapshot;
static int fpsg_read(FPSGRead read,void*ctx,uintptr_t p,void*out,size_t n){return p&&n&&p<=UINTPTR_MAX-n&&read(ctx,p,out,n);}
static int fpsg_metadata(FPSGRead read,void*ctx,uintptr_t grid,FPSurveyGrid*g,int*ix,int*iz){
 unsigned char b[0x1bc];if(grid>UINTPTR_MAX-0x2ec||!fpsg_read(read,ctx,grid+0x2ec,b,sizeof(b)))return 0;
 memcpy(&g->step,b,4);memcpy(&g->nx,b+0x10,4);memcpy(&g->nz,b+0x14,4);
 memcpy(&g->ox,b+0x104,4);memcpy(&g->oz,b+0x10c,4);memcpy(ix,b+0x11c,4);memcpy(iz,b+0x124,4);memcpy(&g->flags,b+0x1b4,8);
 return g->nx&&g->nz&&g->nx<=4096&&g->nz<=4096&&g->flags&&isfinite(g->step)&&g->step>=.1f&&g->step<=16&&isfinite(g->ox)&&isfinite(g->oz);
}
static int fpsg_same_grid(const FPSurveyGrid*a,const FPSurveyGrid*b){return a->nx==b->nx&&a->nz==b->nz&&a->step==b->step&&a->ox==b->ox&&a->oz==b->oz&&a->flags==b->flags;}
static int fpsg_tile(FPSGSnapshot*s,unsigned cell,FPSGRead read,void*ctx){
 if(++s->visits>FPSG_VISITS){s->partial=1;s->limit_reason=2;return 0;}
 for(unsigned i=0;i<s->tiles;i++)if(s->tile[i].cell==cell)return 1;
 if(s->tiles==FPSG_TILES){s->partial=1;s->limit_reason=1;return 0;}
 uint64_t offset=(uint64_t)cell*1024;if(offset>UINTPTR_MAX-s->geometry.flags){s->partial=1;s->read_failures++;return 0;}
 FPSGTile*t=&s->tile[s->tiles];t->cell=cell;
 if(!fpsg_read(read,ctx,s->geometry.flags+(uintptr_t)offset,t->flags,sizeof(t->flags))){s->partial=1;s->read_failures++;return 0;}
 s->tiles++;return 1;
}
static int fpsg_rect(FPSGSnapshot*s,float x0,float z0,float x1,float z1,float radius,FPSGRead read,void*ctx){
 const FPSurveyGrid*g=&s->geometry;double size=16.0*g->step;
 double a=floor((fmin(x0,x1)-radius-g->ox)/size),b=floor((fmax(x0,x1)+radius-g->ox)/size);
 double d=floor((fmin(z0,z1)-radius-g->oz)/size),e=floor((fmax(z0,z1)+radius-g->oz)/size);
 if(!isfinite(a)||!isfinite(b)||!isfinite(d)||!isfinite(e)||a<0||d<0||b>=g->nx||e>=g->nz){s->partial=1;s->limit_reason=3;return 0;}
 for(unsigned z=(unsigned)d;z<=(unsigned)e;z++)for(unsigned x=(unsigned)a;x<=(unsigned)b;x++)if(!fpsg_tile(s,z*g->nx+x,read,ctx))return 0;
 return 1;
}
static void fpsg_capture(FPSGSnapshot*s,const FPBankGraph*g,uintptr_t grid,const FPSurveyGrid*expected,FPSGRead read,void*ctx){
 s->attempted=1;
 if(!g->valid||!g->curves_valid||!g->widths_valid||g->nodes>FP_BANK_NODES||g->edges>FP_BANK_EDGES||g->bridges>WB_MAX_SPANS||
    !fpsg_metadata(read,ctx,grid,&s->geometry,&s->native_origin_x,&s->native_origin_z)||!fpsg_same_grid(&s->geometry,expected)){s->partial=1;s->geometry.flags=0;return;}
 memcpy(&s->graph,g,sizeof(*g));
 for(unsigned edge=0;edge<g->edges;edge++){
  const FPBankCurve*p=&g->curve[edge];float radius=g->widths[edge]*.5f+1.f;
  if(p->count<2||p->count>17||!isfinite(radius)||radius<2||radius>21){s->partial=1;break;}
  for(unsigned j=1;j<p->count;j++)if(!fpsg_rect(s,p->p[j-1][0],p->p[j-1][1],p->p[j][0],p->p[j][1],radius,read,ctx))goto copied;
 }
copied:;
 /* Matching rereads expose observed changes; this does not acquire a native
    grid-publication lock or prove an atomic generation of in-place tile data. */
 FPSurveyGrid after;int ix,iz;
 if(!fpsg_metadata(read,ctx,grid,&after,&ix,&iz)||!fpsg_same_grid(&s->geometry,&after)||ix!=s->native_origin_x||iz!=s->native_origin_z)s->unstable=1;
 uint32_t verify[256];for(unsigned i=0;i<s->tiles;i++){
  uintptr_t at=s->geometry.flags+(uintptr_t)s->tile[i].cell*1024;
  if(!fpsg_read(read,ctx,at,verify,sizeof(verify))||memcmp(verify,s->tile[i].flags,sizeof(verify))){s->unstable=1;break;}
 }
 s->valid=!s->partial&&!s->unstable&&s->tiles;s->geometry.flags=0;
}
static void fpsg_recheck(FPSGSnapshot*s,uintptr_t grid,const FPSurveyGrid*borrowed,FPSGRead read,void*ctx){
 if(!s->attempted||!s->valid)return;
 FPSurveyGrid after,expected=s->geometry;expected.flags=borrowed->flags;int ix,iz;
 if(!fpsg_metadata(read,ctx,grid,&after,&ix,&iz)||!fpsg_same_grid(&expected,&after)||ix!=s->native_origin_x||iz!=s->native_origin_z){s->unstable=1;s->valid=0;return;}
 uint32_t verify[256];for(unsigned i=0;i<s->tiles;i++){
  uint64_t offset=(uint64_t)s->tile[i].cell*1024;
  if(offset>UINTPTR_MAX-borrowed->flags||!fpsg_read(read,ctx,borrowed->flags+(uintptr_t)offset,verify,sizeof(verify))||memcmp(verify,s->tile[i].flags,sizeof(verify))){s->unstable=1;s->valid=0;break;}
 }
}
static void fpsg_hex(FPSGWrite write,void*ctx,const char*type,unsigned index,const void*data,size_t size){
 const unsigned char*p=data;const char*hex="0123456789abcdef";char line[512],encoded[257];
 for(size_t at=0;at<size;at+=128){size_t n=size-at;if(n>128)n=128;for(size_t i=0;i<n;i++){encoded[i*2]=hex[p[at+i]>>4];encoded[i*2+1]=hex[p[at+i]&15];}encoded[n*2]=0;
  snprintf(line,sizeof(line),"{\"type\":\"%s\",\"index\":%u,\"offset\":%u,\"hex\":\"%s\"}\n",type,index,(unsigned)at,encoded);write(ctx,line);
 }
}
static void fpsg_report(const FPSGSnapshot*s,FPSGWrite write,void*ctx){
 if(!s->attempted)return;char line[768];
 snprintf(line,sizeof(line),"{\"type\":\"source_graph_begin\",\"schema\":1,\"valid\":%u,\"partial\":%u,\"unstable\":%u,\"tiles\":%u,\"visits\":%u,\"read_failures\":%u,\"limit_reason\":%u,\"graph_bytes\":%u,\"columns\":%u,\"rows\":%u,\"step\":%.9g,\"origin_x\":%.9g,\"origin_z\":%.9g,\"native_origin_x\":%d,\"native_origin_z\":%d,\"atomic_grid_generation_proven\":false}\n",s->valid,s->partial,s->unstable,s->tiles,s->visits,s->read_failures,s->limit_reason,(unsigned)sizeof(s->graph),s->geometry.nx,s->geometry.nz,isfinite(s->geometry.step)?s->geometry.step:0,isfinite(s->geometry.ox)?s->geometry.ox:0,isfinite(s->geometry.oz)?s->geometry.oz:0,s->native_origin_x,s->native_origin_z);write(ctx,line);
 fpsg_hex(write,ctx,"source_graph_bytes",0,&s->graph,sizeof(s->graph));
 for(unsigned i=0;i<s->tiles;i++){snprintf(line,sizeof(line),"{\"type\":\"source_graph_tile\",\"index\":%u,\"cell\":%u}\n",i,s->tile[i].cell);write(ctx,line);fpsg_hex(write,ctx,"source_graph_tile_bytes",i,s->tile[i].flags,sizeof(s->tile[i].flags));}
 write(ctx,"{\"type\":\"source_graph_end\"}\n");
}
#endif
