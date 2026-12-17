#include "dinosaur_native_exit.h"

/* Inspect the selected route after stock dispatch. The live cursor has
   priority over preparation. Neither a pending sample nor a failed query
   constitutes evidence of a physical drop. */
static int dino_native_drop(unsigned i,const FPDinoMoveContext *m,DWORD now){
    AcquireSRWLockShared(&dino_admission_lock);
    const FPDinoAdmission *q=&dino_admissions[i+FP_DINO_ADMISSION_SLOTS];
    if(q->actor!=m->actor||q->command!=m->command)q=&dino_admissions[i];
    int drop=q->actor==m->actor&&q->world==m->world&&q->revision==m->revision&&
        q->max_drop>.5f&&dino_exit_current(q,m->command,now);
    ReleaseSRWLockShared(&dino_admission_lock);
    return drop;
}

/* Queue callbacks may run outside the terrain thread. Project only the
   first boundary, then consult a real recent negative terrain sample.
   No pathfinder or terrain call and no modification of the original goal. */
static float dino_projection_only(void *unused,float x,float z){
    (void)unused;(void)x;(void)z;return NAN;
}
static int dino_protect_bank(void *dispatcher,uint64_t actor,FPDinosaurBankExit goal){
    unsigned i=dino_admission_index(actor,1);
    AcquireSRWLockShared(&dino_route_stop_lock);
    FPDinoMoveContext m=dino_moves[i];
    FPDinoNativeExit leg=dino_native_exits[i];
    ReleaseSRWLockShared(&dino_route_stop_lock);
    DWORD now=GetTickCount();
    if(!leg.active||leg.queued||leg.stopped||now-leg.tick>=FP_DINO_EXIT_MEMORY_MS||
       !m.command||m.actor!=actor||m.dispatcher!=dispatcher||m.bridge_entrance||
       actor==atomic_load(&dino_crossing_actor)||!atomic_load(&water_world_active)||
       m.world!=atomic_load(&dino_route_stop_world)||m.revision!=atomic_load(&span_generation)||
       !isfinite(goal.x)||!isfinite(goal.y)||!isfinite(goal.z)||
       hypotf(goal.x-leg.bank.x,goal.z-leg.bank.z)<=1.f||dino_native_drop(i,&m,now))return 0;
    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact c=dinosaur_contacts[i];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    const FPSpanSnapshot *s=cached_spans();
    if(c.id!=actor||c.generation!=m.revision||s->generation!=m.revision||
       c.span>=s->count||now-c.tick>300||dino_exit_on_span(s->spans,s->count,goal))return 0;
    FPDinoAdmission probe={.actor=actor,.world=m.world,.revision=m.revision,.edge={NAN,NAN,NAN}};
    dinosaur_route_exit_from(s->spans,s->count,c.span,(FPDinosaurBankExit){c.x,0,c.z},
        (const unsigned char *)&goal,1,sizeof(goal),dino_projection_only,NULL,&probe.edge,NULL,NULL,NULL);
    if(!isfinite(probe.edge.x))return 0;
    AcquireSRWLockShared(&dino_admission_lock);
    int bad=dino_known_drop(&probe,now)!=NULL;
    ReleaseSRWLockShared(&dino_admission_lock);
    if(!bad)return 0;
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    const FPDinoNativeExit *live=&dino_native_exits[i];
    int hold=dino_moves[i].command==m.command&&dino_moves[i].actor==actor&&
        live->active&&!live->queued&&!live->stopped&&live->tick==leg.tick&&
        GetTickCount()-live->tick<FP_DINO_EXIT_MEMORY_MS&&
        m.world==atomic_load(&dino_route_stop_world)&&m.revision==atomic_load(&span_generation);
    if(hold)dino_bank_stats.protected_exit++;
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
    return hold;
}

/* Always check for arrival before spending the round-robin search budget.
   A fast walker can leave the 1 m arrival radius between two search turns. */
static void dino_check_bank_arrivals(void *dispatcher,DWORD now){
    for(unsigned word=0;word<8;word++){
        unsigned bits=atomic_load(&dino_bank_active[word]);
        while(bits){
            unsigned i=word*32+__builtin_ctz(bits);
            bits&=bits-1;
            AcquireSRWLockShared(&dino_recent_pose_lock);
            FPDinoRecentPose pose=dino_recent_poses[i];
            ReleaseSRWLockShared(&dino_recent_pose_lock);
            AcquireSRWLockShared(&dino_route_stop_lock);
            FPDinoMoveContext m=dino_moves[i];
            FPDinoNativeExit leg=dino_native_exits[i];
            ReleaseSRWLockShared(&dino_route_stop_lock);
            if(!m.actor||m.dispatcher!=dispatcher||!leg.active||leg.stopped||leg.queued)continue;
            DWORD age=now-leg.tick;
            if(now<leg.tick&&leg.tick-now<1000)continue;
            int stale=m.world!=atomic_load(&dino_route_stop_world)||m.revision!=atomic_load(&span_generation);
            if(stale||age>45000){
                AcquireSRWLockExclusive(&dino_route_stop_lock);
                if(dino_moves[i].command==m.command&&dino_native_exits[i].active&&
                   dino_native_exits[i].tick==leg.tick){
                    if(stale)dino_bank_stats.invalidated++;else dino_bank_stats.expired++;
                    dino_native_exits[i]=(FPDinoNativeExit){.stopped=1};
                    dino_watch_bank(i,0);
                }
                ReleaseSRWLockExclusive(&dino_route_stop_lock);
                continue;
            }
            if(pose.actor!=m.actor||pose.world!=m.world||pose.supported||
               now-pose.tick>=300||now-pose.tick>=age||!dinosaur_same_position(pose.position,leg.bank,1.f)||
               m.actor==atomic_load(&dino_crossing_actor)||m.bridge_entrance)continue;
            const FPSpanSnapshot *deck=cached_spans();
            if(deck->generation!=m.revision||dino_exit_on_span(deck->spans,deck->count,pose.position))continue;
            AcquireSRWLockExclusive(&dino_route_stop_lock);
            int resume=dino_moves[i].command==m.command&&dino_native_exits[i].active&&
                !dino_native_exits[i].queued&&!dino_native_exits[i].stopped&&
                atomic_load(&water_world_active)&&m.world==atomic_load(&dino_route_stop_world)&&
                m.revision==atomic_load(&span_generation);
            if(resume){
                dino_native_exits[i]=(FPDinoNativeExit){.stopped=1};
                dino_watch_bank(i,0);
                dino_bank_stats.landed++;
            }
            ReleaseSRWLockExclusive(&dino_route_stop_lock);
            if(!resume)continue;
            const FPDinoPositionSettings *s=&leg.settings;
            stock_dino_queue_transform(dispatcher,m.actor,leg.target,s->scalar,s->mode,
                s->origin_override,s->goal_settings,s->flags,s->options);
        }
    }
}

/* Cumulative counts survive the detailed event budget. Sample on changes
   at most once per five seconds, outside the movement lock. */
static void dino_bank_summary(DWORD now){
    static atomic_uint last;
    static FPDinoBankStats previous;
    unsigned then=atomic_load(&last);
    if(now-then<5000||!atomic_compare_exchange_strong(&last,&then,now))return;
    AcquireSRWLockExclusive(&dino_route_stop_lock);
    FPDinoBankStats b=dino_bank_stats;
    int changed=memcmp(&previous,&b,sizeof(b))!=0;
    previous=b;
    ReleaseSRWLockExclusive(&dino_route_stop_lock);
    if(!changed)return;
    char msg[512];
    snprintf(msg,sizeof(msg),"DINOSAUR BANK TOTAL requests=%u accepted=%u displaced=%u replaced=%u original=%u stopped=%u retried=%u expired=%u landed=%u noBank=%u invalidated=%u protected=%u\r\n",
        b.requests,b.accepted,b.displaced,b.replaced,b.original,b.stopped,b.retried,
        b.expired,b.landed,b.no_bank,b.invalidated,b.protected_exit);
    startup_log_line(msg);
}

/* At most one new bank search per dispatch. The engine computes and
   consumes its own route, including local obstacles and waypoint storage.
   No forced steering or private planner callbacks. */
static void dino_request_native_exit(void *dispatcher,FPDinosaurTerrainView *terrain){
    static atomic_uint cursor;
    if(!stock_dino_queue_position||!stock_dino_queue_transform||!stock_dino_actor_row)return;
    DWORD now=GetTickCount();
    dino_check_bank_arrivals(dispatcher,now);
    dino_bank_summary(now);
    unsigned start=atomic_fetch_add(&cursor,16);
    for(unsigned n=0;n<16;n++){
        unsigned i=(start+n)&255;
        AcquireSRWLockShared(&dino_route_stop_lock);
        FPDinoMoveContext m=dino_moves[i];
        FPDinoNativeExit leg=dino_native_exits[i];
        ReleaseSRWLockShared(&dino_route_stop_lock);
        if(!m.actor||m.dispatcher!=dispatcher||!m.settings.valid||leg.queued||leg.stopped||
           m.world!=atomic_load(&dino_route_stop_world)||m.revision!=atomic_load(&span_generation)||
           m.actor==atomic_load(&dino_crossing_actor)||m.bridge_entrance||
           !isfinite(m.settings.scalar)||!isfinite(m.settings.position_w))continue;
        if(leg.active&&now-leg.tick>45000)continue;
        if(leg.attempts>=2||(leg.attempts&&now-leg.tick<2000)||m.route==UINT64_MAX||
           m.proof_template.mode!=FP_DINO_FULL_ROUTE_MODE||!m.grid||
           !atomic_load(&dino_admissions_drops)||!dino_native_drop(i,&m,now))continue;
        AcquireSRWLockShared(&dinosaur_contact_lock);
        FPDinosaurContact c=dinosaur_contacts[i];
        ReleaseSRWLockShared(&dinosaur_contact_lock);
        const FPSpanSnapshot *snapshot=cached_spans();
        if(c.id!=m.actor||c.generation!=m.revision||snapshot->generation!=m.revision||
           now-c.tick>400||c.span>=snapshot->count||dino_current_route(dispatcher,m.actor)!=m.route)continue;
        if(!leg.active){
            memcpy(leg.target,m.target,sizeof(leg.target));
            leg.settings=m.settings;
        }
        FPDinosaurBankExit goal={leg.target[4],leg.target[5],leg.target[6]},bank={0};
        int found=dino_choose_native_bank(snapshot->spans,snapshot->count,c.span,
            (FPDinosaurBankExit){c.x,0,c.z},goal,dinosaur_dry_bank_y,terrain,
            leg.active?&leg.bank:NULL,&bank);
        if(!dino_native_drop(i,&m,GetTickCount()))return;
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        int valid=dino_moves[i].command==m.command&&!dino_native_exits[i].stopped&&
            !dino_native_exits[i].queued&&m.world==atomic_load(&dino_route_stop_world)&&
            m.revision==atomic_load(&span_generation)&&atomic_load(&water_world_active);
        if(valid){
            leg.attempts++;
            if(found){
                if(leg.active)dino_bank_stats.retried++;
                dino_bank_stats.requests++;
                dino_watch_bank(i,0);
                leg.queued=1;leg.active=0;leg.bank=bank;
            }else dino_bank_stats.no_bank++;
            if(found||!leg.active)leg.tick=GetTickCount();
            dino_native_exits[i]=leg;
        }
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
        if(!valid)return;
        if(!found)return;
        const FPDinoPositionSettings *s=&leg.settings;
        _Alignas(16) float pos[4]={bank.x,bank.y,bank.z,s->position_w};
        stock_dino_queue_position(dispatcher,m.actor,pos,s->scalar,s->mode,
            s->origin_override,s->goal_settings,s->flags,s->options);
        return;
    }
}
