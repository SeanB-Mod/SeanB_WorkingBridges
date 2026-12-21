/* Caller-specific route pruning. A clear native scenery ray is insufficient
   to delete waypoints when the straight shortcut leaves a supported deck.
   This never edits the route, pose, collision mask or native query outputs. */
typedef unsigned char (*FPVehicleShortcutQuery)(void*,unsigned,const float*,const float*,const float*,float*,unsigned);
static FPVehicleShortcutQuery original_vehicle_shortcut_query;
static _Atomic unsigned vehicle_shortcuts_rejected;
typedef struct {float lo,hi,along,advance,length,dy,height;} FPShortcutInterval;
static int shortcut_clip(float a,float d,float low,float high,float*lo,float*hi){
 if(fabsf(d)<.000001f)return a>=low&&a<=high;
 float x=(low-a)/d,y=(high-a)/d;if(x>y){float swap=x;x=y;y=swap;}
 *lo=fmaxf(*lo,x);*hi=fminf(*hi,y);return *lo<=*hi;
}
static int shortcut_interval(const FPSpan*s,const float*p,const float*v,FPShortcutInterval*out){
 if(!(fabsf(s->half_width-2)<.01f||fabsf(s->half_width-3)<.01f||fabsf(s->half_width-4)<.01f))return 0;
 float dx=s->bx-s->ax,dz=s->bz-s->az,len=hypotf(dx,dz);if(!isfinite(len)||len<.5f)return 0;
 float ux=dx/len,uz=dz/len,a=(p[0]-s->ax)*ux+(p[2]-s->az)*uz,d=v[0]*ux+v[2]*uz;
 float side=-(p[0]-s->ax)*uz+(p[2]-s->az)*ux,side_d=-v[0]*uz+v[2]*ux;
 float slope=(s->by-s->ay)/len,h=p[1]-s->ay-a*slope,hd=v[1]-d*slope,lo=0,hi=1;
 float radius=s->half_width+FP_GUEST_EDGE_ALLOWANCE;
 if(!shortcut_clip(a,d,0,len,&lo,&hi)||!shortcut_clip(side,side_d,-radius,radius,&lo,&hi)||!shortcut_clip(h,hd,-.25f,3.f,&lo,&hi))return 0;
 *out=(FPShortcutInterval){lo,hi,a,d,len,hd,h};return 1;
}
static int vehicle_shortcut_leaves_deck(const float*origin,const float*direction,const float*length){
 if(!atomic_load(&water_world_active)||!origin||!direction||!length)return 0;
 float p[3],v[3],distance=*length;memcpy(p,origin,12);
 if(!isfinite(distance)||distance<1.f||distance>100000)return 0;
 float norm=0;for(unsigned k=0;k<3;k++){if(!isfinite(p[k])||!isfinite(direction[k]))return 0;norm+=direction[k]*direction[k];v[k]=direction[k]*distance;}
 if(norm<.9f||norm>1.1f)return 0;
 const FPSpanSnapshot*sp=cached_spans();FPShortcutInterval intervals[WB_MAX_SPANS];unsigned n=0;float reach=0;int covered=0;
 for(unsigned i=0;i<sp->count;i++)if(shortcut_interval(&sp->spans[i],p,v,&intervals[n])){
  if(intervals[n].lo<=.00001f){covered=1;reach=fmaxf(reach,intervals[n].hi);}n++;
 }
 if(!covered||reach>=.99999f)return 0;
 for(unsigned pass=0;pass<n;pass++){
  float old=reach;for(unsigned i=0;i<n;i++)if(intervals[i].lo<=reach+.00001f)reach=fmaxf(reach,intervals[i].hi);
  if(reach>=.99999f)return 0;if(reach<=old+.000001f)break;
 }
 /* Leaving longitudinally at a real bridge end is a normal bank handoff.
    A mid-span side/height exit is not a safe shortcut, even if the game's
    ordinary terrain/object ray reports clear. Stacked decks only join here
    when their actual 3-D support intervals touch. */
 for(unsigned i=0;i<n;i++)if(fabsf(intervals[i].hi-reach)<.00002f){
  const FPShortcutInterval*a=&intervals[i];float at=a->along+a->advance*reach;
  if((a->advance<0&&at<.01f)||(a->advance>0&&at>a->length-.01f))return 0;
 }
 return atomic_load(&water_world_active)&&sp->generation==atomic_load(&span_generation);
}
static unsigned char vehicle_shortcut_query(void*manager,unsigned key,const float*origin,const float*direction,const float*length,float*output,unsigned option){
 FPVPPrune scope=vp_prune;vp_prune.valid=0;
 unsigned char result=original_vehicle_shortcut_query(manager,key,origin,direction,length,output,option);
 if(FP_HYBRID_STOCK_GROUND)return result;
 if(!result&&(scope.valid?vp_prune_test(scope,manager,key,origin,direction,length):vehicle_shortcut_leaves_deck(origin,direction,length))){
  atomic_fetch_add(&vehicle_shortcuts_rejected,1);return 1;
 }
 return result;
}
