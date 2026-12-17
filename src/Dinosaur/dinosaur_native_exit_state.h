/* Owned by dino_route_stop_lock. No native query, route or waypoint ownership. */
typedef struct {
    FPDinosaurBankExit bank;
    _Alignas(16) float target[8];
    FPDinoPositionSettings settings;
    DWORD tick;
    unsigned queued,active,attempts,stopped;
} FPDinoNativeExit;
/* Only active bank legs need every-dispatch arrival checks. Pose readers
   use the mask as a sampling hint, never as authority to change a task. */
static atomic_uint dino_bank_active[8];
static void dino_watch_bank(unsigned i,int active){
    unsigned bit=1u<<(i&31);
    if(active)atomic_fetch_or(&dino_bank_active[i>>5],bit);
    else atomic_fetch_and(&dino_bank_active[i>>5],~bit);
}
typedef struct {
    unsigned requests,accepted,displaced,replaced,original,stopped,retried,
             expired,landed,no_bank,invalidated;
    unsigned protected_exit;
} FPDinoBankStats;
static FPDinoBankStats dino_bank_stats;
static void dino_native_consume(FPDinoNativeExit *leg,const FPDinoMoveContext *move,
        void *dispatcher,uint64_t actor,FPDinosaurBankExit destination,
        unsigned world,unsigned revision,DWORD now){
    int owner=move->dispatcher==dispatcher&&move->actor==actor&&
        move->world==world&&move->revision==revision;
    if(leg->queued&&owner&&now-leg->tick<2000&&
       dinosaur_same_position(destination,leg->bank,.1f)){
        leg->queued=0;leg->active=1;leg->tick=now;
        dino_bank_stats.accepted++;
    }else{
        if(leg->queued||leg->active){
            if(!owner)dino_bank_stats.invalidated++;
            else if(leg->queued)dino_bank_stats.displaced++;
            else if(dinosaur_same_position(destination,(FPDinosaurBankExit){
                leg->target[4],leg->target[5],leg->target[6]},.1f))dino_bank_stats.original++;
            else dino_bank_stats.replaced++;
        }
        *leg=(FPDinoNativeExit){0};
    }
    if(move->actor)dino_watch_bank((move->actor^(move->actor>>32))&255,leg->active);
}

