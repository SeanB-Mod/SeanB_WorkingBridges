/* Candidate waiting bays only. Approval requires two actual stock-native
   ground query outcomes in the current identity/revision, supplied by caller. */
#ifndef FP_TRAFFIC_STAGING_H
#define FP_TRAFFIC_STAGING_H
#include "vehicle_bridge_flow.h"
#define FPST_OUT 14.0
#define FPST_SIDE 5.0
typedef double(*FPSTHeight)(void*,double,double);
typedef struct {FPHNode point;unsigned candidate,first,second;uint32_t revision;FPHIdentity identity;} FPSTBay;
#endif
