/* Carry support across stock terrain samples only after the same animal
   has been observed at deck height on the same registered span. */
typedef struct {
    uint64_t id;
    const void *manager;
    unsigned row,generation,span;
    DWORD tick;
    float x,z;
    unsigned seam;
    FPSpan surface;
    /* Last raw position only while the same edge is actively clipping motion. */
    unsigned sliding;
    float raw_x,raw_z;
    unsigned continuous;
} FPDinosaurContact;
static FPDinosaurContact dinosaur_contacts[256];
static SRWLOCK dinosaur_contact_lock=SRWLOCK_INIT;
static unsigned dinosaur_contact_notes,dinosaur_loss_notes,dinosaur_drop_notes,dinosaur_edge_notes;
static DWORD dinosaur_load_tick;
static int dinosaur_loading;
static struct {uint64_t id; unsigned row; const void *manager; float x,z,y; int seeded;} dinosaur_load_pose[256];
static struct { uint64_t id; unsigned generation,seen; } dinosaur_contact_reports[256];

/* Summarise only actual deck visits, capped per park. Goals are consumed
   movement commands, not the speculative bank-proof requests. */
typedef struct {
    uint64_t id;
    DWORD start;
    unsigned samples,slides,joins,commands,on_deck;
    unsigned dispatched,queried,routed,results,streams,paths,stops,resumes;
    unsigned unmatched,bad_status,unreachable,empty,nodes,workers,convert_failed,converted,waiting,unsafe,bank_reject,cleared,rebound,candidates,early;
    unsigned rejected[2],repeated[2],recalls,plans,alternates,grid_skips,pairs,pairs_ready;
    float edge_x[2],edge_z[2],max_drop;
    DWORD entered;
    float start_x,start_z;
    float distance,gx,gz;
} FPDinoVisit;
static FPDinoVisit dino_visits[256];
/* Detailed visit accounting is available to the regression harness.
   Production keeps only the bounded support-loss reports. */
#ifndef FP_DINO_VISIT_DIAGNOSTICS
#define FP_DINO_VISIT_DIAGNOSTICS 0
#endif
static unsigned dino_visit_notes;
static void dino_visit_goal(uint64_t id,float x,float z){
    if(!FP_DINO_VISIT_DIAGNOSTICS)return;
    unsigned key=(id^(id>>32))&255;
    const FPSpanSnapshot *s=cached_spans();
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    FPDinoVisit *visit=&dino_visits[key];
    if(id&&visit->id==id&&dino_visit_notes<192){
        visit->commands++;visit->gx=x;visit->gz=z;
        for(unsigned i=0;i<s->count;i++){
            float h;
            if(fp_span_height_with_padding(&s->spans[i],x,z,-1000000.f,0,&h)){
                visit->on_deck++;break;
            }
        }
    }
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
}

/* Count failed checks separately for the live cursor and the converter.
   Repeated checks at one lip may be many callbacks for a single command. */
static void dino_visit_rejection(uint64_t id,int preparing,float x,float z,float drop){
    if(!FP_DINO_VISIT_DIAGNOSTICS)return;
    unsigned k=!!preparing;
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    FPDinoVisit *v=&dino_visits[(id^(id>>32))&255];
    if(id&&v->id==id&&dino_visit_notes<192){
        if(v->rejected[k]&&hypotf(x-v->edge_x[k],z-v->edge_z[k])<=.25f)v->repeated[k]++;
        v->edge_x[k]=x;v->edge_z[k]=z;
        v->rejected[k]++;v->unsafe++;
        v->max_drop=fmaxf(v->max_drop,drop);
    }
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
}

/* Counts are per visit window. Async callbacks can arrive in a later
   window, so they are evidence of activity, not a one-to-one command ID. */
enum { DINO_VISIT_DISPATCH, DINO_VISIT_RESULT, DINO_VISIT_STREAM, DINO_VISIT_STOP,
    DINO_VISIT_WORKER,DINO_VISIT_CONVERT,DINO_VISIT_HELD,DINO_VISIT_BANK,DINO_VISIT_CLEAR,DINO_VISIT_CANDIDATE,
    DINO_VISIT_RECALL,DINO_VISIT_PLAN,DINO_VISIT_ALTERNATE,
    DINO_VISIT_GRID_SKIP,DINO_VISIT_PAIR,DINO_VISIT_PAIR_READY };
enum {DINO_UNMATCHED,DINO_STATUS,DINO_UNREACHABLE,DINO_EMPTY,DINO_NODES};
static void dino_visit_stage(uint64_t id,unsigned stage,int query,int payload){
    if(!FP_DINO_VISIT_DIAGNOSTICS)return;
    if(!id)return;
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    FPDinoVisit *v=&dino_visits[(id^(id>>32))&255];
    if(v->id==id&&dino_visit_notes<192){
        if(stage==DINO_VISIT_DISPATCH){v->dispatched++;v->queried+=!!query;v->routed+=!!payload;}
        if(stage==DINO_VISIT_RESULT){
            v->results++;
            v->unmatched+=query==DINO_UNMATCHED;v->bad_status+=query==DINO_STATUS;
            v->unreachable+=query==DINO_UNREACHABLE;v->empty+=query==DINO_EMPTY;v->nodes+=query==DINO_NODES;
        }
        if(stage==DINO_VISIT_WORKER)v->workers++;
        if(stage==DINO_VISIT_CONVERT){if(payload)v->converted++;else v->convert_failed++;}
        if(stage==DINO_VISIT_HELD)v->waiting++;
        if(stage==DINO_VISIT_CANDIDATE)v->candidates++;
        if(stage==DINO_VISIT_RECALL)v->recalls++;
        if(stage==DINO_VISIT_PLAN)v->plans++;
        if(stage==DINO_VISIT_ALTERNATE)v->alternates++;
        if(stage==DINO_VISIT_GRID_SKIP)v->grid_skips++;
        if(stage==DINO_VISIT_PAIR)v->pairs++;
        if(stage==DINO_VISIT_PAIR_READY)v->pairs_ready++;
        if(stage==DINO_VISIT_CLEAR)v->cleared++;
        if(stage==DINO_VISIT_BANK)v->bank_reject++;
        if(stage==DINO_VISIT_STREAM){v->streams++;v->paths+=!!payload;}
        if(stage==DINO_VISIT_STOP)v->stops++;
    }
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
}
/* A pose may retain the previous deck Y during its first step off the
   side. Queue a real landing sample on the terrain-owning job. Never
   retain engine pointers, or call the terrain service under this lock. */
typedef struct {
    uint64_t actor,serial;
    unsigned generation,span,pending;
    DWORD checked;
    float x,z,bx,bz,height,min_floor;
    unsigned predicted;
} FPDinoLanding;
static FPDinoLanding dino_landings[256];
static uint64_t dino_landing_serial;
static atomic_uint dino_landing_pending;
static unsigned dino_landing_notes;

static void dino_sample_landings(void *context,float (*floor_at)(void *,float,float)){
    if(!atomic_exchange(&dino_landing_pending,0))return;
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    for(unsigned i=0;i<256;i++){
        FPDinoLanding *entry=dino_landings+i;
        if(!entry->pending)continue;
        FPDinoLanding sample=*entry;
        ReleaseSRWLockExclusive(&dinosaur_contact_lock);
        float low=INFINITY;
        for(unsigned k=0;k<=4;k++){
            float t=k*.25f;
            float h=floor_at(context,sample.x+t*(sample.bx-sample.x),
                                     sample.z+t*(sample.bz-sample.z));
            if(!isfinite(h)){low=NAN;break;}
            low=fminf(low,h);
        }
        AcquireSRWLockExclusive(&dinosaur_contact_lock);
        if(entry->serial==sample.serial&&entry->pending){
            entry->min_floor=low;entry->checked=GetTickCount();entry->pending=0;
            if(dino_landing_notes<32){
                ++dino_landing_notes;
                ReleaseSRWLockExclusive(&dinosaur_contact_lock);
                char msg[190];
                snprintf(msg,sizeof(msg),"DINOSAUR LANDING id=%llx span=%u at=%.2f,%.2f drop=%.3f safe=%d\r\n",
                    (unsigned long long)sample.actor,sample.span,sample.x,sample.z,sample.height-low,
                    isfinite(low)&&sample.height-low<=.5f);
                startup_log_line(msg);
                AcquireSRWLockExclusive(&dinosaur_contact_lock);
            }
        }
    }
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
}
static void dinosaur_contact_reset(void){
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    memset(dinosaur_contacts,0,sizeof(dinosaur_contacts));
    dino_landing_notes=0;memset(dino_landings,0,sizeof(dino_landings));atomic_store(&dino_landing_pending,0);
    memset(dino_visits,0,sizeof(dino_visits));dino_visit_notes=0;
    memset(dinosaur_load_pose,0,sizeof(dinosaur_load_pose));
    memset(dinosaur_contact_reports,0,sizeof(dinosaur_contact_reports));
    dinosaur_drop_notes=dinosaur_edge_notes=dinosaur_loss_notes=dinosaur_contact_notes=0;dinosaur_loading=1;dinosaur_load_tick=0;
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
}

/* Only for a verified walker. The native bank datum can be 0.828 m
   above the deck. Never extend this allowance to a new arrival. */
#define FP_DINOSAUR_TRACKED_RISE 1.f
#define FP_DINOSAUR_MAX_ENTRY_STEP .5f
#define FP_DINOSAUR_ENTRY_LENGTH 2.f
#define FP_DINOSAUR_RESUME_STEP .25f

/* The first simulation sample after a pause can contain a small position
   change. Keep the tighter allowance for stale contact, including water
   classification, which can run before the next physical pose update. */
static int dinosaur_contact_near(const FPDinosaurContact *contact,DWORD now,float x,float z){
    float limit=now-contact->tick<=400?2.f:FP_DINOSAUR_RESUME_STEP;
    float dx=x-contact->x,dz=z-contact->z;
    return dx*dx+dz*dz<=limit*limit;
}

static int dinosaur_bridge_entrance(const FPSpan *span,float x,float z){
    float dx=span->bx-span->ax,dz=span->bz-span->az;
    float length=hypotf(dx,dz);
    if(!isfinite(length)||length<.5f)return 0;
    float along=((x-span->ax)*dx+(z-span->az)*dz)/length;
    return fabsf(along)<=FP_DINOSAUR_ENTRY_LENGTH||
           fabsf(length-along)<=FP_DINOSAUR_ENTRY_LENGTH;
}

/* The guest edge allowance must not invent contact between separate decks. */
static int dinosaur_span_surface(const FPSpan *span,float x,float z,
                                 float *height,float normal[3]){
    return fp_span_height_with_padding(span,x,z,-1000000.f,0.f,height)&&
           fp_span_surface(span,x,z,height,normal);
}

static int dinosaur_shared_deck(const FPSpan *source,const FPSpan *target,
                                float ax,float az,float bx,float bz){
    for(unsigned i=0;i<=4;i++){
        float t=i*.25f,x=ax+(bx-ax)*t,z=az+(bz-az)*t,a,b;
        if(fp_span_height_with_padding(source,x,z,-1000000.f,0.f,&a)&&
           fp_span_height_with_padding(target,x,z,-1000000.f,0.f,&b)&&
           fabsf(a-b)<=FP_DINOSAUR_SUPPORT_TOLERANCE)return 1;
    }
    /* Both footprints are convex. Bisect the remaining interval between
       the last source point and first target point. A real gap fails. */
    float lo=0,hi=1;
    for(unsigned i=0;i<18;i++){
        float t=(lo+hi)*.5f,x=ax+(bx-ax)*t,z=az+(bz-az)*t,a,b;
        int left=fp_span_height_with_padding(source,x,z,-1000000.f,0.f,&a);
        int right=fp_span_height_with_padding(target,x,z,-1000000.f,0.f,&b);
        if(left&&right)return fabsf(a-b)<=FP_DINOSAUR_SUPPORT_TOLERANCE;
        if(!left&&!right)return 0;
        if(left)lo=t;else hi=t;
    }
    return 0;
}

/* Closest point on the same capsule used by fp_span_height_with_padding.
   Keep tangential motion and inset 1 cm for floating point stability. */
static int dinosaur_edge_point(const FPSpan *s,float x,float z,float *px,float *pz,
                               float *nx,float *nz){
    float dx=s->bx-s->ax,dz=s->bz-s->az,l2=dx*dx+dz*dz;
    if(!(l2>=.25f)||!(s->half_width>.01f))return 0;
    float t=fminf(1.f,fmaxf(0.f,((x-s->ax)*dx+(z-s->az)*dz)/l2));
    float cx=s->ax+dx*t,cz=s->az+dz*t,d=hypotf(x-cx,z-cz);
    if(!(d>=s->half_width))return 0;
    *nx=(x-cx)/d;*nz=(z-cz)/d;
    *px=cx+*nx*(s->half_width-.01f);*pz=cz+*nz*(s->half_width-.01f);
    return 1;
}

#include "dinosaur_roaming.h"

/* Only bridge a construction seam between facing surfaces. No padding
   around a lone deck and no new contact for animals underneath. */
static unsigned dinosaur_edge_step(const FPSpanSnapshot *s,const FPDinosaurContact *prior,
                                    float *x,float y,float *z,float *deck,float n[3]){
    float ex,ez,nx,nz,h,up[3];
    const FPSpan *source=&s->spans[prior->span];
    if(!dinosaur_edge_point(source,*x,*z,&ex,&ez,&nx,&nz)||
       !dinosaur_span_surface(source,ex,ez,&h,up)||y>h+FP_DINOSAUR_TRACKED_RISE)
        return s->count;
    unsigned next=s->count;
    float best=.35f;
    for(unsigned i=0;i<s->count;i++){
        if(i==prior->span)continue;
        const FPSpan *other=&s->spans[i];
        float bx,bz,mx,mz,bh,bn[3];
        if(!dinosaur_edge_point(other,ex,ez,&bx,&bz,&mx,&mz)||
           nx*mx+nz*mz>-.9f)continue;
        float gap=hypotf(bx-ex,bz-ez)-.02f;
        if(gap>best||!dinosaur_span_surface(other,bx,bz,&bh,bn)||
           fabsf(bh-h)>FP_DINOSAUR_SUPPORT_TOLERANCE)continue;
        /* Retain the native XZ through the gap. Swapping to the opposite
           lip every frame made a single step oscillate between decks. */
        if(dinosaur_span_surface(other,*x,*z,&bh,bn)){
            if(fabsf(bh-h)>FP_DINOSAUR_SUPPORT_TOLERANCE)continue;
            *deck=bh;memcpy(n,bn,sizeof(bn));return i;
        }
        if((*x-bx)*mx+(*z-bz)*mz<0.f)continue;
        best=gap;next=prior->span;
    }
    if(next<s->count){*deck=h;memcpy(n,up,sizeof(up));return next;}
    if(h-y<=FP_DINOSAUR_MAX_ENTRY_STEP){
        /* Test the actual proposed landing plus the ground out to half
           a metre. The 1 cm inset puts the first sample just outside. */
        float sx=ex+.03f*nx,sz=ez+.03f*nz;
        float distance=fmaxf(.51f,hypotf(*x-ex,*z-ez));
        float bx=ex+distance*nx,bz=ez+distance*nz;
        FPDinoLanding *entry=&dino_landings[(prior->id^(prior->id>>32))&255];
        float tolerance=entry->predicted?.025f:.15f;
        int same=entry->actor==prior->id&&entry->generation==s->generation&&entry->span==prior->span&&
            hypotf(entry->x-sx,entry->z-sz)<tolerance&&hypotf(entry->bx-bx,entry->bz-bz)<tolerance;
        if(same&&!entry->pending&&GetTickCount()-entry->checked<=250){
            if(isfinite(entry->min_floor)&&h-entry->min_floor<=FP_DINOSAUR_MAX_ENTRY_STEP){
                if(entry->predicted){
                    FPDinoVisit *visit=&dino_visits[(prior->id^(prior->id>>32))&255];
                    if(visit->id==prior->id)visit->early++;
                }
                entry->actor=0;
                return s->count;
            }
        }else if(!same||!entry->pending){
            *entry=(FPDinoLanding){prior->id,++dino_landing_serial,s->generation,prior->span,1,0,
                                   sx,sz,bx,bz,h,NAN,0};
            atomic_store(&dino_landing_pending,1);
        }
    }
    *x=ex;*z=ez;*deck=h;memcpy(n,up,sizeof(up));return prior->span;
}

/* Sparse pose updates can span multiple decks. Never infer ownership
   from a distant endpoint alone. Straight segments within one capsule
   are covered by convexity. Otherwise walk the intervening segment using
   the same join rules as normal movement, without inventing a side slide. */
#define FP_DINO_POSE_GAP_MS 2500u
static unsigned dinosaur_resume_span(const FPSpanSnapshot *s,const FPDinosaurContact *prior,
                                     DWORD age,float x,float y,float z,float *deck,float n[3],
                                     unsigned *seam){
    if(prior->span>=s->count)return s->count;
    float dx=x-prior->x,dz=z-prior->z,d=hypotf(dx,dz);
    /* Longer gaps can be sparse pose updates. Require established support,
       unchanged geometry, bounded movement and a low terrain sample.
       Pose age is real time. Fast simulation produced 5.6-7.3 m/s
       between samples. Allow up to 8 m/s only on this verified path. The path
       below must still be supported at every join, with no edge sliding. */
    if(age>FP_DINO_POSE_GAP_MS){
        if(age>8000||!prior->continuous||prior->sliding||prior->seam||
           prior->generation!=s->generation||d>.008f*age||
           memcmp(&prior->surface,s->spans+prior->span,sizeof(FPSpan)))return s->count;
        float floor;unsigned i=0;
        for(;i<s->count;i++)if(fp_span_height_with_padding(s->spans+i,x,z,-1000000.f,0,&floor)&&
            floor-y>FP_DINOSAUR_MAX_ENTRY_STEP)break;
        if(i==s->count)return s->count;
    }
    /* A short correction may exceed the normal 2 m step. Admit it only
       over an unchanged footprint or a verified overlap with a low pose.
       Never slide a large correction back from outside the footprint. */
    if(age<=400){
        if(age<=100&&d<=4.5f&&!prior->seam&&
           dinosaur_span_surface(&s->spans[prior->span],x,z,deck,n)&&
           y<*deck-FP_DINOSAUR_MAX_ENTRY_STEP)return prior->span;
        /* A single update can cross the overlap between adjacent lanes.
           Require established contact and a common point on the actual
           step. Convexity covers each half without projecting a side exit. */
        if(age<=100&&d<=4.5f&&prior->continuous&&!prior->seam&&!prior->sliding&&
           prior->generation==s->generation&&
           !memcmp(&prior->surface,s->spans+prior->span,sizeof(FPSpan))){
            for(unsigned j=0;j<s->count;j++){
                if(j==prior->span||!dinosaur_span_surface(s->spans+j,x,z,deck,n)||
                   y>=*deck-FP_DINOSAUR_MAX_ENTRY_STEP)continue;
                if(dinosaur_shared_deck(&prior->surface,s->spans+j,prior->x,prior->z,x,z))
                    return j;
            }
        }
        return s->count;
    }
    if(!isfinite(d)||d>(age>FP_DINO_POSE_GAP_MS?48.f:fminf(20.f,.01f*age)))return s->count;
    if(!prior->seam&&dinosaur_span_surface(&s->spans[prior->span],x,z,deck,n))
        return y<=*deck+FP_DINOSAUR_TRACKED_RISE?prior->span:s->count;
    FPDinosaurContact last=*prior;
    unsigned steps=(unsigned)ceilf(d/.20f);
    if(!steps)return s->count;
    for(unsigned k=1;k<=steps;k++){
        float ax=k==steps?x:prior->x+dx*((float)k/steps);
        float az=k==steps?z:prior->z+dz*((float)k/steps);
        const FPSpan *src=s->spans+last.span;
        last.seam=0;
        if(!dinosaur_span_surface(src,ax,az,deck,n)){
            unsigned next=s->count;
            for(unsigned i=0;i<s->count;i++){
                if(i!=last.span&&dinosaur_span_surface(s->spans+i,ax,az,deck,n)&&
                   dinosaur_shared_deck(src,s->spans+i,last.x,last.z,ax,az)){next=i;break;}
            }
            if(next==s->count){
                float px=ax,pz=az;
                next=dinosaur_edge_step(s,&last,&px,-1000000.f,&pz,deck,n);
                if(next==s->count||px!=ax||pz!=az)return s->count;
                last.seam=next==last.span;
            }
            last.span=next;
        }
        last.x=ax;last.z=az;
    }
    *seam=last.seam;
    return y<=*deck+FP_DINOSAUR_TRACKED_RISE?last.span:s->count;
}

static int dinosaur_deck_support(const FPSpanSnapshot *snapshot,const void *manager,
                                  unsigned row,uint64_t id,const float *pose,
                                  float *deck,float normal[3],float target[2]){
    float x=pose[4],y=pose[5],z=pose[6];
    if(!id||!snapshot->count||!isfinite(x)||!isfinite(y)||!isfinite(z))
        return 0;
    FPDinosaurContact *slot=&dinosaur_contacts[(id^(id>>32))&255];
    AcquireSRWLockExclusive(&dinosaur_contact_lock);
    DWORD now=GetTickCount();
    /* Only a first pose at the observed +2 m reload offset can seed
       support. A terrain pose below a bridge never qualifies by itself. */
    unsigned key=(id^(id>>32))&255;
    if(dinosaur_loading&&!dinosaur_load_tick)dinosaur_load_tick=now;
    if(dinosaur_loading&&now-dinosaur_load_tick>30000)dinosaur_loading=0;
    int first=dinosaur_loading&&dinosaur_load_pose[key].id!=id;
    if(first){
        dinosaur_load_pose[key].id=id;dinosaur_load_pose[key].manager=manager;
        dinosaur_load_pose[key].row=row;dinosaur_load_pose[key].seeded=0;
    }
    int pending=dinosaur_loading&&dinosaur_load_pose[key].seeded&&
        dinosaur_load_pose[key].manager==manager&&dinosaur_load_pose[key].row==row&&
        hypotf(x-dinosaur_load_pose[key].x,z-dinosaur_load_pose[key].z)<=.25f;
    unsigned restored=0;
    unsigned span=snapshot->count;
    /* A publication can reorder the entire array. Rebind only a recent
       contact with identical endpoints, elevations and width. Never carry
       a deleted surface into another park or onto a replacement deck. */
    int owner=slot->id==id&&slot->manager==manager&&slot->row==row;
    FPDinosaurContact prior=*slot;
    if(owner&&slot->generation!=snapshot->generation&&now-slot->tick<=400&&
       dinosaur_contact_near(slot,now,x,z)){
        for(unsigned i=0;i<snapshot->count;i++){
            if(memcmp(&slot->surface,&snapshot->spans[i],sizeof(FPSpan)))continue;
            slot->span=i;slot->generation=snapshot->generation;
            break;
        }
    }
    int same_owner=owner&&
       slot->generation==snapshot->generation&&slot->span<snapshot->count;
    int tracked=same_owner&&dinosaur_contact_near(slot,now,x,z);
    /* Native XZ can advance outside the deck while the accepted pose slides
       along the lip. Compare consecutive raw samples only for this ongoing
       correction. A teleport, changed deck or fresh approach cannot qualify.
       Still run the normal seam and landing checks before releasing support. */
    if(!tracked&&same_owner&&prior.generation==snapshot->generation&&prior.sliding&&
       now-prior.tick<=100&&hypotf(x-prior.raw_x,z-prior.raw_z)<=.5f&&
       /* Bound each raw step and the projected step independently. The
          accumulated offset is not a teleport while both stay continuous. */
       (hypotf(x-prior.x,z-prior.z)<=4.5f||
        (prior.continuous&&y<fminf(prior.surface.ay,prior.surface.by)-FP_DINOSAUR_MAX_ENTRY_STEP))){
        float ex,ez,nx,nz;
        if(dinosaur_edge_point(&prior.surface,x,z,&ex,&ez,&nx,&nz)&&
           hypotf(ex-prior.x,ez-prior.z)<=.5f)tracked=1;
    }
    unsigned resumed=0,seam=0;
    if(same_owner&&!tracked){
        span=dinosaur_resume_span(snapshot,slot,now-slot->tick,x,y,z,deck,normal,&seam);
        resumed=span<snapshot->count;
    }
    /* On a continuous deck the engine can resample the valley floor each
       frame. Only new contact depends on how far below the deck it is. */
    if(tracked){
        const FPSpan *source=&snapshot->spans[slot->span];
        if(dinosaur_span_surface(source,x,z,deck,normal)&&
           (y-*deck<=FP_DINOSAUR_TRACKED_RISE||
            (fabsf(y-*deck-2.f)<.05f&&hypotf(x-slot->x,z-slot->z)<.05f))){
            span=slot->span;
        }else{
            for(unsigned i=0;i<snapshot->count;i++){
                const FPSpan *candidate=&snapshot->spans[i];
                if(i==slot->span||!dinosaur_span_surface(candidate,x,z,deck,normal)||
                   y-*deck>FP_DINOSAUR_TRACKED_RISE||
                   !dinosaur_shared_deck(source,candidate,slot->x,slot->z,x,z))continue;
                span=i;
                break;
            }
        }
    }
    unsigned edge=resumed&&seam?3:0;
    tracked|=resumed;
    if(tracked&&span==snapshot->count){
        span=dinosaur_edge_step(snapshot,slot,&x,y,&z,deck,normal);
        if(span<snapshot->count)edge=span!=slot->span?2:(x==pose[4]&&z==pose[6]?3:1);
    }
    if(tracked&&!resumed&&!edge&&span==slot->span&&span<snapshot->count&&
       now-slot->tick<=100&&!slot->seam)
        dino_predict_landing(snapshot,slot,x,z,now);
    target[0]=x;target[1]=z;
    unsigned continued=span<snapshot->count;
    float closest=INFINITY;
    unsigned entrance=0;
    if(span==snapshot->count){
        float best=INFINITY;
        for(unsigned i=0;i<snapshot->count;i++){
            const FPSpan *candidate=&snapshot->spans[i];
            float height,n[3];
            if(!dinosaur_span_surface(candidate,x,z,&height,n))continue;
            float step=height-y,error=fabsf(step);
            if(error<fabsf(closest)){
                closest=step;
                entrance=dinosaur_bridge_entrance(candidate,x,z);
            }
            int marker=fabsf(step+2.f)<=.025f;
            if((first&&marker)||(pending&&fabsf(height-dinosaur_load_pose[key].y)<.025f&&
                                (marker||step>=0.f))){
                span=i;*deck=height;memcpy(normal,n,sizeof(n));restored=1;
                dinosaur_load_pose[key].seeded=1;dinosaur_load_pose[key].x=x;
                dinosaur_load_pose[key].z=z;dinosaur_load_pose[key].y=height;
                break;
            }
            if(tracked)continue;
            if(step>FP_DINOSAUR_MAX_ENTRY_STEP||
               step<-FP_DINOSAUR_SUPPORT_TOLERANCE)continue;
            if(error>=best)continue;
            span=i;best=error;*deck=height;
            memcpy(normal,n,sizeof(n));
        }
    }
    int supported=span<snapshot->count;
    if(dinosaur_loading&&!restored&&!pending)dinosaur_load_pose[key].seeded=0;
    /* Ordinary bank departures must not consume the below-deck log budget. */
    int below=isfinite(closest)&&closest>FP_DINOSAUR_MAX_ENTRY_STEP;
    unsigned *loss_count=below?&dinosaur_drop_notes:&dinosaur_loss_notes;
    int lost=!supported&&slot->id==id&&*loss_count<32;
    FPDinoVisit summary={0};
    if(FP_DINO_VISIT_DIAGNOSTICS&&dino_visit_notes<192&&(supported||prior.id==id)){
        FPDinoVisit *v=&dino_visits[key];
        if(supported&&(v->id!=id||!tracked))*v=(FPDinoVisit){.id=id,.start=now,.entered=now,.start_x=x,.start_z=z,.gx=NAN,.gz=NAN};
        if(v->id==id){
            if(supported){
                v->rebound+=tracked&&prior.generation!=snapshot->generation;
                v->samples++;v->slides+=edge==1;v->resumes+=resumed;
                if(tracked){v->distance+=hypotf(x-prior.x,z-prior.z);v->joins+=prior.span!=span;}
            }
            if(!supported||now-v->start>=15000){
                if(now-v->start>=1000){summary=*v;dino_visit_notes++;}
                *v=supported?(FPDinoVisit){.id=id,.start=now,.entered=v->entered,.start_x=x,.start_z=z,.gx=NAN,.gz=NAN}:(FPDinoVisit){0};
            }
        }
    }
    if(lost)(*loss_count)++;
    int note_edge=(edge==1||edge==2)&&dinosaur_edge_notes<16;
    if(note_edge)dinosaur_edge_notes++;
    /* An unrelated off-deck actor sharing this hash must not evict a walker. */
    if(supported||slot->id==id)*slot=supported?(FPDinosaurContact){id,manager,row,snapshot->generation,span,now,x,z,edge==3,snapshot->spans[span],edge==1,pose[4],pose[6],tracked&&!resumed&&now-prior.tick<=100}:
                    (FPDinosaurContact){0};
    unsigned reason=restored?6:continued?(*deck-y>10.f?5:4):supported?2:entrance?1:0;
    unsigned index=(id^(id>>32))&255;
    int report=0;
    if((isfinite(closest)||continued)&&dinosaur_contact_notes<64){
        if(dinosaur_contact_reports[index].id!=id||
           dinosaur_contact_reports[index].generation!=snapshot->generation){
            dinosaur_contact_reports[index].id=id;
            dinosaur_contact_reports[index].generation=snapshot->generation;
            dinosaur_contact_reports[index].seen=0;
        }
        unsigned mask=1u<<reason;
        if(!(dinosaur_contact_reports[index].seen&mask)){
            dinosaur_contact_reports[index].seen|=mask;
            dinosaur_contact_notes++;
            report=1;
        }
    }
    ReleaseSRWLockExclusive(&dinosaur_contact_lock);
    if(summary.id){
        char line[1024];
        snprintf(line,sizeof(line),"DINOSAUR VISIT id=%llx span=%u exit=%d ms=%lu metres=%.2f slides=%u/%u changes=%u commands=%u goalsOverDeck=%u lastXZ=%.2f,%.2f here=%.2f,%.2f dispatch=%u full=%u routeKey=%u result=%u stream=%u nonempty=%u stop=%u resumed=%u unmatched=%u badStatus=%u unreachable=%u empty=%u nodes=%u workers=%u convertFail=%u converted=%u wait=%u unsafe=%u bankReject=%u cleared=%u rebound=%u guided=0 early=%u candidates=%u liveDrop=%u prepDrop=%u liveRepeat=%u prepRepeat=%u maxDrop=%.3f deckMs=%lu net=%.2f recalls=%u plans=%u alternates=%u gridSkip=%u pairs=%u pairReady=%u\r\n",
            (unsigned long long)id,prior.span,!supported,(unsigned long)(now-summary.start),
            summary.distance,summary.slides,summary.samples,summary.joins,summary.commands,
            summary.on_deck,summary.gx,summary.gz,x,z,summary.dispatched,summary.queried,
            summary.routed,summary.results,summary.streams,summary.paths,summary.stops,summary.resumes,
            summary.unmatched,summary.bad_status,summary.unreachable,summary.empty,summary.nodes,summary.workers,
            summary.convert_failed,summary.converted,summary.waiting,summary.unsafe,summary.bank_reject,summary.cleared,summary.rebound,summary.early,
            summary.candidates,summary.rejected[0],summary.rejected[1],summary.repeated[0],summary.repeated[1],
            summary.max_drop,(unsigned long)(now-summary.entered),hypotf(x-summary.start_x,z-summary.start_z),
            summary.recalls,summary.plans,summary.alternates,summary.grid_skips,summary.pairs,summary.pairs_ready);
        startup_log_line(line);
    }
    if(note_edge){
        char line[220];
        snprintf(line,sizeof(line),"DINOSAUR EDGE %s id=%llx span=%u/%u requested=%.3f,%.3f,%.3f accepted=%.3f,%.3f,%.3f\r\n",
            edge==1?"slide":"join",(unsigned long long)id,prior.span,span,pose[4],y,pose[6],x,*deck,z);
        startup_log_line(line);
    }
    if(lost){
        char line[300];
        snprintf(line,sizeof(line),"DINOSAUR CONTACT LOST id=%llx span=%u gen=%u/%u same=%d age=%lu from=%.3f,%.3f to=%.3f,%.3f,%.3f delta=%.3f tracked=%d slide=%u continuous=%u rawStep=%.3f\r\n",
          (unsigned long long)id,prior.span,prior.generation,snapshot->generation,
          prior.manager==manager&&prior.row==row,(unsigned long)(now-prior.tick),
          prior.x,prior.z,x,y,z,closest,tracked,prior.sliding,prior.continuous,hypotf(x-prior.raw_x,z-prior.raw_z));
        startup_log_line(line);
    }
    if(report){
        char line[240];
        snprintf(line,sizeof(line),"DINOSAUR DECK id=%llx row=%u xyz=%.3f,%.3f,%.3f result=%u delta=%.3f\r\n",
            (unsigned long long)id,row,x,y,z,reason,supported?*deck-y:closest);
        startup_log_line(line);
    }
    return supported;
}

/* Use the stock dry-land branch only for the same dinosaur on a nearby,
   still-registered deck that is above the actual water surface. */
static unsigned char (*original_dinosaur_water)(const float *,void *,float *);
static unsigned char dinosaur_water_on_route(const float *xz,void *grid,float *water,uint64_t id){
    unsigned char present=original_dinosaur_water(xz,grid,water);
    if(!present||!id||!isfinite(*water)||!atomic_load(&water_world_active))return present;
    unsigned index=(id^(id>>32))&255;
    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact contact=dinosaur_contacts[index];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    if(contact.id!=id||!dinosaur_contact_near(&contact,GetTickCount(),xz[0],xz[1]))return present;
    const FPSpanSnapshot *snapshot=cached_spans();
    float deck;
    if(contact.generation==snapshot->generation&&contact.span<snapshot->count&&
       (fp_span_height_with_padding(&snapshot->spans[contact.span],xz[0],xz[1],
                                    -1000000.f,0.f,&deck)||
        (contact.seam&&hypotf(xz[0]-contact.x,xz[1]-contact.z)<.4f&&
         fp_span_height_with_padding(&snapshot->spans[contact.span],contact.x,contact.z,
                                     -1000000.f,.36f,&deck)))&&deck>*water+.2f)
        return 0;
    return present;
}
