#ifndef WORKING_BRIDGES_RESOLVER_H
#define WORKING_BRIDGES_RESOLVER_H

#include <windows.h>
#include <stdint.h>

/* The registry is defined in resolver.c. Consumers use addresses from the
   selected verified profile. Baseline addresses remain available to
   geometry and allocation test fixtures before initialization. */
#define WB_PROFILE_SITE_COUNT 143u
#define WB_GUEST_SOURCE_SITE 143u
#define WB_GUEST_SOURCE_DELTA 0x260u
#define WB_GUARDED_SITE_COUNT 144u
extern unsigned long fp_sites[WB_GUARDED_SITE_COUNT];
extern unsigned long wb_refs[395];
extern const unsigned char wb_orig[3][100][21];
extern unsigned wb_version;
extern DWORD wb_size,wb_stamp;
extern BOOL wb_ready;
extern const char *wb_reason;
#define fp_guards (wb_orig[wb_version])
#define FP_EXPECTED_IMAGE_SIZE wb_size
#define FP_EXPECTED_TIMESTAMP wb_stamp

const char *wb_profile_name(void);
const char *wb_resolve(const unsigned char *file,DWORD bytes,const IMAGE_NT_HEADERS64 *live);
BOOL wb_initialize(void);

#endif
