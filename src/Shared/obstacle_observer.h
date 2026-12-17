/* FP51 diagnostic only. The guarded slope caller supplies its current RBP.
   Object wrappers belong to its live input list; never retain their pointers.
   No game function is called and no input/flags/bounds are modified here. */
#define FP_OBJECT_PHASES 3u
#define FP_OBJECT_CELLS 12u
#define FP_OBJECT_SCAN 128u
#define FP_OBJECT_OUTPUT 8u
static SRWLOCK obstacle_lock=SRWLOCK_INIT;
static _Atomic unsigned obstacle_phase,obstacle_remaining;
static unsigned obstacle_requests,obstacle_count;
static DWORD obstacle_started;
typedef struct {int x,z,bx,bz,blocked;} FPObjectKey;
static FPObjectKey obstacle_keys[FP_OBJECT_CELLS];
static volatile LONG obstacle_reads,obstacle_captures;
static void obstacle_reset(void){
    AcquireSRWLockExclusive(&obstacle_lock);
    atomic_store(&obstacle_remaining,0);atomic_store(&obstacle_phase,0);
    ReleaseSRWLockExclusive(&obstacle_lock);
}
static void obstacle_arm(void){
    AcquireSRWLockExclusive(&obstacle_lock);
    if(obstacle_requests<FP_OBJECT_PHASES){
        obstacle_started=GetTickCount();obstacle_count=0;
        atomic_store(&obstacle_phase,++obstacle_requests);
        atomic_store(&obstacle_remaining,FP_OBJECT_CELLS);
    }
    ReleaseSRWLockExclusive(&obstacle_lock);
}
static int obstacle_readable(const void *p,size_t n){
    InterlockedIncrement(&obstacle_reads);return readable(p,n);
}
#include "obstruction_bitmap.h"
static int obstacle_bounds(const float *b){
    for(unsigned i=0;i<3;i++)if(!isfinite(b[i])||!isfinite(b[i+4])||b[i]>b[i+4])return 0;
    return 1;
}
static int obstacle_reserve(float x,float z,uintptr_t prior,unsigned *phase){
    if(!atomic_load(&obstacle_remaining))return 0;
    if(!TryAcquireSRWLockExclusive(&obstacle_lock))return 0;
    unsigned p=atomic_load(&obstacle_phase);int accept=0;
    if(p&&obstacle_count<FP_OBJECT_CELLS){
        if((DWORD)(GetTickCount()-obstacle_started)>45000){atomic_store(&obstacle_remaining,0);}
        else{
            /* Reserve half the slots for each source-block state. An early
               pre-update capture cannot consume all later blocked captures. */
            FPObjectKey key={(int)floorf(x),(int)floorf(z),(int)floorf(x/16),(int)floorf(z/16),(prior&255)!=0};
            unsigned bucket=0,state_count=0;int duplicate=0;
            for(unsigned i=0;i<obstacle_count;i++){
                FPObjectKey *k=&obstacle_keys[i];
                if(k->blocked!=key.blocked)continue;
                state_count++;
                duplicate|=k->x==key.x&&k->z==key.z;
                bucket+=k->bx==key.bx&&k->bz==key.bz;
            }
            if(!duplicate&&bucket<3&&state_count<FP_OBJECT_CELLS/2){
                obstacle_keys[obstacle_count++]=key;*phase=p;accept=1;
                atomic_store(&obstacle_remaining,FP_OBJECT_CELLS-obstacle_count);
            }
        }
    }
    ReleaseSRWLockExclusive(&obstacle_lock);return accept;
}
static void observe_bridge_objects(const float *xz,void *grid,uintptr_t prior,const void *frame){
    if(!atomic_load(&obstacle_remaining)||!frame||!xz||!isfinite(xz[0])||!isfinite(xz[1])||
       fabsf(xz[0])>100000||fabsf(xz[1])>100000)return;
    const FPSpanSnapshot *snapshot=cached_spans();float deck=0;int inside=0;
    for(unsigned i=0;i<snapshot->count;i++)if(cached_span_height(snapshot,i,xz[0],xz[1],-1000000,&deck)){inside=1;break;}
    if(!inside)return;
    unsigned phase;if(!obstacle_reserve(xz[0],xz[1],prior,&phase))return;
    char text[6144];size_t used=0;FPBitmapObservation bitmap={.status=12};
    uintptr_t fp=(uintptr_t)frame;
    if(fp<0x10000||fp>UINTPTR_MAX-0x6a0||!obstacle_readable((void*)(fp-0x70),0x710)||
       !obstacle_readable(grid,0x820))goto invalid;
    float step=read_float(grid,0x2ec),limit=read_float(grid,0x818);
    if(!isfinite(step)||step<.1f||step>16||!isfinite(limit)||fabsf(limit-.70020753f)>.0001f)goto invalid;
    bitmap=observe_live_bitmap(xz,grid,frame);
    uintptr_t list=read_pointer(frame,0x638),output=read_pointer(frame,0x670);
    unsigned cell=read_u32(frame,0x640);
    if(cell>=65536||!obstacle_readable((void*)list,16)||!obstacle_readable((void*)output,16))goto invalid;
    uintptr_t count=read_pointer((void*)list,0),entries=read_pointer((void*)list,8);
    uintptr_t words=read_pointer((void*)output,8);
    if(count>4096||words>UINTPTR_MAX-(size_t)cell*4||!obstacle_readable((void*)(words+(size_t)cell*4),4))goto invalid;
    unsigned scan=count>FP_OBJECT_SCAN?FP_OBJECT_SCAN:(unsigned)count;
    if(scan&&!obstacle_readable((void*)entries,scan*32))goto invalid;
    uint32_t flags=read_u32((void*)(words+(size_t)cell*4),0);
    unsigned char generic;memcpy(&generic,(char*)frame+0x698,1);
    unsigned ready=0,overlap=0,emitted=0,unreadable=0,skipped=0;
    used=(size_t)snprintf(text,sizeof(text),"FP51 OBJECT BEGIN phase=%u tick=%lu generation=%u x=%.3f z=%.3f deck=%.3f step=%.3f prior-source=%u prior-generic=%u staging-before-slope=%08x list-count=%llu scanned=%u truncated=%u reference-y=%.3f query-y=%.3f,%.3f bitmap-status=%u bitmap-profile=%08x bitmap-hits=%08x bitmap-layers=%u bitmap-cell=%u,%u bitmap-words=%u bitmap-shift=%u\r\n",
        phase,(unsigned long)GetTickCount(),snapshot->generation,xz[0],xz[1],deck,step,(unsigned)(prior&255),generic,flags,
        (unsigned long long)count,scan,count>scan,read_float((char*)frame-0x68,0),read_float(frame,0x84),read_float(frame,0x94),bitmap.status,bitmap.profile,bitmap.hits,bitmap.layers,bitmap.x,bitmap.z,bitmap.words,bitmap.shift);
    for(unsigned i=0;i<scan;i++){
        const char *entry=(char*)entries+i*32;uint64_t mask=read_pointer(entry,0x18);
        if(mask&(1ull<<50)){skipped++;continue;} /* Native caller skips these before shape access. */
        uintptr_t shape=read_pointer(entry,8);
        if(!obstacle_readable((void*)shape,0x30)){unreadable++;continue;}
        unsigned char valid;memcpy(&valid,(void*)shape,1);if(valid!=1)continue;
        float bounds[8];memcpy(bounds,(char*)shape+0x10,sizeof(bounds));
        if(!obstacle_bounds(bounds))continue;ready++;
        float r=step*.5f;
        if(bounds[0]>xz[0]+r||bounds[4]<xz[0]-r||bounds[2]>xz[1]+r||bounds[6]<xz[1]-r)continue;
        overlap++;
        if(emitted>=FP_OBJECT_OUTPUT)continue;
        int n=snprintf(text+used,sizeof(text)-used,"FP51 OBJECT item=%u flags=%016llx min=%.3f,%.3f,%.3f max=%.3f,%.3f,%.3f top-minus-deck=%.3f xz-aabb-overlap=1\r\n",
            i,(unsigned long long)mask,bounds[0],bounds[1],bounds[2],bounds[4],bounds[5],bounds[6],bounds[5]-deck);
        if(n<0||(size_t)n>=sizeof(text)-used)break;
        used+=(size_t)n;emitted++;
    }
    snprintf(text+used,sizeof(text)-used,"FP51 OBJECT END phase=%u ready=%u xz-overlap=%u emitted=%u output-truncated=%u unreadable=%u native-skipped=%u exact-shape-overlap=not-replayed\r\n",
        phase,ready,overlap,emitted,overlap>emitted,unreadable,skipped);
    if(atomic_load(&obstacle_phase)==phase){InterlockedIncrement(&obstacle_captures);log_line(text);}
    return;
invalid:
    snprintf(text,sizeof(text),"FP51 OBJECT declined phase=%u x=%.3f z=%.3f reason=unavailable-or-unsupported-live-input bitmap-status=%u bitmap-profile=%08x bitmap-hits=%08x bitmap-layers=%u\r\n",phase,xz[0],xz[1],bitmap.status,bitmap.profile,bitmap.hits,bitmap.layers);
    if(atomic_load(&obstacle_phase)==phase)log_line(text);
}
