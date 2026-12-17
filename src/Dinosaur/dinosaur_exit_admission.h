typedef struct {
    uint64_t actor,geometry,command;
    void *publisher,*navigation;
    unsigned world,revision,state,count,support;
    unsigned submitted,live;
    double retry_after;
    DWORD checked;
    float max_drop;
    FPDinosaurBankExit edge,points[FP_DINO_EDGE_PROBE_POINTS];
} FPDinoAdmission;
enum { FP_DINO_ADMISSION_WAIT=1,FP_DINO_ADMISSION_SAFE,FP_DINO_ADMISSION_DROP };
/* Route conversion and the live cursor may run interleaved. Keep
   separate proofs while allowing either to request a verified bank. */
enum { FP_DINO_ADMISSION_SLOTS=256 };
static FPDinoAdmission dino_admissions[2*FP_DINO_ADMISSION_SLOTS];
static unsigned dino_admission_index(uint64_t actor,int preparing){
    return (unsigned)((actor^(actor>>32))&255)+(preparing?0:FP_DINO_ADMISSION_SLOTS);
}

/* A cursor consumes a shrinking suffix, so its route hash can change
   while the terrain samples remain identical. Never transfer route
   authority, only a floor check for the same edge and landing points. */
static int dino_same_landing(const FPDinoAdmission *a,const FPDinoAdmission *b){
    if(a->actor!=b->actor||a->world!=b->world||a->revision!=b->revision||
       a->count!=b->count||!a->count||a->count>FP_DINO_EDGE_PROBE_POINTS||
       !(hypotf(a->edge.x-b->edge.x,a->edge.z-b->edge.z)<.02f)||
       a->edge.y!=b->edge.y)return 0;
    for(unsigned i=0;i<a->count;i++)
        if(!(hypotf(a->points[i].x-b->points[i].x,a->points[i].z-b->points[i].z)<.02f))return 0;
    return 1;
}

/* Only real terrain samples populate this short negative cache. A hit
   can reject a proposal but never authorize a step. Reusing a sample
   does not extend its lifetime. Protected by dino_admission_lock. */
enum { FP_DINO_EXIT_MEMORY_MS=2000, FP_DINO_EXIT_HISTORY=4 };
typedef struct {
    uint64_t actor;
    unsigned world,revision;
    DWORD tick;
    FPDinosaurBankExit edge;
    float drop;
} FPDinoBadExit;
static FPDinoBadExit dino_bad_exits[FP_DINO_ADMISSION_SLOTS][FP_DINO_EXIT_HISTORY];

static FPDinoBadExit *dino_known_drop(const FPDinoAdmission *q,DWORD now){
    FPDinoBadExit *row=dino_bad_exits[dino_admission_index(q->actor,1)];
    for(unsigned i=0;i<FP_DINO_EXIT_HISTORY;i++){
        FPDinoBadExit *m=row+i;
        if(m->actor==q->actor&&m->drop>.5f&&m->world==q->world&&m->revision==q->revision&&
           now-m->tick<FP_DINO_EXIT_MEMORY_MS&&fabsf(m->edge.y-q->edge.y)<.02f&&
           hypotf(m->edge.x-q->edge.x,m->edge.z-q->edge.z)<=.25f)return m;
    }
    return NULL;
}
static void dino_remember_drop(const FPDinoAdmission *q){
    if(!q->actor||!isfinite(q->max_drop)||q->max_drop<=.5f)return;
    FPDinoBadExit *row=dino_bad_exits[dino_admission_index(q->actor,1)];
    FPDinoBadExit *slot=dino_known_drop(q,q->checked);
    if(!slot){
        slot=row;
        for(unsigned i=0;i<FP_DINO_EXIT_HISTORY;i++){
            if(row[i].actor!=q->actor||row[i].world!=q->world||row[i].revision!=q->revision){
                slot=row+i;break;
            }
            if(q->checked-row[i].tick>q->checked-slot->tick)slot=row+i;
        }
    }
    *slot=(FPDinoBadExit){q->actor,q->world,q->revision,q->checked,q->edge,q->max_drop};
}
static int dino_exit_current(const FPDinoAdmission *q,uint64_t command,DWORD now){
    return command&&q->command==command&&q->state==FP_DINO_ADMISSION_DROP&&
           now-q->checked<FP_DINO_EXIT_MEMORY_MS;
}

/* Terrain samples use the registry grid. Route queries may use a separate
   navigation grid only when both movement owners identify that same grid. */
static int dino_plan_grid_matches(uintptr_t route,uintptr_t terrain,
                                  uintptr_t dispatcher_grid,uintptr_t publisher_grid){
    return route&&terrain&&(route==terrain||(route==dispatcher_grid&&route==publisher_grid));
}

/* A prepared vector is a proposal. The live cursor still requires a
   fresh approval before it can consume the first off-deck waypoint. */
static int dino_exit_permitted(int preparing,int safe,int pending,int rejected){
    return safe||(preparing&&(pending||rejected));
}

