#ifndef WORKING_BRIDGES_PATCH_TRANSACTION_H
#define WORKING_BRIDGES_PATCH_TRANSACTION_H

#include <windows.h>
#include <stdint.h>

#define FP_PATCH_MAX_BYTES 22u

typedef struct {
    unsigned char *address;
    unsigned width;
    unsigned char original[FP_PATCH_MAX_BYTES];
    unsigned char replacement[FP_PATCH_MAX_BYTES];
} FPPatch;

typedef enum {
    FP_PATCH_BUSY,
    FP_PATCH_CHANGED,
    FP_PATCH_PROTECTION_FAILED,
    FP_PATCH_CACHE_FAILED,
    FP_PATCH_ROLLBACK_CACHE_FAILED,
    FP_PATCH_INSTALLED,
    FP_PATCH_INSTALLED_PROTECTION_WARNING
} FPPatchResult;

void fp_note_thread_start(void);

/* A conservative check for possible return addresses inside a patch. */
BOOL fp_patch_stack_clear(uintptr_t sp,const FPPatch *patches,unsigned count);

/* The caller supplies fully prepared replacements and distinct pages.
   Success publishes ready before resuming the paused threads. */
FPPatchResult fp_commit_patches(const FPPatch *patches,unsigned count,
    unsigned char **pages,unsigned page_count,DWORD page_size,
    DWORD *protections,unsigned *ready);

#endif
