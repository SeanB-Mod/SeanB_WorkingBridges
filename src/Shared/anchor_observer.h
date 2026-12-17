/* Offline review candidate. No game integration or runtime ownership implied.
   Caller owns trace storage exclusively. Null trace preserves normal operation.
   Requires FPBankGraph/FPVPAnchor/FPVPHeight and original math helpers. */
#define FP_ANCHOR_DIAG_CAP 256u
typedef struct {unsigned edge;int bridge;float x,z,y,at,total,lateral;} FPAnchorDiagCandidate;
typedef struct {
 unsigned count,dropped,found,ambiguous;int accepted;float point[3],band,bank_band,bank_lower;
 FPVPAnchor selected;FPAnchorDiagCandidate candidate[FP_ANCHOR_DIAG_CAP];
} FPAnchorDiag;
static void fp_anchor_diag_candidate(FPAnchorDiag*d,unsigned edge,int bridge,float x,float z,float y,float at,float total,float lateral){
 if(!d)return;if(d->count>=FP_ANCHOR_DIAG_CAP){d->dropped++;return;}
 d->candidate[d->count++]=(FPAnchorDiagCandidate){edge,bridge,x,z,y,at,total,lateral};
}
static int vp_anchor_observed_bands(const FPBankGraph*g,const float*p,float band,float bank_band,float bank_lower,FPVPHeight height,void*ctx,FPVPAnchor*out,FPAnchorDiag*diag){
 if(diag){diag->count=diag->dropped=diag->found=diag->ambiguous=0;diag->accepted=0;diag->band=band;diag->bank_band=bank_band;diag->bank_lower=bank_lower;for(unsigned k=0;k<3;k++)diag->point[k]=p[k];diag->selected=(FPVPAnchor){0};}
 float best=1600.f;int found=0,ambiguous=0;uint64_t common=0;
 for(unsigned i=0;i<g->edges;i++){
  const FPBankCurve*c=&g->curve[i];if(c->count<2)continue;
  float total,lateral,at=bank_transit_project(c,p[0],p[2],&total,&lateral);if(!isfinite(lateral)||total<.001f||lateral*lateral>best+.01f)continue;
  float x,z;bank_transit_point(c,at,&x,&z);int bi=vp_bridge(g,i);float y;
  if(bi>=0){const FPSpan*s=&g->bridge[bi].span;float dx=s->bx-s->ax,dz=s->bz-s->az,l=dx*dx+dz*dz;if(l<.25f)continue;float t=fmaxf(0,fminf(1,((x-s->ax)*dx+(z-s->az)*dz)/l));y=s->ay+t*(s->by-s->ay);}
  else y=height(x,z,ctx);
  fp_anchor_diag_candidate(diag,i,bi,x,z,y,at,total,lateral);
  if(!isfinite(y)||p[1]-y<(bi>=0?-.25f:bank_lower)||p[1]-y>(bi>=0?band:bank_band))continue;
  const FPBankEdge*e=&g->edge[i];uint64_t junction=at<.05f?g->node[e->a].id:total-at<.05f?g->node[e->b].id:0;float d=lateral*lateral;
  if(d<best){if(found&&sqrtf(best)-lateral<.05f)ambiguous=!junction||junction!=common;else ambiguous=0;best=d;*out=(FPVPAnchor){i,at,total,x,z};found=1;common=junction;}
  else if(found&&lateral-sqrtf(best)<.05f&&(!junction||junction!=common))ambiguous=1;
 }
 int accepted=found&&!ambiguous&&isfinite(g->widths[out->edge])&&g->widths[out->edge]>=2&&g->widths[out->edge]<=40;
 if(diag){diag->found=found;diag->ambiguous=ambiguous;diag->accepted=accepted;if(found)diag->selected=*out;}
 return accepted;
}

static int vp_anchor_observed(const FPBankGraph*g,const float*p,float band,FPVPHeight height,void*ctx,FPVPAnchor*out,FPAnchorDiag*diag){return vp_anchor_observed_bands(g,p,band,band,-.25f,height,ctx,out,diag);}
static int vp_goal_anchor_observed(const FPBankGraph*g,const float*p,FPVPHeight height,void*ctx,FPVPAnchor*out,FPAnchorDiag*diag){return vp_anchor_observed_bands(g,p,.25f,1.f,-1.f,height,ctx,out,diag);}
