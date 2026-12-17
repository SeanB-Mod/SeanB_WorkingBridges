/* Bounded read-only channel16 observation. No routing writes. */
#define FP_RANGER_SNAPSHOTS 64u
#define FP_RANGER_INTERVAL 2000u
#define FP_RANGER_LIFETIME 900000u
static _Thread_local uint64_t ranger_callback_key=UINT64_MAX;
static SRWLOCK ranger_lock=SRWLOCK_INIT;
static unsigned ranger_missing_class(uint32_t flags){return (!(flags&1u))|((!(flags&0x1000u))<<1)|((!(flags&0x10000000u))<<2);}
static unsigned ranger_snapshots,ranger_started,ranger_failures,ranger_lines;
static _Atomic unsigned ranger_queries;
static DWORD ranger_begin,ranger_last;
static int ranger_readable(const void *pointer,size_t bytes);
static volatile LONG ranger_callback_notes,ranger_publication_notes;
static uint32_t ranger_profiles[16];static unsigned ranger_profile_count;
static void ranger_note_callback(void *views,unsigned count){
 if(InterlockedCompareExchange(&ranger_callback_notes,0,0)>=8)return;
 LONG slot=InterlockedIncrement(&ranger_callback_notes);if(slot>8)return;
 char line[240];uint64_t key=UINT64_MAX;int valid=(uintptr_t)views>=8&&ranger_readable((char*)views-8,8);
 if(valid)key=read_pointer((char*)views-8,0);
 snprintf(line,sizeof(line),"FP123 CALLBACK sample=%ld spans=%u key_valid=%d raw_key=%016llx profile=%u tile=%u\r\n",slot,count,valid,(unsigned long long)key,(unsigned)(key>>32),(unsigned)key);startup_log_line(line);
}
static void ranger_note_publication(unsigned count,unsigned previous){
 if(count==previous&&count)return;
 if(InterlockedCompareExchange(&ranger_publication_notes,0,0)>=8)return;
 LONG slot=InterlockedIncrement(&ranger_publication_notes);if(slot>8)return;
 char line[160];snprintf(line,sizeof(line),"FP123 SPANS publication=%ld previous=%u current=%u\r\n",slot,previous,count);startup_log_line(line);
}
static int ranger_readable(const void *pointer,size_t bytes){
 uintptr_t p=(uintptr_t)pointer;if(p<65536||!bytes||bytes>UINTPTR_MAX-p)return 0;
 uintptr_t end=p+bytes;
 while(p<end){MEMORY_BASIC_INFORMATION m;ranger_queries++;
  if(!VirtualQuery((void*)p,&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS))||
   !(m.Protect&(PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return 0;
  uintptr_t next=(uintptr_t)m.BaseAddress+m.RegionSize;if(next<=p)return 0;p=next;
 }return 1;
}
static int ranger_copy_view(void *views,size_t offset,void *out,size_t bytes){
 uintptr_t handle=read_pointer(views,offset),start=read_pointer(views,offset+8);
 if(!ranger_readable((void*)handle,8))return 0;uintptr_t data=read_pointer((void*)handle,0);
 size_t unit=offset==0x80?1:4;if(start>(UINTPTR_MAX-data)/unit)return 0;uintptr_t address=data+start*unit;
 if(!ranger_readable((void*)address,bytes))return 0;memcpy(out,(void*)address,bytes);return 1;
}
static void ranger_observe(uint64_t key,void *views,void *owner,const FPSpan *local,unsigned count){
 if(!TryAcquireSRWLockExclusive(&ranger_lock))return;
 DWORD now=GetTickCount();
 if(ranger_snapshots>=FP_RANGER_SNAPSHOTS)goto finish;
 if(!ranger_started){ranger_started=1;ranger_begin=now;startup_log_line("FP123 RANGER: cost callback observed;profiles are raw keys,not assumed obstruction enum IDs;read-only;64 snapshots max;2-second global sampling;5-minute window\r\n");ranger_lines++;}
 if((DWORD)(now-ranger_begin)>FP_RANGER_LIFETIME)goto finish;
 unsigned profile=(unsigned)(key>>32),seen=0;
 for(unsigned i=0;i<ranger_profile_count;i++)if(ranger_profiles[i]==profile){seen=1;break;}
 if(!seen&&ranger_profile_count<16){ranger_profiles[ranger_profile_count++]=profile;char line[200];snprintf(line,sizeof(line),"FP123 PROFILE raw_id=%u spans=%u example_tile=%u\r\n",profile,count,(unsigned)key);startup_log_line(line);ranger_lines++;}
 if(!count)goto finish;
 if(ranger_last&&(DWORD)(now-ranger_last)<FP_RANGER_INTERVAL)goto finish;
 /* Throttle rejected candidates too;never repeat unsafe reads at callback rate. */
 ranger_last=now;
 if(!ranger_readable(owner,0xb8)||!ranger_readable(views,0x90))goto reject;
 void *grid=(void*)read_pointer(owner,0xb0);if(!ranger_readable(grid,0x4a8))goto reject;
 unsigned nx=read_u32(grid,0x2fc),nz=read_u32(grid,0x300),tile=(unsigned)key;
 float step=read_float(grid,0x2ec),ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
 if(!nx||!nz||nx>4096||nz>4096||tile>=(uint64_t)nx*nz||!isfinite(step)||step<.1f||step>16||!isfinite(ox)||!isfinite(oz))goto reject;
 float x0=ox+(tile%nx)*16*step,z0=oz+(tile/nx)*16*step;int nearby=0;
 for(unsigned i=0;i<count;i++)if(fmaxf(local[i].ax,local[i].bx)+local[i].half_width>=x0-step&&fminf(local[i].ax,local[i].bx)-local[i].half_width<=x0+17*step&&fmaxf(local[i].az,local[i].bz)+local[i].half_width>=z0-step&&fminf(local[i].az,local[i].bz)-local[i].half_width<=z0+17*step){nearby=1;break;}
 if(!nearby)goto finish;
 ranger_snapshots++;unsigned char mask[324];float speed[4][306],cost[4][306];
 if(!ranger_copy_view(views,0x80,mask,sizeof(mask)))goto reject;
 const unsigned so[4]={0,0x10,0x40,0x50},co[4]={0x20,0x30,0x60,0x70};const float *sp[4],*cp[4];
 for(unsigned i=0;i<4;i++){if(!ranger_copy_view(views,so[i],speed[i],sizeof(speed[i]))||!ranger_copy_view(views,co[i],cost[i],sizeof(cost[i])))goto reject;sp[i]=speed[i];cp[i]=cost[i];}
 FPEdgeStats stats=collect_edge_stats(x0,z0,step,mask,sp,cp,local,count);
 uintptr_t flags=read_pointer(grid,0x4a0);if(!flags)goto reject;
 unsigned histogram[2][8]={{0}};unsigned cells=0,blocked=0,examples=0;uint32_t flag_or=0,flag_and=UINT32_MAX;char detail[650]={0};size_t used=0;
 /* Read only this tile's bridge cells. Exclude border source flags to avoid stale adjacent-tile assumptions. */
 size_t base=((size_t)(tile/nx)*nx+(tile%nx))*256;
 if(base>(UINTPTR_MAX-flags)/4)goto reject;const uint32_t *source=(const uint32_t*)(flags+base*4);
 if(!ranger_readable(source,1024))goto reject;uint32_t source_copy[256];memcpy(source_copy,source,1024);
 for(unsigned row=0;row<16;row++)for(unsigned col=0;col<16;col++){
  float x=x0+(col+.5f)*step,z=z0+(row+.5f)*step;if(!edge_in_spans(x,z,local,count))continue;
  unsigned mi=(row+1)*18+col+1;uint32_t f=source_copy[row*16+col];cells++;blocked+=mask[mi]!=0;histogram[mask[mi]!=0][ranger_missing_class(f)]++;flag_or|=f;flag_and&=f;
  if(examples<8&&used<sizeof(detail)-80){int written=snprintf(detail+used,sizeof(detail)-used," [%.1f,%.1f:%08x/m%u]",x,z,f,mask[mi]);if(written>0&&(size_t)written<sizeof(detail)-used)used+=(size_t)written;examples++;}
 }
 {char line[1400];snprintf(line,sizeof(line),"FP123 RANGER tick=%lu snapshot=%u profile=%u tile=%u origin=%.2f,%.2f step=%.3f cells=%u blocked=%u flags_or=%08x flags_and=%08x edges=%u masked=%u unusable=%u zero_speed=%u bad_cost=%u speed=%.6g..%.6g cost=%.6g..%.6g%s\r\n",(unsigned long)now,ranger_snapshots,profile,tile,x0,z0,step,cells,blocked,flag_or,cells?flag_and:0,stats.edges,stats.masked,stats.unusable,stats.zero_speed,stats.bad_cost,stats.min_speed,stats.max_speed,stats.min_cost,stats.max_cost,detail);startup_log_line(line);ranger_lines++;}
 {char line[600];size_t pos=(size_t)snprintf(line,sizeof(line),"FP123 ELIGIBILITY snapshot=%u profile=%u tile=%u required=10001001 missing_class=bit0,bit12,bit28",ranger_snapshots,profile,tile);
 for(unsigned blocked_class=0;blocked_class<2;blocked_class++)for(unsigned m=0;m<8;m++){int w=snprintf(line+pos,sizeof(line)-pos," %c%u=%u",blocked_class?'B':'U',m,histogram[blocked_class][m]);if(w>0&&(size_t)w<sizeof(line)-pos)pos+=(size_t)w;}
 if(pos+3<sizeof(line)){memcpy(line+pos,"\r\n",3);startup_log_line(line);} }
 goto finish;
reject:
 if(ranger_failures++==0){startup_log_line("FP123 RANGER: diagnostic layout/readability rejected;no routing data changed\r\n");ranger_lines++;}
finish:ReleaseSRWLockExclusive(&ranger_lock);
}

/* Called only after existing once/second live grid validation. No saved pointer. */
static SRWLOCK ranger_grid_lock=SRWLOCK_INIT;
static unsigned ranger_grid_reports,ranger_grid_ticks;
static uint64_t ranger_grid_last;
static void ranger_grid_update(void *grid){
 if(!TryAcquireSRWLockExclusive(&ranger_grid_lock))return;
 if(ranger_grid_reports>=32||ranger_grid_ticks>=900)goto done;
 ranger_grid_ticks++;
 FPSurveyGrid g;if(!survey_grid(grid,&g))goto done;
 const FPSpanSnapshot *sp=cached_spans();if(!sp->count)goto done;
 unsigned hist[8]={0},cells=0,tiles=0;uint64_t hash=14695981039346656037ull;
 struct {float x,z,t,side;uint32_t flags;unsigned tile,col,row;} blocked[64];unsigned blocked_count=0;
 unsigned char inside_map[16][32]={{0}},eligible_map[16][32]={{0}};unsigned used[16];
 for(unsigned i=0;i<sp->count;i++){
  const FPSpan *b=&sp->spans[i];float radius=b->half_width+FP_GUEST_EDGE_ALLOWANCE;
  int x0=(int)floorf((fminf(b->ax,b->bx)-radius-g.ox)/(16*g.step)),x1=(int)floorf((fmaxf(b->ax,b->bx)+radius-g.ox)/(16*g.step));
  int z0=(int)floorf((fminf(b->az,b->bz)-radius-g.oz)/(16*g.step)),z1=(int)floorf((fmaxf(b->az,b->bz)+radius-g.oz)/(16*g.step));
  if(x0<0||z0<0||x1>=(int)g.nx||z1>=(int)g.nz||(uint64_t)(x1-x0+1)*(z1-z0+1)>16)goto done;
  for(int z=z0;z<=z1;z++)for(int x=x0;x<=x1;x++){
   unsigned tile=(unsigned)z*g.nx+(unsigned)x,seen=0;for(unsigned k=0;k<tiles;k++)if(used[k]==tile)seen=1;if(seen)continue;
   if(tiles==16)goto done;used[tiles++]=tile;
   if((size_t)tile>(UINTPTR_MAX-g.flags)/1024)goto done;
   const uint32_t *src=(const uint32_t*)(g.flags+(size_t)tile*1024);if(!ranger_readable(src,1024))goto done;
   uint32_t data[256];memcpy(data,src,sizeof(data));
   for(unsigned row=0;row<16;row++)for(unsigned col=0;col<16;col++){
    float wx=g.ox+(x*16+col+.5f)*g.step,wz=g.oz+(z*16+row+.5f)*g.step;
    if(!edge_in_spans(wx,wz,sp->spans,sp->count))continue;
    uint32_t f=data[row*16+col];cells++;hist[ranger_missing_class(f)]++;hash=(hash^f)*1099511628211ull;
    unsigned bit=row*16+col;inside_map[tiles-1][bit/8]|=(unsigned char)(1u<<(bit%8));
    if(!ranger_missing_class(f))eligible_map[tiles-1][bit/8]|=(unsigned char)(1u<<(bit%8));
    else if(blocked_count<64){
     float best=1e30f,along=0,side=0;
     for(unsigned q=0;q<sp->count;q++){const FPSpan *b=&sp->spans[q];float dx=b->bx-b->ax,dz=b->bz-b->az,len2=dx*dx+dz*dz;if(len2<.01f)continue;float t=((wx-b->ax)*dx+(wz-b->az)*dz)/len2;float v=((wx-b->ax)*dz-(wz-b->az)*dx)/sqrtf(len2);if(fabsf(v)<best){best=fabsf(v);along=t;side=v;}}
     blocked[blocked_count].x=wx;blocked[blocked_count].z=wz;blocked[blocked_count].t=along;blocked[blocked_count].side=side;blocked[blocked_count].flags=f;blocked[blocked_count].tile=tile;blocked[blocked_count].row=row;blocked[blocked_count].col=col;blocked_count++;
    }

   }
  }
 }
 if(!cells||hash==ranger_grid_last)goto done;
 ranger_grid_last=hash;ranger_grid_reports++;
 {char line[400];snprintf(line,sizeof(line),"FP127 GRID_UPDATE shot=%u spans=%u tiles=%u cells=%u missing0=%u missing1=%u missing2=%u missing3=%u missing4=%u missing5=%u missing6=%u missing7=%u hash=%016llx;required=10001001;read-only\r\n",ranger_grid_reports,sp->count,tiles,cells,hist[0],hist[1],hist[2],hist[3],hist[4],hist[5],hist[6],hist[7],(unsigned long long)hash);startup_log_line(line);}
 for(unsigned q=0;q<tiles;q++){char in[65],ok[65],line[260];for(unsigned k=0;k<32;k++){snprintf(in+k*2,3,"%02x",inside_map[q][k]);snprintf(ok+k*2,3,"%02x",eligible_map[q][k]);}snprintf(line,sizeof(line),"FP129 MAP shot=%u tile=%u inside=%s eligible=%s;row-major256bits;lowbit-first\r\n",ranger_grid_reports,used[q],in,ok);startup_log_line(line);}
 for(unsigned q=0;q<blocked_count;q++){char line[260];snprintf(line,sizeof(line),"FP129 BLOCK shot=%u tile=%u col=%u row=%u x=%.3f z=%.3f along=%.5f side=%.3f flags=%08x\r\n",ranger_grid_reports,blocked[q].tile,blocked[q].col,blocked[q].row,blocked[q].x,blocked[q].z,blocked[q].t,blocked[q].side,blocked[q].flags);startup_log_line(line);}
 done:ReleaseSRWLockExclusive(&ranger_grid_lock);
}
