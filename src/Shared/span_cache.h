/* Each thread refreshes only when the span recorder publishes a new generation.
   Normal reads use an atomic load, TLS and precomputed bounding boxes. */
#include <stdatomic.h>
#define FP_CACHED_SPANS 1
typedef struct { float minx,maxx,minz,maxz; } FPSpanBounds;
typedef struct {
    unsigned generation,count;
    FPSpan spans[WB_MAX_SPANS];FPSpanBounds bounds[WB_MAX_SPANS];
} FPSpanSnapshot;
static _Atomic unsigned span_generation=1;
static _Thread_local FPSpanSnapshot thread_spans;
static void invalidate_span_cache(void){atomic_fetch_add_explicit(&span_generation,1,memory_order_release);}
static const FPSpanSnapshot *cached_spans(void){
    unsigned generation=atomic_load_explicit(&span_generation,memory_order_acquire);
    if(thread_spans.generation!=generation){
        AcquireSRWLockShared(&span_lock);
        thread_spans.count=span_count<=WB_MAX_SPANS?span_count:0;
        memcpy(thread_spans.spans,spans,thread_spans.count*sizeof(FPSpan));
        for(unsigned i=0;i<thread_spans.count;i++){
            const FPSpan *s=&thread_spans.spans[i];float radius=s->half_width+FP_GUEST_EDGE_ALLOWANCE;
            thread_spans.bounds[i]=(FPSpanBounds){fminf(s->ax,s->bx)-radius,fmaxf(s->ax,s->bx)+radius,
                fminf(s->az,s->bz)-radius,fmaxf(s->az,s->bz)+radius};
        }
        thread_spans.generation=atomic_load_explicit(&span_generation,memory_order_relaxed);
        ReleaseSRWLockShared(&span_lock);
    }
    return &thread_spans;
}
static int cached_span_height(const FPSpanSnapshot *snapshot,unsigned index,float x,float z,float ground,float *height){
    const FPSpanBounds *b=&snapshot->bounds[index];
    if(x<b->minx||x>b->maxx||z<b->minz||z>b->maxz)return 0;
    return fp_span_height(&snapshot->spans[index],x,z,ground,height);
}

/* Geometry-only, per-worker last-cell cache. No game object/pointer is cached.
   Shared generation guards invalidate it after every actual span change.
   Shape/index/world checks at scenery consumers remain per object. */
typedef struct {unsigned valid,generation,inside;float x,z,deck;} FPDeckCellCache;
static _Thread_local FPDeckCellCache deck_cell_cache;
static int cached_max_deck(const FPSpanSnapshot *snapshot,float x,float z,float *deck){
    FPDeckCellCache *c=&deck_cell_cache;
    if(c->valid&&c->generation==snapshot->generation&&c->x==x&&c->z==z){if(c->inside)*deck=c->deck;return (int)c->inside;}
    int inside=0;float best=-1000000;
    for(unsigned i=0;i<snapshot->count;i++){float y;if(cached_span_height(snapshot,i,x,z,-1000000,&y)){inside=1;if(y>best)best=y;}}
    *c=(FPDeckCellCache){1,snapshot->generation,(unsigned)inside,x,z,best};
    if(inside)*deck=best;
    return inside;
}

/* Unlike cached_max_deck, the dinosaur's physical support must be close to
   its current Y.  Never match a dinosaur walking *under* an elevated bridge,
   or snap it to the top of stacked crossings.  Select the closest support. */
typedef struct {unsigned valid,generation,hit;float x,y,z,tolerance,height,normal[3];} FPNearDeckMemo;
static _Thread_local FPNearDeckMemo near_deck_memo[16];
static _Thread_local unsigned near_deck_next;
static int cached_near_deck(const FPSpanSnapshot *snapshot,float x,float y,float z,
                            float tolerance,float *height,float normal[3]){
    if(!isfinite(x)||!isfinite(y)||!isfinite(z)||!isfinite(tolerance)||tolerance<0.f)return 0;
    for(unsigned k=0;k<16;k++){
        const FPNearDeckMemo *m=&near_deck_memo[k];
        if(m->valid && m->generation==snapshot->generation && m->x==x && m->y==y && m->z==z && m->tolerance==tolerance){
            if(m->hit){*height=m->height;if(normal)memcpy(normal,m->normal,sizeof(m->normal));}
#ifdef FP_DINOSAUR_PROFILE_H
            fp_profile_cache(1);
#endif
            return (int)m->hit;
        }
    }
#ifdef FP_DINOSAUR_PROFILE_H
    fp_profile_cache(0);
#endif
    float best=tolerance,selected=0,selected_normal[3]={0,1,0};int hit=0;
    for(unsigned i=0;i<snapshot->count;i++){
        const FPSpanBounds *b=&snapshot->bounds[i];
        if(x<b->minx||x>b->maxx||z<b->minz||z>b->maxz)continue;
        float deck,n[3];
        if(!fp_span_surface(&snapshot->spans[i],x,z,&deck,n))continue;
        float difference=fabsf(deck-y);
        if(difference<=best){
            hit=1;best=difference;selected=deck;memcpy(selected_normal,n,sizeof(n));
        }
    }
    FPNearDeckMemo *m=&near_deck_memo[(near_deck_next++)&15];
    *m=(FPNearDeckMemo){1,snapshot->generation,(unsigned)hit,x,y,z,tolerance,selected,{selected_normal[0],selected_normal[1],selected_normal[2]}};
    if(hit){*height=selected;if(normal)memcpy(normal,selected_normal,sizeof(selected_normal));}
    return hit;
}
