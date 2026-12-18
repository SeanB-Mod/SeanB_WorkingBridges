#define FP_DINO_VISIT_DIAGNOSTICS 1
#include <windows.h>
#include "../Shared/resolver.h"
#include <stdio.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#undef assert
#define assert(expr) do{if(!(expr)){fprintf(stderr,"Failed line %d %s\n",__LINE__,#expr);exit(1);}}while(0)
#include "../Shared/bridge_math.h"
#define FP_DINO_REGION_DECK 1
#include "../Dinosaur/dinosaur_route_exit.h"
static float ravine(void *ctx,float x,float z){return -21.f;}
typedef struct {unsigned generation,count;FPSpan spans[3];} FPSpanSnapshot;
static FPSpanSnapshot sp;
static const FPSpanSnapshot *cached_spans(void){return &sp;}
static atomic_uint water_world_active=1;
static void startup_log_line(const char *s){(void)s;}
static int cached_near_deck(const FPSpanSnapshot *s,float x,float y,float z,float tol,float *d,float *n){abort();}
#include "../Dinosaur/dinosaur_deck_contact.h"
static unsigned char water(const float *xz,void *grid,float *height){*height=-5;return 1;}
static float accepted_xz[2];
static int sample(unsigned id,float x,float y,float z){
 float pose[7]={0,0,0,1,x,y,z},deck,n[3];
 int ok=dinosaur_deck_support(&sp,&sp,id,id,pose,&deck,n,accepted_xz);
 if(ok){assert(fabsf(deck+.828f)<.001f);assert(n[1]==1);}
 return ok;
}
#include "../Dinosaur/dinosaur_orientation.h"
typedef float *(*DinosaurFootSolve)(const unsigned char *,void *,const float *);
static uintptr_t fp_foot_original;
#include "../Dinosaur/dinosaur_deck_animation.h"
static float *solve(const unsigned char *joint,void *out,const float *root){
 memcpy(out,root,32);return out;
}
#ifdef FP_DINO_JOINT_DECK
static int calls;
static void mock_pair(const unsigned char *chain,FPJointRays *batch,const float *root,const void *dt){
 calls++;assert(calls==1?fabsf(root[5]+.828f)<.001f:root[5]==-21);
 for(int i=0;i<2;i++){
  FPJointRay r=batch->data[i];
  if(calls==1){assert(r.hit&&r.normal[1]==1&&fabsf(r.xyz[1]+.828f)<.001f);}
  else assert(!r.hit&&r.xyz[1]==-21);
 }
}
#endif
static void check_animation(void){
 fp_foot_original=(uintptr_t)solve;
 unsigned char component[32]={0},result[20]={0};
 uint64_t id=1;memcpy(component+24,&id,8);
 float root[8]={.5f,0,0,.8660254f,0,-21,35,1},out[8],ground[4];
 assert(!sample(257,0,-21,35));
 fp_deck_ground(component,result);memcpy(ground,result,16);
 assert(result[16]==1&&fabsf(ground[0]+.828f)<.001f&&ground[2]==1);
 assert(fp_deck_foot_solve(NULL,out,root,id)==out);
 assert(fabsf(out[5]+.828f)<.001f&&fabsf(out[0])<.001f&&root[5]==-21);
 fp_deck_foot_solve(NULL,out,root,257);assert(!memcmp(root,out,32));
#ifdef FP_DINO_JOINT_DECK
 unsigned char chain[0x500]={0};size_t index=1;memcpy(chain+0x4e8,&index,8);
 FPJointRay rays[2]={0},original[2];
 for(int i=0;i<2;i++){rays[i].actor=id;rays[i].xyz[1]=-21;rays[i].xyz[2]=35+i;}
 memcpy(original,rays,sizeof(rays));
 FPJointRays batch={2,rays,2};fp_stock_joint_pair=mock_pair;
 fp_joint_pair(chain,&batch,root,NULL);assert(!memcmp(original,rays,sizeof(rays)));
 rays[1].actor=257;fp_joint_pair(chain,&batch,root,NULL);
 rays[1].actor=id;batch.count=1;fp_joint_pair(chain,&batch,root,NULL);assert(calls==3);
 puts("PASS paired joint inputs, restoration, mismatched actors and invalid index");
#endif
 root[4]=8;fp_deck_foot_solve(NULL,out,root,id);assert(!memcmp(root,out,32));
 sp.generation++;memset(result,0,20);fp_deck_ground(component,result);assert(!result[16]);sp.generation--;
 float n[3]={0,.8f,-.6f},q[4],up[3]={0,1,0},v[3];
 assert(bridge_dinosaur_rotation_normal(root,root,n,q));rotate_dinosaur_delta(q,up,v,0);
 for(int k=0;k<3;k++)assert(fabsf(v[k]-n[k])<.001f);
 puts("PASS: animation ground, private solver root, deck orientation, unrelated actor, stale and distant contacts");
}
#define FP_DINOSAUR_DECK_CONTACT 1
#define FP_LEGACY_DINOSAUR_TEST
static atomic_uint capture_active;
static unsigned notifications;
static void original_motion_notify(void *manager,unsigned row){notifications++;}
#include "../Dinosaur/dinosaur_world.h"
static float *read_pose(void *manager,float *out,unsigned row){return out;}
static void check_slide_world(void){
 unsigned char manager[0x318]={0};
 float local[8]={0,0,0,1,3.95f,-.828f,30,1},*buffer=local,root[8],foot[8];
 memcpy(manager+0x310,&buffer,sizeof(buffer));memcpy(root,local,sizeof(root));
 original_dinosaur_world=read_pose;
 fp_dinosaur_world(manager,root,0,43);
 root[4]=4.12f;root[5]=-21;root[6]=30.15f;
 memcpy(local,root,sizeof(root));notifications=0;
 fp_dinosaur_world(manager,root,0,43);
 assert(notifications==1&&fabsf(root[4]-3.99f)<.001f&&root[6]==30.15f);
 for(int k=4;k<7;k++)assert(fabsf(local[k]-root[k])<.001f);
 root[4]=4.12f;root[5]=-21;
 fp_deck_foot_solve(NULL,foot,root,43);
 assert(fabsf(foot[4]-3.99f)<.001f&&fabsf(foot[5]+.828f)<.001f);
 puts("PASS world and local slide, single notification, off-edge animation root");
}
static uintptr_t guest_context_base=0;
static int readable(const void *p,size_t bytes){return p!=NULL;}
static uintptr_t read_pointer(const void *p,size_t n){uintptr_t v;memcpy(&v,(const char*)p+n,8);return v;}
#include "../Dinosaur/dinosaur_visit_result.h"
static void check_results(void){
 uintptr_t result[17]={0},vector[2]={0},ref=(uintptr_t)result;
 unsigned char ok=0;
 result[0]=wb_refs[385];result[3]=(uintptr_t)&ok;result[12]=(uintptr_t)vector;
 result[15]=44;result[16]=78;
 dino_visits[44].id=44;
 assert(dino_visit_outcome(44,&ref,77,1)==DINO_UNMATCHED);
 assert(dino_visit_outcome(44,&ref,78,1)==DINO_UNREACHABLE);
 ok=1;assert(dino_visit_outcome(44,&ref,78,1)==DINO_EMPTY);
 vector[0]=11;assert(dino_visit_outcome(44,&ref,78,1)==DINO_NODES);
 result[10]=1;assert(dino_visit_outcome(44,&ref,78,1)==DINO_STATUS);
 puts("PASS native result classification, superseded, unreachable, empty, nodes, error");
}
static void check_recorded_gaps(void){
 /* Recorded movement coordinates, approximate parallel spans from the
    waterfall fixture. Test continuity independently of live terrain. */
 sp=(FPSpanSnapshot){17,3,{{-513.99f,-.828f,-307.77f,-519.53f,-.828f,-386.95f,4},
 {-505.78f,-.828f,-303.f,-512.08f,-.828f,-393.f,4},
 {-497.84f,-.828f,-303.f,-504.14f,-.828f,-393.f,4}}};
 static const float drops[][5]={
  {-518.500,-315.823,-518.499,-18.286,-320.001},
  {-502.955,-323.339,-502.960,-3.629,-319.958},
  {-500.682,-353.444,-500.683,-10.872,-353.446},
  {-504.493,-349.967,-504.498,-10.772,-349.966},
  {-510.949,-336.401,-510.994,-21.601,-336.289},
  {-517.360,-352.961,-517.294,-23.369,-353.033},
  {-512.931,-364.671,-513.021,-22.071,-364.584}
 };
 for(unsigned k=0;k<7;k++){
    const float *r=drops[k];unsigned id=70+k;
    assert(sample(id,r[0],-.828f,r[1]));
    dinosaur_contacts[id].tick-=16;
    if(k>=2){
        FPSpan tmp=sp.spans[0];sp.spans[0]=sp.spans[2];sp.spans[2]=tmp;
        sp.generation++;
    }
    assert(sample(id,r[2],r[3],r[4]));
    assert(accepted_xz[0]==r[2]&&accepted_xz[1]==r[4]);
 }
 FPSpan tmp=sp.spans[0];sp.spans[0]=sp.spans[2];sp.spans[2]=tmp;sp.generation++;
 assert(sample(80,-511,-.828f,-340));assert(!sample(80,-511,-20,-345));
 assert(sample(81,-511,-.828f,-340));dinosaur_contacts[81].tick-=450;
 sp.generation++;assert(!sample(81,-511,-20,-340));
 puts("PASS seven contact losses, reordered decks, stale contact and large relocation");
 static const float rows[][6]={
  {1188,-519.122,-344.121,-517.999,-21.923,-346.300},
  {1360,-511.422,-358.000,-514.203,-22.076,-364.030},
  {1407,-515.514,-377.700,-515.829,-20.758,-372.968},
  {1375,-511.328,-362.000,-514.248,-21.317,-368.747},
  {1390,-507.653,-357.773,-510.371,-22.873,-362.889},
  {1453,-518.273,-381.938,-517.125,-20.752,-372.513},
  {1454,-505.738,-369.461,-509.677,-20.648,-374.819},
  {1515,-508.835,-390.887,-510.501,-1.403,-379.845},
  {1484,-503.560,-354.865,-505.281,-24.980,-357.348},
  {1562,-500.371,-352.239,-502.935,-22.937,-364.556},
 };
 for(unsigned k=0;k<10;k++){
    const float *r=rows[k];unsigned id=50+k;
    assert(sample(id,r[1],-.828f,r[2]));
    dinosaur_contacts[id].tick-=(DWORD)r[0];
    assert(sample(id,r[3],r[4],r[5]));
    assert(dino_visits[id].resumes==1);
 }
 sp=(FPSpanSnapshot){18,3,{
 {-513.989807,-.828126,-307.765411,-519.526917,-.828126,-386.949463,4},
 {-505.250885,-.828129,-300.476959,-511.544983,-.828129,-390.486755,4},
 {-497.506073,-.828133,-290.158081,-504.715851,-.828133,-393.262543,4}}};
 static const float fast[][6]={
  {3735,-513.794,-353.543,-505.660,-20.658,-327.697},
  {3719,-499.432,-332.497,-508.028,-20.992,-355.367},
  {3766,-515.702,-328.292,-512.677,-24.201,-353.790},
  {3953,-511.703,-387.753,-516.515,-21.537,-366.197},
  {5797,-522.264,-382.704,-503.674,-24.050,-345.798}
 };
 for(unsigned k=0;k<5;k++){
    const float *r=fast[k];unsigned id=140+k;
    assert(sample(id,r[1],-.828f,r[2]));
    assert(sample(id,r[1],-.828f,r[2]));
    dinosaur_contacts[id].tick-=(DWORD)r[0];
    assert(sample(id,r[3],r[4],r[5]));
    assert(dino_visits[id].resumes==1);
 }
 for(unsigned k=0;k<3;k++){
    unsigned id=150+k;
    assert(sample(id,-511,-.828f,-380));assert(sample(id,-511,-.828f,-380));
    dinosaur_contacts[id].tick-=k==0?3000:7900;
    if(k==2)sp.generation++;
    assert(!sample(id,-511,-20,k==1?-320:-345));
 }
 puts("PASS five fast waterfall recovery cases, speed, range and generation limits");
 puts("PASS 10 recorded delayed movements on reconstructed waterfall spans");
}
static float test_floor(void *ctx,float x,float z){return *(float*)ctx;}
enum { FP_DINO_EDGE_PROBE_POINTS=5 };
#include "../Dinosaur/dinosaur_exit_admission.h"
#include "../Dinosaur/dinosaur_water_detour.h"
#include "Fixtures/dinosaur_detour_cases.h"
#include "../Dinosaur/dinosaur_native_exit.h"
static float exit_floor(void *ctx,float x,float z){
    return x<=-1.5f || x>=22 ? *(float *)ctx : -20;
}
static void test_native_exit(void){
    FPSpan s[]={{0,0,0,10,0,0,2},{10,0,0,20,0,0,2}};
    FPDinosaurBankExit from={8,0,0},goal={40,0,0},bank,other;
    float h=-.5f;
    assert(dino_choose_native_bank(s,2,0,from,goal,exit_floor,&h,NULL,&bank)&&bank.x>22);
    assert(dino_choose_native_bank(s,2,0,from,goal,exit_floor,&h,&bank,&other));
    assert(other.x<0); /* Retry must change ends even if a nearer lane exists. */
    assert(!dino_choose_native_bank(s,2,0,from,from,exit_floor,&h,NULL,&bank));
    h=-.501f;
    assert(!dino_choose_native_bank(s,2,0,from,goal,exit_floor,&h,NULL,&bank));
    h=0;s[1].ax=18;
    assert(dino_choose_native_bank(s,2,0,from,goal,exit_floor,&h,NULL,&bank)&&bank.x<0);
    assert(dino_choose_native_bank(s,2,0,from,goal,exit_floor,&h,&bank,&other)&&other.x<0);
    assert(!dino_choose_native_bank(s,2,0,from,goal,ravine,NULL,NULL,&bank));
}
int main(void){
 test_native_exit();
 /* 49ca: replay the 4.595 m offset at the outer lip after continuous clipping. */
 sp=(FPSpanSnapshot){41,1,{{-499.195f,-.828f,-330,-499.195f,-.828f,-300,4}}};
 assert(sample(118,-495.205f,-.828f,-314.449f));
 for(int i=1;i<=18;i++)assert(sample(118,-495.205f+i*.25f,-17.866f,-314.449f));
 dinosaur_contacts[118].tick-=16;
 assert(sample(118,-490.624f,-17.866f,-314.811f)&&accepted_xz[0]<-495.19f);
 assert(!sample(118,-489.5f,-17.866f,-314.811f));
 /* Reconstructed parallel decks, using the measured endpoints. */
 sp=(FPSpanSnapshot){41,2,{{-570.306f,-.828f,-243.986f,-633.513f,-.828f,-274.134f,4},
 {-567.179f,-.846f,-250.541f,-630.386f,-.846f,-280.689f,4}}};
 const float sparse[][5]={{-590.789f,-252.479f,-592.997f,-4.542f,-258.963f},
 {-613.398f,-263.131f,-625.126f,-3.033f,-275.315f}};
 for(unsigned k=0;k<4;k++){
    const float *r=sparse[k%2];unsigned id=120+k;
    assert(sample(id,r[0],-.828f,r[1]));
    if(k!=2)assert(sample(id,r[0],-.828f,r[1]));
    dinosaur_contacts[id].tick-=k==3?8100:k==1?6953:3141;
    float pose[7]={0,0,0,1,r[2],r[3],r[4]},h,norm[3];
    int held=dinosaur_deck_support(&sp,&sp,id,id,pose,&h,norm,accepted_xz);
    assert(held==(k<2));
    if(held)assert(fabsf(h+.837f)<.012f&&accepted_xz[0]==r[2]&&accepted_xz[1]==r[4]);
 }
 /* 49fa moved across a real gap between 5 and 6. Never bridge that void. */
 sp.count=3;
 sp.spans[2]=(FPSpan){-560.800171,-.833565,-263.914490,-624.007507,-.833565,-294.062805,4};
 float pp[7]={0,0,0,1,-598,-.846f,-269.642f},hh,nn[3];
 for(int j=0;j<2;j++)assert(dinosaur_deck_support(&sp,&sp,154,154,pp,&hh,nn,accepted_xz));
 dinosaur_contacts[154].tick-=5266;
 pp[4]=-589.999f;pp[5]=-1.840f;pp[6]=-277.039f;
 assert(!dinosaur_deck_support(&sp,&sp,154,154,pp,&hh,nn,accepted_xz));
 puts("PASS sliding beyond 4.5 m and sparse continuous deck paths with expiry");
 /* 49fc: one pose update crossed the overlap of registered spans 5 and 6. */
 sp=(FPSpanSnapshot){54,2,{
 {-567.179138f,-.845535f,-250.540649f,-630.386475f,-.845535f,-280.689026f,4},
 {-563.857971f,-.828133f,-257.503662f,-627.065308f,-.828133f,-287.651978f,4}}};
 for(unsigned k=0;k<6;k++){
    unsigned id=160+k;
    FPSpan connected=sp.spans[1];
    float pose[7]={0,0,0,1,-604.572f,-.845535f,-271.513f},h,n[3];
    if(k==3){sp.spans[1].ay+=1;sp.spans[1].by+=1;}
    if(k==4){sp.spans[1].az-=1;sp.spans[1].bz-=1;}
    for(int j=0;j<(k==1?1:2);j++)
        assert(dinosaur_deck_support(&sp,&sp,id,id,pose,&h,n,accepted_xz));
    assert(dinosaur_contacts[id].span==0);
    dinosaur_contacts[id].tick-=k==2?150:16;
    pose[4]=k==5?-608.256f:-607.256f;pose[5]=-5.147f;pose[6]=-274.636f;
    int held=dinosaur_deck_support(&sp,&sp,id,id,pose,&h,n,accepted_xz);
    if(held!=(k==0))fprintf(stderr,"49fc case %u held=%d\n",k,held);
    assert(held==(k==0));
    if(held)assert(dinosaur_contacts[id].span==1&&fabsf(h+.828133f)<.001f&&
        accepted_xz[0]==pose[4]&&accepted_xz[1]==pose[6]);
    sp.spans[1]=connected;
 }
 puts("PASS 49fc fast overlap, unestablished, delayed, height, gap and relocation");
 /* Rotate the observed 4e31 correction into local deck coordinates. */
 sp=(FPSpanSnapshot){42,1,{{0,-.828f,0,0,-.828f,42,4}}};
 assert(sample(115,3.99f,-.828f,20));
 assert(sample(115,5.96f,-3.7f,20));
 dinosaur_contacts[115].tick-=16;
 assert(sample(115,5.99117f,-3.788f,20)&&accepted_xz[0]<4);
 assert(sample(115,6.1f,-3.788f,20.2f)&&accepted_xz[1]==20.2f);
 assert(!sample(115,7.1f,-4,20.2f));
 assert(sample(116,3.99f,-.828f,20));
 assert(!sample(116,5.99117f,-3.788f,20));
 assert(sample(117,3.99f,-.828f,20)&&sample(117,5.96f,-3.7f,20));
 dinosaur_contacts[117].tick-=150;
 assert(!sample(117,5.99117f,-3.788f,20));
 puts("PASS continuous lip correction across 2 m, stale and unrelated steps, opposite bank and fallback");
 assert(dino_plan_grid_matches(10,10,0,0));
 assert(dino_plan_grid_matches(20,10,20,20));
 assert(!dino_plan_grid_matches(20,10,10,20));
 assert(!dino_plan_grid_matches(20,10,20,10));
 assert(!dino_plan_grid_matches(20,0,20,20));
 assert(!dino_plan_grid_matches(0,10,0,0));
 assert(dino_exit_permitted(1,0,0,1));
 assert(!dino_exit_permitted(0,0,0,1));
 assert(dino_exit_permitted(1,0,1,0)&&!dino_exit_permitted(0,0,1,0));
 assert(!dino_exit_permitted(1,0,0,0)&&dino_exit_permitted(0,1,0,0));
 puts("PASS independent terrain and navigation owners, retained route and blocked unsafe live step");
 FPDinoAdmission req={.actor=42,.world=1,.revision=3,.geometry=987,.count=2,
                      .edge={1,2,3},.points={{1,0,3},{1,0,3.5f}}};
 FPDinoAdmission *live=&dino_admissions[dino_admission_index(42,0)];
 *live=req;live->state=FP_DINO_ADMISSION_SAFE;
 req.geometry=456;
 dino_admissions[dino_admission_index(42,1)]=req;
 assert(live->state==FP_DINO_ADMISSION_SAFE&&live->geometry==987&&dino_same_landing(live,&req));
 req.points[1].z+=.1f;assert(!dino_same_landing(live,&req));
 req=*live;req.revision++;assert(!dino_same_landing(live,&req));
 req=*live;req.world++;assert(!dino_same_landing(live,&req));
 req=*live;req.actor++;assert(!dino_same_landing(live,&req));
 req=*live;req.edge.y+=.001f;assert(!dino_same_landing(live,&req));
 puts("PASS live cursor independent of preparation, landing and identity checks");
 FPDinoAdmission bad={.actor=42,.command=17,.world=1,.revision=4,.checked=100,
    .state=FP_DINO_ADMISSION_DROP,.edge={10,1,22},.max_drop=.5f};
 dino_remember_drop(&bad);assert(!dino_known_drop(&bad,101));
 bad.max_drop=.501f;dino_remember_drop(&bad);
 FPDinoAdmission again=bad;again.geometry=42;again.edge.x+=.24f;
 assert(dino_known_drop(&again,2099)&&!dino_known_drop(&again,2100));
 assert(dino_exit_current(&bad,17,101)&&!dino_exit_current(&bad,18,101));
 assert(!dino_exit_current(&bad,17,2100));
 again.edge.x+=.02f;assert(!dino_known_drop(&again,200));
 again=bad;again.actor+=256;assert(!dino_known_drop(&again,200));
 again=bad;again.world++;assert(!dino_known_drop(&again,200));
 again=bad;again.revision++;assert(!dino_known_drop(&again,200));
 again=bad;again.edge.y+=2;assert(!dino_known_drop(&again,200));
 bad.checked=0xfffffff0u;dino_remember_drop(&bad);assert(dino_known_drop(&bad,10));
 assert(!dino_known_drop(&bad,2200));
 FPSpan choices[]={{30,0,0,30,0,40,4},{0,0,0,0,0,40,4}};
 FPDinoWaterDetour trip={0};float ground=0;
 dinosaur_detour_begin(&trip,31,1,4,(FPDinosaurBankExit){0,0,60});
 trip.first_span=1;
 assert(dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground)&&trip.bank.x==0&&trip.bank.z>40);
 assert(dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground)&&trip.bank.x==0&&trip.bank.z<0);
 assert(dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground)&&trip.bank.x==30);
 assert(dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground)&&trip.bank.x==30);
 assert(!dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground));
 assert(trip.phase==FP_DINO_DETOUR_RETRY&&trip.water.z==60);
 dinosaur_detour_begin(&trip,32,1,4,(FPDinosaurBankExit){0,0,60});
 trip.first_span=1;
 assert(dinosaur_detour_next_bank(&trip,choices,2,test_floor,&ground));
 assert(dinosaur_detour_expect(&trip,44,45));
 FPDinosaurBankExit origin={0,0,20};
 float bank_rows[2][8]={{6,0,20},{0,0,44.25f}},onward_rows[1][8]={{0,0,60}};
 FPDinoPlannedLeg first_leg={origin,bank_rows,sizeof(bank_rows),2};
 FPDinoPlannedLeg second_leg={trip.bank,onward_rows,sizeof(onward_rows),1};
 assert(!dinosaur_detour_accept(&trip,choices,2,1,origin,44,first_leg,45,second_leg,ravine,NULL));
 bank_rows[0][0]=0;bank_rows[0][2]=40;
 assert(!dinosaur_detour_accept(&trip,choices,2,1,origin,44,first_leg,45,second_leg,ravine,NULL));
 assert(!dinosaur_detour_accept(&trip,choices,2,1,origin,43,first_leg,45,second_leg,test_floor,&ground));
 assert(dinosaur_detour_accept(&trip,choices,2,1,origin,44,first_leg,45,second_leg,test_floor,&ground));
 assert(dinosaur_detour_expect_stop(&trip,46)&&dinosaur_detour_stop_consumed(&trip,32,1,4,46));
 assert(!dinosaur_detour_arrived(&trip,trip.bank,1));
 assert(dinosaur_detour_arrived(&trip,trip.bank,0)&&trip.phase==FP_DINO_DETOUR_TO_WATER&&trip.water.z==60);
 puts("PASS rejected cliff shortcut, valid bank path and original destination handoff");
 puts("PASS unsafe exit memory, command isolation, timer wrap, bank order and exhaustion");
 original_dinosaur_water=water;
 sp=(FPSpanSnapshot){1,2,{{0,-.828f,0,0,-.828f,42,4},{0,-.828f,40,0,-.828f,80,4}}};
 /* Exercise safe, unsafe and changed real steps using the movement
    callback's sampling path, including a shallow bank at the exact limit. */
 float flat=-1.328f;
 for(unsigned i=91;i<=94;i++){
    assert(sample(i,3.80f,-.828f,20));
    assert(sample(i,3.92f,-.828f,20));
    assert(dino_landings[i].pending&&dino_landings[i].predicted);
    float floor=i==92?-1.329f:flat;
    dino_sample_landings(&floor,test_floor);
    if(i==94)dino_landings[i].checked-=251;
    int held=sample(i,4.04f,-.828f,i==93?20.08f:20);
    assert(held==(i!=91));
    if(held)assert(accepted_xz[0]<4);
 }
 FPDinosaurContact walker={.x=3.8f,.z=18,.span=0};
 float pass[4]={3.95f,8,20,13},ahead[3]={3.9f,8,22};
 assert(dino_side_candidate(&sp,&walker,pass,ahead));
 assert(pass[0]==3.95f&&pass[1]==8&&pass[2]==20&&pass[3]==13);
 pass[0]=3.95f;ahead[0]=4.1f;assert(!dino_side_candidate(&sp,&walker,pass,ahead));
 ahead[0]=3.9f;sp.spans[2]=(FPSpan){8.25f,-.828f,0,8.25f,-.828f,42,4};
 sp.count=3;assert(!dino_side_candidate(&sp,&walker,pass,ahead));sp.count=2;
 pass[2]=41;ahead[2]=42;assert(!dino_side_candidate(&sp,&walker,pass,ahead));
 pass[2]=20;ahead[2]=22;pass[0]=0;assert(!dino_side_candidate(&sp,&walker,pass,ahead));
 pass[0]=-3.95f;walker.x=-3.8f;ahead[0]=-3.9f;assert(dino_side_candidate(&sp,&walker,pass,ahead));
 assert(pass[0]==-3.95f);
 dino_visits[81]=(FPDinoVisit){.id=81};
 dino_visit_rejection(81,1,1,2,.65f);
 dino_visit_rejection(81,0,1,2,.61f);
 dino_visit_rejection(81,0,1.1f,2,1.2f);
 dino_visit_rejection(81,1,1,3,.8f);
 dino_visit_rejection(337,1,1,3,4.f);
 assert(dino_visits[81].unsafe==4&&dino_visits[81].max_drop==1.2f);
 assert(dino_visits[81].repeated[0]==1&&!dino_visits[81].repeated[1]);
 assert(dino_visits[81].rejected[0]==2&&dino_visits[81].rejected[1]==2);
 puts("PASS native positions unchanged and distinct live and preparation rejections");
 puts("PASS predictive bank check, changed landing, stale sample, exposed sides, seam and exit exclusions");
 dinosaur_contact_reset();
 float xz[]={0,35},w;
 assert(!sample(1,0,-21,35));
 assert(dinosaur_water_on_route(xz,NULL,&w,1));
 assert(!sample(1,0,-1.34f,0));
 assert(sample(1,0,-1.327f,0));
 assert(sample(2,2,-.828f,80));
 for(int i=1;i<=80;i++){
   float y=i<5?-.828f:i==5?-10.8f:i==6?-10.879f:i==7?-11.597f:i<60?-21.163f:-100.f;
   assert(sample(1,0,y,i));assert(sample(2,2,y,80-i));
   if(i==35)check_animation();
   if(i==35)assert(!dinosaur_water_on_route(xz,NULL,&w,1));
 }
 assert(!sample(1,0,-21,30));
 assert(sample(1,0,-.828f,30));
 sp.generation++;assert(sample(1,0,-21,30));
 sp.spans[0].half_width+=.25f;sp.generation++;assert(!sample(1,0,-21,30));
 sp.spans[0].half_width-=.25f;sp.generation++;
 assert(sample(1,0,-.828f,30));dinosaur_contact_reset();assert(!sample(1,0,-21,30));
 check_slide_world();
 assert(sample(1,3.9f,-.828f,30));assert(sample(1,4.1f,-21,30));
 assert(fabsf(accepted_xz[0]-3.99f)<.001f);
 assert(sample(1,4.13f,-21,30.4f));assert(accepted_xz[1]==30.4f);
 assert(sample(1,3.9f,-21,30));
 assert(sample(1,4.1f,-1.329f,30));
 assert(sample(1,4.1f,-1.328f,30));
 float floor_y=-1.328f;
 dino_sample_landings(&floor_y,test_floor);
 assert(!sample(1,4.1f,-1.328f,30));
 assert(sample(8,3.95f,-.828f,30));
 assert(sample(8,3.95f,1.145f,30));
 assert(sample(8,4.05f,-.828f,30));
 dino_sample_landings(NULL,ravine);
 assert(sample(8,4.05f,-.828f,30)&&accepted_xz[0]<4);
 assert(sample(8,4.05f,-.828f,31));
 floor_y=-1.329f;dino_sample_landings(&floor_y,test_floor);
 assert(sample(8,4.05f,-.828f,31)&&accepted_xz[0]<4);
 assert(sample(8,4.05f,-.828f,32));
 floor_y=NAN;dino_sample_landings(&floor_y,test_floor);
 assert(sample(8,4.05f,-.828f,32)&&accepted_xz[0]<4);
 assert(sample(8,4.05f,-.828f,33));
 floor_y=-.828f;dino_sample_landings(&floor_y,test_floor);
 assert(!sample(8,4.05f,-.828f,33));
 puts("PASS terrain sampled landing, deceptive flat pose, unknown terrain, tracked vertical spike and real bank");
 assert(!sample(1,3.9f,-21,30));
 sp.spans[1]=(FPSpan){8.25f,-.828f,0,8.25f,-.828f,42,4};
 assert(sample(3,3.96f,-.828f,30));assert(sample(3,4.02f,-21,30));
 for(int i=0;i<11;i++){
   float x=4.02f+i*.02f;
   assert(sample(3,x,-21,30)&&accepted_xz[0]==x&&dinosaur_contacts[3].span==0);
   float pt[2]={x,30},h,n[3];assert(!dinosaur_water_on_route(pt,NULL,&w,3));
   assert(fp_animation_surface(3,NULL,&h,n,NULL)&&fabsf(h+.828f)<.001f);
 }
 assert(sample(3,4.26f,-21,30)&&dinosaur_contacts[3].span==1);
 for(int i=0;i<11;i++){
   float x=4.24f-i*.02f;
   assert(sample(3,x,-21,30)&&accepted_xz[0]==x&&dinosaur_contacts[3].span==1);
 }
 assert(dino_visits[3].joins==1);
 dino_visit_stage(3,DINO_VISIT_DISPATCH,1,1);
 dino_visit_stage(3,DINO_VISIT_RESULT,0,0);
 dino_visit_stage(3,DINO_VISIT_STREAM,0,1);
 dino_visit_stage(259,DINO_VISIT_STOP,0,0);
 assert(dino_visits[3].queried==1&&dino_visits[3].routed==1&&dino_visits[3].results==1&&
        dino_visits[3].paths==1&&!dino_visits[3].stops);
 dino_visit_goal(3,0,25);dino_visit_goal(3,50,25);
 assert(dino_visits[3].commands==2&&dino_visits[3].on_deck==1);
 puts("PASS continuous native motion through seam both ways, dry animation and one handoff");
 assert(sample(3,3.95f,-21,30));assert(accepted_xz[0]==3.95f);
 sp.spans[1].ax=sp.spans[1].bx=8.5f;
 assert(sample(3,4.18f,-21,30));assert(accepted_xz[0]<4);
 sp.spans[1].ax=sp.spans[1].bx=8.25f;
 sp.spans[1].ay=sp.spans[1].by=-2;
 assert(sample(3,4.18f,-21,30));assert(accepted_xz[0]<4);
 puts("PASS edge slide, 0.500 vs 0.501 m exit, facing seams both directions, wide and vertically separated gaps");
 dinosaur_contact_reset();
 assert(sample(7,0,1.172f,35));assert(sample(7,0,1.172f,35));
 sp.generation++;assert(sample(7,0,-21,35));assert(sample(7,0,-21,36));
 assert(!sample(8,0,-21,35));assert(!sample(9,0,1.25f,35));
 assert(!sample(10,5,1.172f,35));
 dinosaur_load_tick=GetTickCount()-31000;assert(!sample(11,0,1.172f,35));
 assert(!sample(12,0,0,35));assert(sample(12,0,-.828f,35));
 assert(sample(12,0,0,35));assert(sample(12,0,-25,35));
 assert(!sample(12,0,1.25f,35));
 FPSpan a={0,0,0,0,0,10,1},b={1.999f,0,0,1.999f,0,10,1};
 assert(dinosaur_shared_deck(&a,&b,.2f,5,1.5f,5));
 b.ax=b.bx=2.01f;assert(!dinosaur_shared_deck(&a,&b,.2f,5,1.5f,5));
 b.ax=b.bx=1.999f;b.ay=b.by=1;assert(!dinosaur_shared_deck(&a,&b,.2f,5,1.5f,5));
 sp.spans[0]=(FPSpan){-510.9f,-.828f,-300,-510.9f,-.828f,-400,4};
 sp.spans[1]=(FPSpan){-519.105f,-.828f,-300,-519.105f,-.828f,-400,4};
 assert(sample(19,-514.88f,-.828f,-381.05f));
 for(int i=0;i<=10;i++){
    float x=-514.905f-i*.0213f;
    assert(sample(19,x,-.832f,-381.063f-i*.0078f)&&accepted_xz[0]==x);
 }
 assert(dino_visits[19].joins==1&&dino_visits[19].slides==0);
 FPDinosaurBankExit path[]={{-514.99f,0,-381},{-516,0,-381},{-517,0,-381}};
 FPDinosaurBankExit start={-513,0,-381},edge;
 assert(dinosaur_route_exit_from(sp.spans,2,0,start,(const unsigned char *)path,3,sizeof(path[0]),ravine,NULL,&edge,NULL,NULL,NULL)==FP_DINOSAUR_EXIT_SUPPORTED);
 path[2].x=-528;
 assert(dinosaur_route_exit_from(sp.spans,2,0,start,(const unsigned char *)path,3,sizeof(path[0]),ravine,NULL,&edge,NULL,NULL,NULL)==FP_DINOSAUR_EXIT_DROP);
 assert(edge.x< -523);
 sp.spans[1].ax=sp.spans[1].bx=-519.4f;
 assert(dinosaur_route_exit_from(sp.spans,2,0,start,(const unsigned char *)path,3,sizeof(path[0]),ravine,NULL,&edge,NULL,NULL,NULL)==FP_DINOSAUR_EXIT_DROP);
 assert(edge.x> -515);
 puts("PASS waypoint admission across internal seam, external drop and disconnected decks");
 sp.spans[1].ax=sp.spans[1].bx=-519.105f;
 assert(sample(20,-511.328f,-.828f,-362));dinosaur_contacts[20].tick-=1375;
 assert(sample(20,-514.248f,-21.317f,-368.747f));assert(dino_visits[20].resumes==1);
 assert(sample(21,-511, -.828f,-340));dinosaur_contacts[21].tick-=1500;
 assert(sample(21,-520,-21,-346));assert(dinosaur_contacts[21].span==1);
 dinosaur_contacts[21].tick-=2700;assert(!sample(21,-519,-21,-346));
 assert(sample(22,-511,-.828f,-340));dinosaur_contacts[22].tick-=500;
 assert(!sample(22,-520,-21,-346));
 sp.spans[1].ax=sp.spans[1].bx=-519.4f;
 assert(sample(23,-511,-.828f,-340));dinosaur_contacts[23].tick-=1500;
 assert(!sample(23,-520,-21,-346));
 puts("PASS delayed pose, seam, expiry, speed and disconnected rejection");
 check_results();check_recorded_gaps();
 puts("PASS observed 4e00 steps on reconstructed parallel seam");
 puts("PASS narrow join, real gap, vertical gap and tracked bank datum");
 puts("PASS reload offset, repeated poses, republish, exclusions and expiry");
 puts("PASS: continued height across deep terrain, overlap and both directions, dry contact, entry, edge, relocation, rebuild and reset");
}