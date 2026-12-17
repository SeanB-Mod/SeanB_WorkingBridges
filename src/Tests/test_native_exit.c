/* Exercise the actual scheduler against a deterministic terrain and queue. */
#include <windows.h>
#include <stdio.h>
#include <assert.h>
#include <stdatomic.h>
#define FP_DINO_REGION_DECK 1
#include "../Dinosaur/dinosaur_route_exit.h"
#include "../Dinosaur/dinosaur_water_detour.h"
#define FP_DINO_EDGE_PROBE_POINTS 8
#include "../Dinosaur/dinosaur_exit_admission.h"
typedef struct { unsigned mode; } FPGNativeRequest;
typedef struct { int terrain; } FPDinosaurTerrainView;
enum { FP_DINO_FULL_ROUTE_MODE=1 };
typedef struct {
    /* Retain the stock caller's settings by value across the stop. */
    _Alignas(16) unsigned char origin_override[16],goal_settings[16];
    float scalar,position_w;
    unsigned char mode,flags,options;
    unsigned valid;
} FPDinoPositionSettings;

typedef struct {
    void *dispatcher;
    void *grid;
    uint64_t actor;
    uint64_t command;
    uint64_t route,query_handle;
    unsigned world,revision,bridge_entrance;
    double simulation;
    _Alignas(16) float target[8];
    FPDinoPositionSettings settings;
    FPGNativeRequest proof_template;
} FPDinoMoveContext;
#include "../Dinosaur/dinosaur_native_exit_state.h"
typedef struct {unsigned generation,count;FPSpan spans[1];} FPSpanSnapshot;
typedef struct {uint64_t id;unsigned generation,span;float x,z;DWORD tick;} FPDinosaurContact;
typedef struct {uint64_t actor;unsigned world;DWORD tick;FPDinosaurBankExit position;int supported;} FPDinoRecentPose;
static FPSpanSnapshot snapshot={1,1,{{0,0,0,20,0,0,2}}};
static FPSpanSnapshot *cached_spans(void){return &snapshot;}
static FPDinoNativeExit dino_native_exits[256];
static FPDinoMoveContext dino_moves[256];
static FPDinoRecentPose dino_recent_poses[256];
static FPDinosaurContact dinosaur_contacts[256];
static SRWLOCK dinosaur_contact_lock,dino_admission_lock,dino_route_stop_lock,dino_recent_pose_lock;
static atomic_uint water_world_active=1,dino_route_stop_world=1,span_generation=1,dino_crossing_actor,dino_admissions_drops=1;
static void startup_log_line(const char *s){printf("%s",s);}
static float dinosaur_dry_bank_y(void *c,float x,float z){return x<=-2||x>=22?0:-20;}
static int stock_dino_actor_row=1,requests,resumes;
static uint64_t dino_current_route(void *dispatcher,uint64_t actor){return 3;}
#define QUEUE_ARGS void *d,uint64_t a,const float *p,float scale,unsigned char mode,const void *o,const void *g,unsigned char flags,unsigned char options
static void mock_position(QUEUE_ARGS){assert(p[0]>22&&a==1);requests++;}
static void mock_transform(QUEUE_ARGS){assert(p[4]==40&&scale==2&&a==1);resumes++;}
static void (*stock_dino_queue_position)(QUEUE_ARGS)=mock_position;
static void (*stock_dino_queue_transform)(QUEUE_ARGS)=mock_transform;
#include "../Dinosaur/dinosaur_native_exit_runtime.h"
static void poll(void){for(int i=0;i<16;i++)dino_request_native_exit(&snapshot,NULL);}
int main(void){
 DWORD now=GetTickCount();
 FPDinoMoveContext *m=&dino_moves[1];
 *m=(FPDinoMoveContext){.dispatcher=&snapshot,.actor=1,.command=10,.revision=1,.world=1,
     .route=3,.grid=&snapshot,.proof_template={1},.settings={.valid=1,.scalar=2}};
 m->target[4]=40;
 dinosaur_contacts[1]=(FPDinosaurContact){1,1,0,8,0,now};
 FPDinoAdmission *q=&dino_admissions[257];
 *q=(FPDinoAdmission){.actor=1,.revision=1,.world=1,.command=9,.checked=now,.state=FP_DINO_ADMISSION_DROP,.max_drop=20};
 poll();assert(requests==0);
 q->command=10;poll();poll();assert(requests==1);
 FPDinoNativeExit *leg=&dino_native_exits[1],copy=*leg;
 dino_native_consume(&copy,m,&snapshot,1,(FPDinosaurBankExit){4,0,0},1,1,now);
 assert(!copy.active&&!copy.queued);
 copy=*leg;dino_native_consume(&copy,m,&snapshot,1,leg->bank,1,2,GetTickCount());
 assert(!copy.active&&!copy.queued);
 dino_native_consume(leg,m,&snapshot,1,leg->bank,1,1,GetTickCount());
 assert(leg->active);m->command++;m->target[4]=leg->bank.x;leg->tick-=100;
 {
  FPDinosaurBankExit bad={8,0,10};
  assert(!dino_protect_bank(&snapshot,1,bad));
  q->edge=(FPDinosaurBankExit){8,0,2};dino_remember_drop(q);
  assert(dino_protect_bank(&snapshot,1,bad));
  assert(!dino_protect_bank(&snapshot,1,(FPDinosaurBankExit){8,0,1}));
  assert(!dino_protect_bank(&snapshot,1,leg->bank));
  assert(!dino_protect_bank(&snapshot,1,(FPDinosaurBankExit){-5,0,0}));
  assert(!dino_protect_bank(&snapshot,1,(FPDinosaurBankExit){15,0,10}));
  assert(!dino_protect_bank(&snapshot,257,bad));
  assert(!dino_protect_bank(m,1,bad));
  leg->stopped=1;assert(!dino_protect_bank(&snapshot,1,bad));leg->stopped=0;
  leg->tick-=2100;assert(!dino_protect_bank(&snapshot,1,bad));leg->tick+=2100;
  q->command++;assert(!dino_protect_bank(&snapshot,1,bad));q->command--;
  snapshot.generation++;assert(!dino_protect_bank(&snapshot,1,bad));snapshot.generation--;
  assert(dino_bank_stats.protected_exit==1);
  puts("PASS active bank guard, roaming, alternate bank, ownership, cancellation, expiry and unsafe leg");
 }
 dino_recent_poses[1]=(FPDinoRecentPose){1,1,GetTickCount(),leg->bank,1};
 poll();assert(!resumes);
 dino_recent_poses[1].supported=0;
 leg->stopped=1;poll();assert(!resumes);
 leg->stopped=0;
 dino_recent_poses[1].supported=1;
 dino_request_native_exit(&snapshot,NULL); /* Move search cursor past slot 1. */
 assert(!resumes);
 dino_recent_poses[1].supported=0;
 /* Missed by the previous 16-dispatch scan: a single off-deck pose. */
 dino_recent_poses[1].tick=GetTickCount();
 dino_request_native_exit(&snapshot,NULL);
 assert(resumes==1&&dino_bank_stats.landed==1&&atomic_load(&dino_bank_active[0])==0);
 poll();assert(resumes==1);
 assert(dino_bank_stats.requests==1&&dino_bank_stats.accepted==1);
 assert(dino_bank_stats.displaced==1&&dino_bank_stats.invalidated==1);
 copy=(FPDinoNativeExit){.active=1};
 copy.target[4]=40;
 dino_native_consume(&copy,m,&snapshot,1,(FPDinosaurBankExit){40,0,0},1,1,GetTickCount());
 assert(dino_bank_stats.original==1);
 copy.active=1;
 dino_native_consume(&copy,m,&snapshot,1,(FPDinosaurBankExit){9,0,0},1,1,GetTickCount());
 assert(dino_bank_stats.replaced==1);
 *leg=(FPDinoNativeExit){.active=1,.tick=GetTickCount()-46000};
 dino_watch_bank(1,1);poll();
 assert(dino_bank_stats.expired==1&&!leg->active&&resumes==1);
 puts("PASS transient landing, queue displacement, superseded goal, expiry, original goal");
 puts("PASS native bank request, stale owner, new goal, revision, support, cancellation and single resume");
}
