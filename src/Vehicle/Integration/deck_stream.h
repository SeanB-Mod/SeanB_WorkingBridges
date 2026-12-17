/* Emit authorised points through the native input API. Keep stream storage
   stable because it is embedded in each vehicle session. */
#ifndef FP_DECK_STREAM_H
#define FP_DECK_STREAM_H
#include "deck_feed.h"
#include "vehicle_bridge_flow.h"
#define FPDS_POINTS 701u
#define FPDS_BUDGET 12u
#define FPDS_LOOKAHEAD 24.0
typedef struct {
 FPDRequest request;float point[FPDS_POINTS][4];double progress[FPDS_POINTS];
 FPNativePose32 end;unsigned count,next,sent,oriented,valid,opened,finished,lane,collect_failed;
 double length,ux,uz,authority,observed_progress;uint64_t command;
 FPDAPI collecting_api;
} FPDStream;
static int fpds_emit(FPDStream*s,FPDAPI api,double authority,double body_progress){
 if(!s||!s->valid||!s->opened||!isfinite(authority)||!isfinite(body_progress)||!api.current(api.context,s->request.identity,s->command))return 0;
 if(s->finished)return 1;s->observed_progress=body_progress;s->authority=authority;
 double through=fmin(authority,body_progress+FPDS_LOOKAHEAD);unsigned budget=FPDS_BUDGET;
 while(budget&&s->next<s->count&&s->progress[s->next]<=through+.001){
  unsigned i=s->next;uint64_t token=(uint64_t)s->sent+1;if(!api.current(api.context,s->request.identity,s->command))return 0;
  int accepted;
  if(i+1==s->count&&s->oriented)accepted=api.terminal(api.context,&s->end,token);
  else accepted=api.point(api.context,s->point[i],token);
  if(!accepted){api.abort(api.context);s->valid=0;return 0;}s->next++;s->sent++;budget--;
 }
 s->finished=s->next==s->count;return 1;
}
static int fpds_position(const FPDStream*s,const double body[3],double*progress,double*distance){
 if(!s||!s->valid||!body||!progress||!distance)return 0;
 for(unsigned k=0;k<3;k++)if(!isfinite(body[k]))return 0;
 double best=INFINITY,along=0,sy=0;double prior[3]={s->request.a.x,s->request.a.y,s->request.a.z},start=0;
 for(unsigned i=0;i<s->count;i++){
  double dx=s->point[i][0]-prior[0],dz=s->point[i][2]-prior[2],l=dx*dx+dz*dz;
  if(l>.000001){double t=fmin(1,fmax(0,((body[0]-prior[0])*dx+(body[2]-prior[2])*dz)/l));double x=prior[0]+t*dx,z=prior[2]+t*dz,d=hypot(body[0]-x,body[2]-z);
   if(d<best){best=d;along=start+t*(s->progress[i]-start);sy=prior[1]+t*(s->point[i][1]-prior[1]);}}
  for(unsigned k=0;k<3;k++)prior[k]=s->point[i][k];start=s->progress[i];
 }
 double usable=s->lane?.5:s->request.half_width-s->request.radius-s->request.margin+.25;
 if(!isfinite(best)||best>usable||body[1]<sy-.5||body[1]>sy+3.5)return 0;*progress=along;*distance=best;return 1;
}
#endif
