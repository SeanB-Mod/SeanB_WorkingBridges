/* Audited function shapes only. No address binding or call authorization. */
#ifndef FP_NATIVE_ROUTE_ABI_H
#define FP_NATIVE_ROUTE_ABI_H
#include <stdint.h>
#include <stddef.h>
typedef struct {_Alignas(16) float q[4];float p[4];} FPNativePose32;
typedef void (*FPNativeOrientedRequest)(void*service,uint64_t uid,const FPNativePose32*goal,float scalar);
typedef void (*FPNativeWaypointInput)(void*owner,uint64_t uid,const float*point,uintptr_t reserved,uint64_t token);
typedef void (*FPNativeTerminalInput)(void*locomotion,const FPNativePose32*goal,uintptr_t reserved,uint64_t token);
typedef void (*FPNativeClearInput)(void*owner,uint64_t uid);
typedef void (*FPNativeStateNotify)(void*callback,unsigned state);
typedef void (*FPNativeRegisterNotify)(void*service,uint64_t uid,void*callback);
typedef void (*FPNativeUnregisterNotify)(void*service,uint64_t uid);
_Static_assert(sizeof(FPNativePose32)==32&&_Alignof(FPNativePose32)==16&&offsetof(FPNativePose32,p)==16,"native aligned transform contract");
#endif
