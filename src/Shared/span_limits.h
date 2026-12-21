#ifndef WB_SPAN_LIMITS_H
#define WB_SPAN_LIMITS_H
/* The registry grows on publication. Worker snapshots are bounded copies
   so live movement never needs to allocate or retain registry pointers. */
#define WB_INITIAL_SPANS 128u
#define WB_MAX_SPANS 512u
#define WB_MAX_TOPOLOGY_BYTES 1048576u
#define WB_MAX_SPAN_BYTES (WB_MAX_SPANS*160u+64u)
#endif
