/* Check predicted landings in the terrain job before admitting an exit. */
/* This callback sees the actual stock waypoint buffer before publication.
   Its Y values are navigation metadata. No terrain sample is available here. */
static float dino_trace_unknown_floor(void *context,float x,float z){
    (void)context;
    (void)x;
    (void)z;
    return NAN;
}

static int dino_trace_route_edge(const FPSpanSnapshot *snapshot,unsigned support,
                                 FPDinosaurBankExit origin,const void *records,size_t count,
                                 FPDinosaurBankExit *edge,unsigned *exit_span,size_t *exit_index){
    *edge=(FPDinosaurBankExit){NAN,NAN,NAN};
    dinosaur_route_exit_from(snapshot->spans,snapshot->count,support,origin,records,count,
                            FP_DINOSAUR_WAYPOINT_BYTES,dino_trace_unknown_floor,NULL,edge,NULL,
                            exit_span,exit_index);
    return isfinite(edge->x)&&isfinite(edge->z);
}

/* The movement job owns terrain access, so copy positions rather than
   retaining the route's buffer. Continue across short waypoint segments. */
static unsigned dino_trace_landings(FPDinosaurBankExit edge,const unsigned char *rows,size_t count,
                                    FPDinosaurBankExit samples[FP_DINO_EDGE_PROBE_POINTS]){
    unsigned sampled=0;
    float travelled=0;
    FPDinosaurBankExit from=edge;
    for(size_t i=0;i<count&&sampled<FP_DINO_EDGE_PROBE_POINTS;i++){
        FPDinosaurBankExit to;
        memcpy(&to,rows+i*FP_DINOSAUR_WAYPOINT_BYTES,sizeof(to));
        float length=hypotf(to.x-from.x,to.z-from.z);
        if(!isfinite(length))return 0;
        if(length>0.f){
            while(sampled<FP_DINO_EDGE_PROBE_POINTS){
                float offset=sampled==FP_DINO_EDGE_PROBE_POINTS-1?.5f:.02f+.12f*sampled;
                if(offset>travelled+length)break;
                samples[sampled++]=dinosaur_segment_point(from,to,fmaxf(0.f,offset-travelled)/length);
            }
            travelled+=length;
        }
        from=to;
    }
    if(travelled>0.f&&sampled<FP_DINO_EDGE_PROBE_POINTS)samples[sampled++]=from;
    return sampled;
}

#include "../dinosaur_exit_admission.h"
static SRWLOCK dino_admission_lock=SRWLOCK_INIT;
static atomic_uint dino_admissions_drops;
static _Thread_local uint64_t dino_route_job_actor;
static _Thread_local void *dino_route_job_publisher;

static void dino_reset_admissions(void){
    AcquireSRWLockExclusive(&dino_admission_lock);
    memset(dino_admissions,0,sizeof(dino_admissions));
    memset(dino_bad_exits,0,sizeof(dino_bad_exits));
    atomic_store(&dino_admissions_waiting,0);
    atomic_store(&dino_admissions_drops,0);
    ReleaseSRWLockExclusive(&dino_admission_lock);
}

/* Keep the actor identity in this engine job. A route assembled on another
   thread or for scenery cannot inherit the dinosaur's deck admission. */
static void dino_run_route_job(void *context,const void *entry){
    uint64_t previous=dino_route_job_actor;
    void *previous_publisher=dino_route_job_publisher;
    dino_route_job_actor=entry?read_pointer(entry,0):0;
    dino_route_job_publisher=context?(void *)read_pointer(context,0):NULL;
    if(entry)dino_offer_crossing(dino_route_job_actor,dino_route_job_publisher,
                                 (const unsigned char *)entry+0x10);
    if(dino_route_job_actor)dino_visit_stage(dino_route_job_actor,DINO_VISIT_WORKER,0,0);
    stock_dino_route_job(context,entry);
    dino_route_job_actor=previous;
    dino_route_job_publisher=previous_publisher;
}

static int dino_check_stock_exit(const FPSpanSnapshot *snapshot,FPDinosaurContact contact,
                                 const FPGVector *rows,void *navigation,int preparing){
    FPDinosaurBankExit origin={contact.x,0,contact.z},edge;
    unsigned span;
    size_t first;
    if(!dino_trace_route_edge(snapshot,contact.span,origin,rows->data,(size_t)rows->count,
                              &edge,&span,&first))return 1;
    FPDinoAdmission next={
        .actor=contact.id,.geometry=dinosaur_route_geometry(rows->data,
            (size_t)rows->count*FP_DINOSAUR_WAYPOINT_BYTES,(size_t)rows->count),
        .world=atomic_load(&dino_route_stop_world),.revision=snapshot->generation,
        .state=FP_DINO_ADMISSION_WAIT,.edge=edge,.support=contact.span,
        .publisher=dino_route_job_publisher,.navigation=navigation
    };
    next.count=dino_trace_landings(edge,
        (const unsigned char *)rows->data+first*FP_DINOSAUR_WAYPOINT_BYTES,
        (size_t)rows->count-first,next.points);
    if(!next.geometry||!next.count)return 0;
    /* Snapshot identity before the admission lock. A recalled edge may
       survive a new goal, but a bank query belongs to one command only. */
    unsigned slot=dino_admission_index(contact.id,1);
    AcquireSRWLockShared(&dino_route_stop_lock);
    const FPDinoMoveContext *owner=&dino_moves[slot];
    if(owner->actor==contact.id&&owner->world==next.world&&owner->revision==next.revision)
        next.command=owner->command;
    ReleaseSRWLockShared(&dino_route_stop_lock);
    next.live=!preparing;
    DWORD now;
    AcquireSRWLockExclusive(&dino_admission_lock);
    FPDinoAdmission *entry=&dino_admissions[dino_admission_index(contact.id,preparing)];
    now=GetTickCount();
    if(!preparing){
        const FPDinoAdmission *prepared=&dino_admissions[dino_admission_index(contact.id,1)];
        if(!next.navigation&&prepared->actor==next.actor&&prepared->command==next.command&&
           prepared->world==next.world&&prepared->revision==next.revision){
            next.publisher=prepared->publisher;next.navigation=prepared->navigation;
        }
        if(prepared->state==FP_DINO_ADMISSION_SAFE&&now-prepared->checked<=250&&
           dino_same_landing(prepared,&next)){
            /* A fresh live clearance supersedes a previous live refusal.
               Keep the two queues independent of any later conversion. */
            if(entry->actor==contact.id&&entry->state==FP_DINO_ADMISSION_DROP){
                *entry=(FPDinoAdmission){0};
                atomic_fetch_sub(&dino_admissions_drops,1);
            }
            ReleaseSRWLockExclusive(&dino_admission_lock);
            dino_visit_stage(contact.id,DINO_VISIT_CLEAR,0,0);
            return 1;
        }
    }
    int same=entry->command==next.command&&(!preparing||entry->geometry==next.geometry)&&
             dino_same_landing(entry,&next);
    int fresh=now-entry->checked<=250;
    int recalled=0;
    if(!same||(entry->state==FP_DINO_ADMISSION_SAFE&&!fresh)||
       (entry->state==FP_DINO_ADMISSION_DROP&&now-entry->checked>=FP_DINO_EXIT_MEMORY_MS)){
        if(entry->state==FP_DINO_ADMISSION_DROP)atomic_fetch_sub(&dino_admissions_drops,1);
        if(entry->state==FP_DINO_ADMISSION_WAIT)atomic_fetch_sub(&dino_admissions_waiting,1);
        const FPDinoBadExit *bad=dino_known_drop(&next,now);
        if(bad){
            next.state=FP_DINO_ADMISSION_DROP;next.checked=bad->tick;next.max_drop=bad->drop;
            atomic_fetch_add(&dino_admissions_drops,1);
            recalled=1;
        }else atomic_fetch_add(&dino_admissions_waiting,1);
        *entry=next;
    }
    int safe=same&&entry->state==FP_DINO_ADMISSION_SAFE&&fresh;
    int unsafe=entry->state==FP_DINO_ADMISSION_DROP;
    float drop=entry->max_drop;
    int pending=entry->state==FP_DINO_ADMISSION_WAIT;
    ReleaseSRWLockExclusive(&dino_admission_lock);
    /* Conversion can finish while sampling is outstanding. Requiring
       approval here discarded the vector and restarted the whole query.
       The live cursor still checks before feeding an exit waypoint. */

    if(!preparing&&safe)dino_visit_stage(contact.id,DINO_VISIT_CLEAR,0,0);
    if(recalled)dino_visit_stage(contact.id,DINO_VISIT_RECALL,0,0);
    if(unsafe)dino_visit_rejection(contact.id,preparing,edge.x,edge.z,drop);
    else if(!safe&&!preparing)dino_visit_stage(contact.id,DINO_VISIT_HELD,0,0);
    return dino_exit_permitted(preparing,safe,pending,unsafe);
}

static int dino_admitted_bank(uint64_t actor,uint64_t geometry,FPDinosaurBankExit bank){
    AcquireSRWLockShared(&dino_admission_lock);
    FPDinoAdmission entry=dino_admissions[(actor^(actor>>32))&255];
    ReleaseSRWLockShared(&dino_admission_lock);
    return entry.state==FP_DINO_ADMISSION_SAFE&&entry.actor==actor&&entry.geometry==geometry&&
        entry.world==atomic_load(&dino_route_stop_world)&&entry.revision==atomic_load(&span_generation)&&
        GetTickCount()-entry.checked<=250&&dinosaur_same_position(entry.edge,bank,.5f);
}

static void dino_retry_rejected_bank(uint64_t actor,uint64_t geometry){
    if(!geometry)return;
    AcquireSRWLockExclusive(&dino_admission_lock);
    FPDinoAdmission *entry=&dino_admissions[(actor^(actor>>32))&255];
    if(entry->actor==actor&&entry->geometry==geometry&&entry->state==FP_DINO_ADMISSION_SAFE){
        entry->state=FP_DINO_ADMISSION_DROP;
        entry->submitted=0;
        atomic_fetch_add(&dino_admissions_drops,1);
    }
    ReleaseSRWLockExclusive(&dino_admission_lock);
}

static float dino_landing_floor(void *view,float x,float z){
    return dinosaur_stock_ground_y((const FPDinosaurTerrainView *)view,x,z);
}
static void dino_sample_admissions(const FPDinosaurTerrainView *terrain){
    dino_sample_landings((void *)terrain,dino_landing_floor);
    if(!atomic_load(&dino_admissions_waiting))return;
    AcquireSRWLockExclusive(&dino_admission_lock);
    for(unsigned i=0;i<sizeof(dino_admissions)/sizeof(*dino_admissions);i++){
        FPDinoAdmission *entry=&dino_admissions[i];
        if(entry->state!=FP_DINO_ADMISSION_WAIT)continue;
        if(entry->world!=atomic_load(&dino_route_stop_world)||
           entry->revision!=atomic_load(&span_generation)){
            *entry=(FPDinoAdmission){0};
            atomic_fetch_sub(&dino_admissions_waiting,1);
            continue;
        }
        int complete=1,drop=0;
        for(unsigned n=0;n<entry->count;n++){
            const FPDinosaurBankExit p=entry->points[n];
            float floor=dinosaur_stock_ground_y(terrain,p.x,p.z);
            if(!isfinite(floor))complete=0;
            else if(entry->edge.y-floor>.5f){
                drop=1;
                entry->max_drop=fmaxf(entry->max_drop,entry->edge.y-floor);
            }
        }
        if(!drop&&!complete)continue;
        entry->state=drop?FP_DINO_ADMISSION_DROP:FP_DINO_ADMISSION_SAFE;
        entry->checked=GetTickCount();
        if(drop){
            dino_remember_drop(entry);
            atomic_fetch_add(&dino_admissions_drops,1);
        }
        atomic_fetch_sub(&dino_admissions_waiting,1);
    }
    ReleaseSRWLockExclusive(&dino_admission_lock);
}
