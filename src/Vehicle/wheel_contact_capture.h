/* Bounded wheel-contact evidence. All state is numeric/copies; no game
   pointer retention, physics edit or per-frame file write. FP190 adds at most8
   separate props-only queries per world; their hits are never used for movement. */
typedef struct {unsigned scoped,hit,kind,generation,span;uint32_t mask,effective;
 float origin[3],ray[3],range,normal[3],hit_y,distance,margin;uint32_t surface;FPSpan geometry;} FPWheelContact;
static SRWLOCK wheel_capture_lock=SRWLOCK_INIT;
#include "wheel_prop_probe.h"
static FPWheelContact wheel_contacts[64],wheel_history[16],wheel_failure_history[16];
static unsigned wheel_contact_count,wheel_history_count,wheel_history_next,wheel_failure_count;
static uint64_t wheel_counts[5];static unsigned wheel_seen[WB_MAX_SPANS][5];
static _Atomic unsigned wheel_capture_started,wheel_capture_active;
static HANDLE wheel_capture_timer;
static unsigned wheel_contact_kind(unsigned scoped,unsigned hit,float hit_y,float deck,float margin){
 if(margin<0)return 4;if(!scoped)return 3;if(!hit)return 1;
 return hit_y<deck-.10f?2:0; /* Classification only; never a support threshold. */
}
static VOID CALLBACK wheel_capture_report(PVOID context,BOOLEAN fired){
 (void)context;(void)fired;if(!atomic_exchange(&wheel_capture_active,0))return;
 vehicle_cost_evidence_report();
 wheel_prop_report();
 FPWheelContact rows[80];unsigned count,history_count;uint64_t totals[5];
 AcquireSRWLockExclusive(&wheel_capture_lock);count=wheel_failure_count;history_count=count;
 memcpy(rows,wheel_failure_history,count*sizeof(*rows));
 memcpy(rows+count,wheel_contacts,wheel_contact_count*sizeof(*rows));count+=wheel_contact_count;
 memcpy(totals,wheel_counts,sizeof(totals));ReleaseSRWLockExclusive(&wheel_capture_lock);
 char line[800];snprintf(line,sizeof(line),"FP190 CONTACT totals support=%llu miss=%llu low_hit=%llu unscoped=%llu outside=%llu rows=%u;native-results-unchanged\r\n",
 (unsigned long long)totals[0],(unsigned long long)totals[1],(unsigned long long)totals[2],(unsigned long long)totals[3],(unsigned long long)totals[4],count);startup_log_line(line);
 for(unsigned i=0;i<count;i++){FPWheelContact*v=&rows[i];FPSpan*p=&v->geometry;
 snprintf(line,sizeof(line),"FP190 CONTACT %s kind=%u scoped=%u gen=%u span=%u origin=%.4f,%.4f,%.4f hit=%u hit_y=%.4f distance=%.4f margin=%.4f ray=%.4f,%.4f,%.4f range=%.4f normal=%.4f,%.4f,%.4f surface=%08x mask=%08x effective=%08x A=%.4f,%.4f,%.4f B=%.4f,%.4f,%.4f half=%.3f\r\n",
 i<history_count?"pre-failure":"sample",v->kind,v->scoped,v->generation,v->span,v->origin[0],v->origin[1],v->origin[2],v->hit,v->hit_y,v->distance,v->margin,v->ray[0],v->ray[1],v->ray[2],v->range,v->normal[0],v->normal[1],v->normal[2],v->surface,v->mask,v->effective,p->ax,p->ay,p->az,p->bx,p->by,p->bz,p->half_width);startup_log_line(line);}
}
static void wheel_capture_reset(void){
 vehicle_cost_evidence_report();wheel_capture_report(NULL,FALSE);AcquireSRWLockExclusive(&wheel_capture_lock);wheel_prop_reset();vehicle_cost_evidence_reset();
 wheel_contact_count=wheel_history_count=wheel_history_next=wheel_failure_count=0;
 memset(wheel_counts,0,sizeof(wheel_counts));memset(wheel_seen,0,sizeof(wheel_seen));
 atomic_store(&wheel_capture_started,0);ReleaseSRWLockExclusive(&wheel_capture_lock);
}
static void wheel_capture_note(unsigned scoped,FPVehicleFootprint f,const float*origin,unsigned hit,const float*position,const float*distance,uint32_t mask,uint32_t effective,const float*ray,const float*range,const float*normal,const uint32_t*surface){
 if(!atomic_load(&wheel_capture_started)){
  if(!scoped)return;unsigned expected=0;
  if(atomic_compare_exchange_strong(&wheel_capture_started,&expected,1)){
   atomic_store(&wheel_capture_active,1);
   if(wheel_capture_timer)ChangeTimerQueueTimer(NULL,wheel_capture_timer,120000,0);
   else if(!CreateTimerQueueTimer(&wheel_capture_timer,NULL,wheel_capture_report,NULL,120000,0,WT_EXECUTEONLYONCE))atomic_store(&wheel_capture_active,0);
  }
 }
 if(!atomic_load(&wheel_capture_active)||!origin)return;
 if(!scoped){if(!vehicle_footprint(origin[0],origin[2],&f)||fabsf(origin[1]-f.deck)>30)return;}
 const FPSpanSnapshot*s=cached_spans();if(f.span>=s->count)return;
 FPWheelContact v={0};v.scoped=scoped;v.hit=hit;v.generation=s->generation;v.span=f.span;v.mask=mask;v.effective=effective;
 memcpy(v.origin,origin,12);if(ray)memcpy(v.ray,ray,12);if(range)v.range=*range;if(hit&&normal)memcpy(v.normal,normal,12);if(hit&&surface)v.surface=*surface;v.geometry=s->spans[f.span];v.margin=f.margin;
 v.hit_y=hit&&position?position[1]:0;v.distance=hit&&distance?*distance:0;
 v.kind=wheel_contact_kind(scoped,hit,v.hit_y,f.deck,f.margin);
 if(!TryAcquireSRWLockExclusive(&wheel_capture_lock))return;
 wheel_counts[v.kind]++;
 if(v.kind!=0&&v.kind!=4&&!wheel_failure_count){
  wheel_failure_count=wheel_history_count;
  for(unsigned j=0;j<wheel_history_count;j++)wheel_failure_history[j]=wheel_history[(wheel_history_next+16-wheel_history_count+j)&15];
 }
 if(wheel_contact_count<64&&wheel_seen[v.span][v.kind]++<2)wheel_contacts[wheel_contact_count++]=v;
 wheel_history[wheel_history_next++&15]=v;if(wheel_history_count<16)wheel_history_count++;
 ReleaseSRWLockExclusive(&wheel_capture_lock);
}
