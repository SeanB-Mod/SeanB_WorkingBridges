/* Memory helpers for infrequent validated native-grid access. */
typedef void (*CostFn)(void *,void *,void *);
static CostFn original_cost;
static uintptr_t read_pointer(const void *base,size_t offset){
    uintptr_t value;memcpy(&value,(const char*)base+offset,sizeof(value));return value;
}
static uint32_t read_u32(const void *base,size_t offset){
    uint32_t value;memcpy(&value,(const char*)base+offset,sizeof(value));return value;
}
static float read_float(const void *base,size_t offset){
    float value;memcpy(&value,(const char*)base+offset,sizeof(value));return value;
}
/* FP57: production reads only current native callback inputs after layout/index
   validation. No VirtualQuery, region cache, or TLS scope setup in that path.
   Null/low-address/overflow checks are arithmetic only; they do not promise
   accessibility. Diagnostic builds retain the page-query implementation. */
#ifndef FP_MEMORY_QUERIES
#define FP_MEMORY_QUERIES FP_PLACEMENT_DIAGNOSTICS
#endif
/* Positive OS region information is reusable only during one helper's owned
   input processing. Never keep this scope across an original engine call.
   Nested helpers get a fresh cache and restore their caller's cache. No failed
   query is cached; no game pointer, world, frame or timer is retained. */
#ifndef FP_QUERY_MEMORY
#define FP_QUERY_MEMORY VirtualQuery
#endif
typedef struct {uintptr_t begin,end;} FPReadableRegion;
typedef struct FPReadableScope {
    struct FPReadableScope *previous;
    FPReadableRegion regions[8];
    unsigned count,next;
} FPReadableScope;
#if FP_MEMORY_QUERIES
static _Thread_local FPReadableScope *readable_scope;
static void readable_scope_begin(FPReadableScope *scope){
    *scope=(FPReadableScope){0};scope->previous=readable_scope;readable_scope=scope;
}
static void readable_scope_end(FPReadableScope *scope){
    readable_scope=scope->previous;
}
static int readable(const void *pointer,size_t bytes){
    uintptr_t p=(uintptr_t)pointer;
    if(!p||!bytes||bytes>SIZE_MAX-p)return 0;
    uintptr_t end=p+bytes;FPReadableScope *scope=readable_scope;
    while(p<end){
        int hit=0;
        if(scope)for(unsigned i=0;i<scope->count;i++){
            FPReadableRegion *region=&scope->regions[i];
            if(p>=region->begin&&p<region->end){p=region->end;hit=1;break;}
        }
        if(hit)continue;
        MEMORY_BASIC_INFORMATION m;
        if(!FP_QUERY_MEMORY((void*)p,&m,sizeof(m))||m.State!=MEM_COMMIT||
           (m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return 0;
        uintptr_t begin=(uintptr_t)m.BaseAddress;
        if(m.RegionSize>UINTPTR_MAX-begin)return 0;
        uintptr_t next=begin+m.RegionSize;
        if(begin>p||next<=p)return 0;
        if(scope){
            unsigned slot=scope->count<8?scope->count++:scope->next++%8;
            scope->regions[slot]=(FPReadableRegion){begin,next};
        }
        p=next;
    }
    return 1;
}
#else
#define readable_scope ((FPReadableScope*)NULL)
static void readable_scope_begin(FPReadableScope *scope){(void)scope;}
static void readable_scope_end(FPReadableScope *scope){(void)scope;}
static int readable(const void *pointer,size_t bytes){
    uintptr_t p=(uintptr_t)pointer;
    return p>=65536&&bytes&&bytes<=UINTPTR_MAX-p;
}
#endif
static unsigned char *diagnostic_view(void *views,size_t offset,size_t minimum){
    uintptr_t handle=read_pointer(views,offset),start=read_pointer(views,offset+8);
    uintptr_t count=read_pointer(views,offset+16);
    if(count<minimum||count>4096||!readable((void*)handle,8))return NULL;
    uintptr_t data=read_pointer((void*)handle,0);
    if(start>SIZE_MAX-data||!readable((void*)(data+start),minimum))return NULL;
    return (unsigned char*)(data+start);
}

/* Opaque diagnostic identity; never used to recover or dereference a pointer. */
static __attribute__((unused)) unsigned fp_grid_tag(uintptr_t p){return (unsigned)(p>>4)^(unsigned)(p>>36);}
