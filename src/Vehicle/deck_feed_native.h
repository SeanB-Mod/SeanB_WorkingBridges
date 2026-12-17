/* Native input binding; included after vehicle_actual_curve.h. The scheduler
   supplies its current identity and cancellation acknowledgement. Call only
   after the original local-path update FD0D60 has returned at the guarded
   FD7597 tail site. Do not invoke from the CarAI direction callback. */
#ifndef FP_DECK_FEED_NATIVE_H
#define FP_DECK_FEED_NATIVE_H
#include "Integration/deck_feed.h"
typedef uintptr_t(*FPDLocalUpdate)(void*);
static FPDLocalUpdate fpd_local_update_original;
static void(*fpd_prepare_work)(void*);
static _Thread_local void*fpd_prepare_service;
static _Thread_local unsigned fpd_prepare_depth;
static uintptr_t fpd_local_update(void*service){
 uintptr_t result=fpd_local_update_original(service);
 /* Original update includes its parallel range dispatch/join. All original
    waypoint producers have finished before private inputs are appended. */
 void*previous=fpd_prepare_service;fpd_prepare_service=service;fpd_prepare_depth++;
 if(fpd_prepare_depth==1&&fpd_prepare_work){FPReadableScope memory_scope;readable_scope_begin(&memory_scope);fpd_prepare_work(service);readable_scope_end(&memory_scope);}
 fpd_prepare_depth--;fpd_prepare_service=previous;return result;
}
typedef struct {
 FPNativeWaypointInput point;FPNativeTerminalInput terminal;FPNativeClearInput clear;
 void*owner;uint64_t uid,command,stop_ack;FPHIdentity identity;
 int(*current)(void*,FPHIdentity,uint64_t);void*current_context;
 int(*alive)(void*,FPHIdentity); /* same world/actor; intent may have changed */
 void*local_service;
 unsigned planar;
} FPDNative;
static int fpd_native_current(void*c,FPHIdentity id,uint64_t command){
 FPDNative*n=c;return fpd_prepare_depth==1&&fpd_prepare_service==n->local_service&&command==n->command&&id.uid==n->uid&&fph_identity(id,n->identity)&&n->current&&n->current(n->current_context,id,command);
}
static int fpd_native_begin(void*c,FPHIdentity id,uint64_t command){
 FPDNative*n=c;if(!fpd_native_current(c,id,command)||!n->alive||!n->alive(n->current_context,id)||!n->stop_ack||n->stop_ack+1!=command||!n->point||!n->terminal||!n->clear)return 0;
 void*node=actual_node(n->owner,n->uid);return node&&readable(node,0x220);
}
static int fpd_native_point(void*c,const float p[4],uint64_t token){
 FPDNative*n=c;if(!fpd_native_current(c,n->identity,n->command)||!actual_node(n->owner,n->uid))return 0;
 float native_point[4];memcpy(native_point,p,16);if(n->planar)native_point[1]=0;
 n->point(n->owner,n->uid,native_point,0,token);return 1;
}
static int fpd_native_terminal(void*c,const FPNativePose32*p,uint64_t token){
 FPDNative*n=c;if(!fpd_native_current(c,n->identity,n->command))return 0;void*node=actual_node(n->owner,n->uid);if(!node||!readable(node,0x220))return 0;
 FPNativePose32 native_goal=*p;if(n->planar)native_goal.p[1]=0;
 n->terminal((unsigned char*)node+0x20,&native_goal,0,token);return 1;
}
static void fpd_native_abort(void*c){FPDNative*n=c;if(fpd_prepare_depth==1&&fpd_prepare_service==n->local_service&&n->alive&&n->alive(n->current_context,n->identity)&&actual_node(n->owner,n->uid))n->clear(n->owner,n->uid);}
static FPDAPI fpd_native_api(FPDNative*n){return(FPDAPI){n,fpd_native_current,fpd_native_begin,fpd_native_point,fpd_native_terminal,fpd_native_abort};}
#endif
