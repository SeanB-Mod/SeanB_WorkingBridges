/* Explicitly armed, single actor, one anchor attempt. No automatic arming.
   Mutable payload is owned only in CONFIG, WRITING or READING state. */
#include <stdatomic.h>
#include "anchor_observer.h"
#include "source_graph_snapshot.h"
enum {FPAD_IDLE,FPAD_CONFIG,FPAD_ARMED,FPAD_WRITING,FPAD_COMPLETE,FPAD_READING};
enum {FPAD_NONFINITE=1,FPAD_START_FAILED,FPAD_GOAL_FAILED,FPAD_BOTH_PASSED};
typedef struct {unsigned epoch,revision,world,surface,grid_tag,expected_grid_tag,trigger,prior_valid,prior_failed,prior_checks;float native_endpoint[3];unsigned native_future,native_past;float native_pose[3],body[3],pose_gap;uint64_t manual_generation;unsigned origin_mode;uint64_t origin_generation;} FPADMeta;
#define FPAD_PLAN_CAP 128u
typedef struct {unsigned reason,step;float length,x,z,height,previous,limit;} FPADLink;
typedef struct {float x,z;unsigned valid,flags,phase,allowed;} FPADSourceQuery;
#define FPAD_SOURCE_CAP 128u
typedef struct {
 FPADSourceQuery source_trace[FPAD_SOURCE_CAP];unsigned source_stored,source_dropped;
 FPADLink link[2];
 unsigned outcome,detail,planned,count,bridges,edges,samples,work_rows,work_exhausted,floors_ready,segments,trace_count,point_count;
 unsigned trace[FPAD_PLAN_CAP];FPVPPoint point[FPAD_PLAN_CAP];
 unsigned source_queries,source_denied,first_denied_valid,first_denied_phase,first_denied_flags,source_failure_seen;
 float first_denied_x,first_denied_z;
 float connector[4][3];unsigned start_deck,goal_deck,entry_checked,entry_ok,exit_checked,exit_ok;
} FPADRebuild;
enum {FPAD_OUT_ANCHORS=0,FPAD_OUT_WORKSPACE,FPAD_OUT_PLAN,FPAD_OUT_NO_BRIDGE,FPAD_OUT_GEOMETRY,FPAD_OUT_PUBLICATION,FPAD_OUT_CACHE,FPAD_OUT_COMMITTED};
typedef struct {uint64_t uid;FPADMeta meta;unsigned stage;float request_start[3],request_goal[3];FPAnchorDiag start,goal;FPADRebuild rebuild;FPSGSnapshot source_snapshot;} FPADRecord;
static _Atomic unsigned fpad_state;
static _Atomic uint64_t fpad_target;
static FPADRecord fpad_record;
static int fpad_arm(uint64_t uid){
 if(!uid)return 0;
 unsigned state=atomic_load_explicit(&fpad_state,memory_order_acquire);
 if(state!=FPAD_IDLE&&state!=FPAD_COMPLETE)return 0;
 if(!atomic_compare_exchange_strong_explicit(&fpad_state,&state,FPAD_CONFIG,memory_order_acq_rel,memory_order_relaxed))return 0;
 memset(&fpad_record,0,sizeof(fpad_record));
 atomic_store_explicit(&fpad_target,uid,memory_order_relaxed);
 atomic_store_explicit(&fpad_state,FPAD_ARMED,memory_order_release);return 1;
}
static int fpad_cancel(void){
 unsigned state=FPAD_ARMED;
 return atomic_compare_exchange_strong_explicit(&fpad_state,&state,FPAD_IDLE,memory_order_acq_rel,memory_order_relaxed);
}
static FPADRecord*fpad_claim(uint64_t uid,FPADMeta meta){
 if(atomic_load_explicit(&fpad_state,memory_order_acquire)!=FPAD_ARMED||atomic_load_explicit(&fpad_target,memory_order_relaxed)!=uid)return NULL;
 unsigned state=FPAD_ARMED;
 if(!atomic_compare_exchange_strong_explicit(&fpad_state,&state,FPAD_WRITING,memory_order_acq_rel,memory_order_relaxed))return NULL;
 /* Recheck after ownership to handle cancel/rearm between the first check and CAS. */
 if(atomic_load_explicit(&fpad_target,memory_order_relaxed)!=uid){atomic_store_explicit(&fpad_state,FPAD_ARMED,memory_order_release);return NULL;}
 fpad_record.uid=uid;fpad_record.meta=meta;return &fpad_record;
}
static int fpad_anchors_begin(const FPBankGraph*g,const float*start,const float*goal,FPVPHeight height,void*ctx,FPVPAnchor*a,FPVPAnchor*b,uint64_t uid,FPADMeta meta,FPADRecord**continuation){
 if(continuation)*continuation=NULL;
 FPADRecord*r=fpad_claim(uid,meta);int ok=0;unsigned stage;
 if(r)for(unsigned i=0;i<3;i++){r->request_start[i]=start[i];r->request_goal[i]=goal[i];}
 if(!isfinite(goal[1]))stage=FPAD_NONFINITE;
 else if(!(r?vp_anchor_observed(g,start,3.f,height,ctx,a,&r->start):vp_anchor(g,start,3.f,height,ctx,a)))stage=FPAD_START_FAILED;
 else if(!(r?vp_goal_anchor_observed(g,goal,height,ctx,b,&r->goal):vp_goal_anchor(g,goal,height,ctx,b)))stage=FPAD_GOAL_FAILED;
 else {stage=FPAD_BOTH_PASSED;ok=1;}
 if(r){r->stage=stage;if(ok&&continuation)*continuation=r;else atomic_store_explicit(&fpad_state,FPAD_COMPLETE,memory_order_release);}return ok;
}
static __attribute__((unused)) int fpad_anchors(const FPBankGraph*g,const float*s,const float*t,FPVPHeight h,void*ctx,FPVPAnchor*a,FPVPAnchor*b,uint64_t uid,FPADMeta meta){return fpad_anchors_begin(g,s,t,h,ctx,a,b,uid,meta,NULL);}
static void fpad_finish(FPADRecord*r,unsigned outcome,unsigned detail){
 if(r){r->rebuild.outcome=outcome;r->rebuild.detail=detail;atomic_store_explicit(&fpad_state,FPAD_COMPLETE,memory_order_release);}
}
static void fpad_plan(FPADRecord*r,const FPVPPlan*p,const FPVPWorkspace*w,int planned,unsigned floors_ready){
 if(!r)return;FPADRebuild*d=&r->rebuild;d->planned=planned;d->count=p->count;d->bridges=p->bridges;d->edges=p->edges;d->samples=p->samples;d->work_rows=w->rows;d->work_exhausted=w->exhausted;d->floors_ready=floors_ready;
 if(!planned){d->count=d->bridges=d->edges=d->samples=d->trace_count=d->point_count=0;if(!d->source_queries)d->work_rows=d->work_exhausted=0;return;}
 d->trace_count=p->edges<FPAD_PLAN_CAP?p->edges:FPAD_PLAN_CAP;d->point_count=p->count<FPAD_PLAN_CAP?p->count:FPAD_PLAN_CAP;
 for(unsigned i=0;i<d->trace_count;i++)d->trace[i]=p->trace[i];for(unsigned i=0;i<d->point_count;i++)d->point[i]=p->point[i];
}
/* Only the explicitly invoked report command calls these formatting helpers.
   No reader touches the payload without owning READING. */
typedef void (*FPADWrite)(void*,const char*);
static const char*fpad_number(float value,char out[32]){
 if(isfinite(value))snprintf(out,32,"%.9g",value);else strcpy(out,"null");return out;
}
static void fpad_report_anchor(FPADWrite write,void*ctx,const char*role,const FPAnchorDiag*d){
 char line[512],a[32],b[32],c[32],v[32];
 snprintf(line,sizeof(line),"{\"type\":\"anchor\",\"role\":\"%s\",\"count\":%u,\"dropped\":%u,\"found\":%u,\"ambiguous\":%u,\"accepted\":%d,\"point\":[%s,%s,%s],\"band\":%s,\"selected_edge\":%u}\n",role,d->count,d->dropped,d->found,d->ambiguous,d->accepted,fpad_number(d->point[0],a),fpad_number(d->point[1],b),fpad_number(d->point[2],c),fpad_number(d->band,v),d->selected.edge);write(ctx,line);
 snprintf(line,sizeof(line),"{\"type\":\"anchor_policy\",\"role\":\"%s\",\"bank_upper\":%.9g,\"bank_lower\":%.9g,\"deck_lower\":-0.25,\"deck_upper\":%.9g}\n",role,d->bank_band,d->bank_lower,d->band);write(ctx,line);
 for(unsigned i=0;i<d->count;i++){
  const FPAnchorDiagCandidate*q=&d->candidate[i];char at[32],total[32],lateral[32];
  snprintf(line,sizeof(line),"{\"type\":\"candidate\",\"role\":\"%s\",\"edge\":%u,\"bridge\":%d,\"projection\":[%s,%s,%s],\"at\":%s,\"total\":%s,\"lateral\":%s}\n",role,q->edge,q->bridge,fpad_number(q->x,a),fpad_number(q->y,b),fpad_number(q->z,c),fpad_number(q->at,at),fpad_number(q->total,total),fpad_number(q->lateral,lateral));write(ctx,line);
 }
}
static int fpad_report(FPADWrite write,void*ctx){
 unsigned state=FPAD_COMPLETE;
 if(!atomic_compare_exchange_strong_explicit(&fpad_state,&state,FPAD_READING,memory_order_acq_rel,memory_order_relaxed)){
  char line[128];snprintf(line,sizeof(line),"{\"type\":\"status\",\"state\":%u,\"captured\":false}\n",state);write(ctx,line);return 0;
 }
 const FPADRecord*r=&fpad_record;char line[512];
 snprintf(line,sizeof(line),"{\"type\":\"capture\",\"uid\":\"%llu\",\"stage\":%u,\"epoch\":%u,\"revision\":%u,\"world\":%u,\"surface\":%u,\"grid_tag\":%u,\"expected_grid_tag\":%u,\"destination_state_validated\":2}\n",(unsigned long long)r->uid,r->stage,r->meta.epoch,r->meta.revision,r->meta.world,r->meta.surface,r->meta.grid_tag,r->meta.expected_grid_tag);write(ctx,line);
 char ne0[32],ne1[32],ne2[32];snprintf(line,sizeof(line),"{\"type\":\"rebuild_trigger\",\"reason\":%u,\"prior_valid\":%u,\"prior_failed\":%u,\"prior_checks\":%u,\"native_endpoint\":[%s,%s,%s],\"native_future\":%u,\"native_past\":%u}\n",r->meta.trigger,r->meta.prior_valid,r->meta.prior_failed,r->meta.prior_checks,fpad_number(r->meta.native_endpoint[0],ne0),fpad_number(r->meta.native_endpoint[1],ne1),fpad_number(r->meta.native_endpoint[2],ne2),r->meta.native_future,r->meta.native_past);write(ctx,line);
 char p0[32],p1[32],p2[32],b0[32],b1[32],b2[32],gap[32];snprintf(line,sizeof(line),"{\"type\":\"pose_pair\",\"native_curve\":[%s,%s,%s],\"physical_body\":[%s,%s,%s],\"horizontal_gap\":%s,\"manual_generation\":\"%llu\",\"plan_origin\":\"%s\",\"origin_generation\":\"%llu\"}\n",fpad_number(r->meta.native_pose[0],p0),fpad_number(r->meta.native_pose[1],p1),fpad_number(r->meta.native_pose[2],p2),fpad_number(r->meta.body[0],b0),fpad_number(r->meta.body[1],b1),fpad_number(r->meta.body[2],b2),fpad_number(r->meta.pose_gap,gap),(unsigned long long)r->meta.manual_generation,r->meta.origin_mode?"physical_handoff":"native_lookahead",(unsigned long long)r->meta.origin_generation);write(ctx,line);
 char sx[32],sy[32],sz[32],gx[32],gy[32],gz[32];
 snprintf(line,sizeof(line),"{\"type\":\"request\",\"start\":[%s,%s,%s],\"goal\":[%s,%s,%s]}\n",fpad_number(r->request_start[0],sx),fpad_number(r->request_start[1],sy),fpad_number(r->request_start[2],sz),fpad_number(r->request_goal[0],gx),fpad_number(r->request_goal[1],gy),fpad_number(r->request_goal[2],gz));write(ctx,line);
 if(r->stage!=FPAD_NONFINITE)fpad_report_anchor(write,ctx,"start",&r->start);
 if(r->stage==FPAD_GOAL_FAILED||r->stage==FPAD_BOTH_PASSED)fpad_report_anchor(write,ctx,"goal",&r->goal);
 const FPADRebuild*d=&r->rebuild;
 snprintf(line,sizeof(line),"{\"type\":\"rebuild\",\"outcome\":%u,\"detail\":%u,\"planned\":%u,\"points\":%u,\"bridges\":%u,\"edges\":%u,\"samples\":%u,\"work_rows\":%u,\"work_exhausted\":%u,\"floors_ready\":%u,\"segments\":%u,\"trace_stored\":%u,\"points_stored\":%u}\n",d->outcome,d->detail,d->planned,d->count,d->bridges,d->edges,d->samples,d->work_rows,d->work_exhausted,d->floors_ready,d->segments,d->trace_count,d->point_count);write(ctx,line);
 char dx[32],dz[32];snprintf(line,sizeof(line),"{\"type\":\"source_checks\",\"queries\":%u,\"denied\":%u,\"first_failure_seen\":%u,\"first_flags_valid\":%u,\"first_phase\":%u,\"first_flags\":%u,\"first_xz\":[%s,%s]}\n",d->source_queries,d->source_denied,d->source_failure_seen,d->first_denied_valid,d->first_denied_phase,d->first_denied_flags,fpad_number(d->first_denied_x,dx),fpad_number(d->first_denied_z,dz));write(ctx,line);
 for(unsigned i=0;i<d->trace_count;i++){snprintf(line,sizeof(line),"{\"type\":\"route_edge\",\"index\":%u,\"edge\":%u}\n",i,d->trace[i]);write(ctx,line);}
 for(unsigned i=0;i<d->point_count;i++){const FPVPPoint*q=&d->point[i];char x[32],y[32],z[32];snprintf(line,sizeof(line),"{\"type\":\"route_point\",\"index\":%u,\"xyz\":[%s,%s,%s],\"bridge\":%u}\n",i,fpad_number(q->x,x),fpad_number(q->y,y),fpad_number(q->z,z),q->bridge);write(ctx,line);}
 snprintf(line,sizeof(line),"{\"type\":\"connectors\",\"start_deck\":%u,\"goal_deck\":%u,\"entry_checked\":%u,\"entry_ok\":%u,\"exit_checked\":%u,\"exit_ok\":%u}\n",d->start_deck,d->goal_deck,d->entry_checked,d->entry_ok,d->exit_checked,d->exit_ok);write(ctx,line);
 for(unsigned i=0;i<4;i++){char x[32],y[32],z[32];snprintf(line,sizeof(line),"{\"type\":\"connector_point\",\"index\":%u,\"xyz\":[%s,%s,%s]}\n",i,fpad_number(d->connector[i][0],x),fpad_number(d->connector[i][1],y),fpad_number(d->connector[i][2],z));write(ctx,line);}
 for(unsigned i=0;i<2;i++){const FPADLink*l=&d->link[i];char a[32],b[32],c[32],h[32],p[32],v[32];snprintf(line,sizeof(line),"{\"type\":\"link_check\",\"index\":%u,\"reason\":%u,\"step\":%u,\"length\":%s,\"xz\":[%s,%s],\"height\":%s,\"previous\":%s,\"limit\":%s}\n",i,l->reason,l->step,fpad_number(l->length,a),fpad_number(l->x,b),fpad_number(l->z,c),fpad_number(l->height,h),fpad_number(l->previous,p),fpad_number(l->limit,v));write(ctx,line);}

 snprintf(line,sizeof(line),"{\"type\":\"source_trace_summary\",\"stored\":%u,\"dropped\":%u}\n",d->source_stored,d->source_dropped);write(ctx,line);
 for(unsigned i=0;i<d->source_stored;i++){const FPADSourceQuery*q=&d->source_trace[i];char x[32],z[32];snprintf(line,sizeof(line),"{\"type\":\"source_trace\",\"index\":%u,\"xz\":[%s,%s],\"valid\":%u,\"flags\":%u,\"phase\":%u,\"allowed\":%u}\n",i,fpad_number(q->x,x),fpad_number(q->z,z),q->valid,q->flags,q->phase,q->allowed);write(ctx,line);}
 fpsg_report(&r->source_snapshot,write,ctx);
 write(ctx,"{\"type\":\"end\"}\n");atomic_store_explicit(&fpad_state,FPAD_COMPLETE,memory_order_release);return 1;
}
