/* Channel16 evidence independent of the park-start120second window.
   At most128 nearby callbacks examined and16 distinct tile/source/mask states
   retained per world. No mask/source/route writes. */
typedef struct {unsigned tile,cells,blocked,hist[8];uint64_t hash;uint32_t blocked_flags,open_flags;float blocked_x,blocked_z,open_x,open_z;unsigned grid_tag;} FPVehicleCostEvidence;
static SRWLOCK vehicle_cost_evidence_lock=SRWLOCK_INIT;
static FPVehicleCostEvidence vehicle_cost_evidence[16];static unsigned vehicle_cost_evidence_count,vehicle_cost_evidence_reported;
static atomic_uint vehicle_cost_evidence_attempts;
static unsigned vehicle_cost_missing(uint32_t f){return ((f&1)?0:1)|((f&0x1000)?0:2)|((f&0x10000000)?0:4);}
static void vehicle_cost_evidence_reset(void){AcquireSRWLockExclusive(&vehicle_cost_evidence_lock);vehicle_cost_evidence_count=vehicle_cost_evidence_reported=0;atomic_store(&vehicle_cost_evidence_attempts,0);ReleaseSRWLockExclusive(&vehicle_cost_evidence_lock);}
static void vehicle_cost_evidence_report(void){
 FPVehicleCostEvidence rows[16];unsigned count,first;AcquireSRWLockExclusive(&vehicle_cost_evidence_lock);count=vehicle_cost_evidence_count;first=vehicle_cost_evidence_reported;vehicle_cost_evidence_reported=count;memcpy(rows,vehicle_cost_evidence,count*sizeof(*rows));ReleaseSRWLockExclusive(&vehicle_cost_evidence_lock);
 char line[650];for(unsigned i=first;i<count;i++){FPVehicleCostEvidence*v=&rows[i];snprintf(line,sizeof(line),"FP190 VEHICLE_COST grid_tag=%08x tile=%u cells=%u blocked=%u blocked_example=%.3f,%.3f/%08x open_example=%.3f,%.3f/%08x missing0..7=%u,%u,%u,%u,%u,%u,%u,%u hash=%016llx;read-only-profile16\r\n",v->grid_tag,v->tile,v->cells,v->blocked,v->blocked_x,v->blocked_z,v->blocked_flags,v->open_x,v->open_z,v->open_flags,v->hist[0],v->hist[1],v->hist[2],v->hist[3],v->hist[4],v->hist[5],v->hist[6],v->hist[7],(unsigned long long)v->hash);startup_log_line(line);}
}
static void vehicle_cost_capture(void*views,void*owner,const FPSpanSnapshot*sp){
 if(!sp->count||atomic_load(&vehicle_cost_evidence_attempts)>=128||(uintptr_t)views<8)return;
 uint64_t key=read_pointer((char*)views-8,0);if((key>>32)!=16||!readable(owner,0xb8))return;
 FPSurveyGrid g;if(!survey_grid((void*)read_pointer(owner,0xb0),&g))return;unsigned tile=(unsigned)key;if(tile>=(uint64_t)g.nx*g.nz)return;
 float x0=g.ox+(tile%g.nx)*16*g.step,z0=g.oz+(tile/g.nx)*16*g.step;int nearby=0;
 for(unsigned i=0;i<sp->count;i++){const FPSpanBounds*b=&sp->bounds[i];if(b->maxx>=x0&&b->minx<=x0+16*g.step&&b->maxz>=z0&&b->minz<=z0+16*g.step){nearby=1;break;}}
 if(!nearby)return;if(atomic_fetch_add(&vehicle_cost_evidence_attempts,1)>=128)return;
 unsigned char*mask=diagnostic_view(views,0x80,324);size_t base=(size_t)tile*256;
 if(!mask||base>(UINTPTR_MAX-g.flags)/4||!readable((void*)(g.flags+base*4),1024))return;
 uint32_t flags[256];memcpy(flags,(void*)(g.flags+base*4),sizeof(flags));FPVehicleCostEvidence v={0};v.tile=tile;v.grid_tag=fp_grid_tag(read_pointer(owner,0xb0));v.hash=UINT64_C(1469598103934665603);
 for(unsigned row=0;row<16;row++)for(unsigned col=0;col<16;col++){
  float x=x0+(col+.5f)*g.step,z=z0+(row+.5f)*g.step;if(!edge_in_spans(x,z,sp->spans,sp->count))continue;
  uint32_t f=flags[row*16+col];unsigned blocked=mask[(row+1)*18+col+1]!=0;
  v.hash=(v.hash^f)*UINT64_C(1099511628211);v.hash=(v.hash^blocked)*UINT64_C(1099511628211);
  v.cells++;if(blocked){if(!v.blocked){v.blocked_x=x;v.blocked_z=z;v.blocked_flags=f;}v.blocked++;v.hist[vehicle_cost_missing(f)]++;}
  else if(!v.open_flags){v.open_x=x;v.open_z=z;v.open_flags=f;}
 }
 if(!v.cells||!TryAcquireSRWLockExclusive(&vehicle_cost_evidence_lock))return;
 int duplicate=0;for(unsigned i=0;i<vehicle_cost_evidence_count;i++)if(vehicle_cost_evidence[i].tile==tile&&vehicle_cost_evidence[i].hash==v.hash){duplicate=1;break;}
 if(!duplicate&&vehicle_cost_evidence_count<16)vehicle_cost_evidence[vehicle_cost_evidence_count++]=v;
 ReleaseSRWLockExclusive(&vehicle_cost_evidence_lock);
}
