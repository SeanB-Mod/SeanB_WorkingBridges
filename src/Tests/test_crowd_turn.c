static int reject_growth;
#define WB_ALLOC_SPANS(bytes) (reject_growth?NULL:HeapAlloc(GetProcessHeap(),0,(bytes)))
#include "../guest_height.c"
#include <assert.h>
static unsigned source_cleanup_calls;
static void mock_source_cleanup(void *object){assert(object);source_cleanup_calls++;}
static void check_registry(void){
 static FPSpan source[WB_MAX_SPANS+1];
 for(unsigned i=0;i<WB_MAX_SPANS;i++)source[i]=(FPSpan){4*i,10,0,4*i+4,10,0,2};
 for(unsigned n=1;n<=WB_MAX_SPANS;n++){
  if(n==129||n==257){
   reject_growth=1;
   unsigned before=atomic_load(&span_generation);
   assert(!replace_spans(source,n)&&span_count==n-1&&span_capacity==n-1);
   assert(before==atomic_load(&span_generation)&&spans[n-2].ax==source[n-2].ax);
   reject_growth=0;
  }
  assert(replace_spans(source,n));
  assert(span_count==n&&span_capacity==(n<=128?128:n<=256?256:512));
 }
 assert(!replace_spans(source,513)&&span_count==512);
 assert(replace_spans(NULL,0)&&span_capacity==128);
 puts("PASS registry growth, allocation failure, over-limit and reset");
}
static void check_fixture(void){
 static char bytes[WB_MAX_TOPOLOGY_BYTES];
 const char *files[]={"../out/spans.txt","../out/network.txt"};
 const char *keys[]={"FloatingPathsGuestSpans/v1","FloatingPathsNavigation/v1"};
 for(unsigned i=0;i<2;i++){
  FILE *f=fopen(files[i],"rb");assert(f);
  size_t n=fread(bytes,1,sizeof(bytes),f);
  assert(n>32768&&n<sizeof(bytes)&&!ferror(f));fclose(f);
  bytes[n]=0;bridge_annotation(keys[i],bytes);
 }
 const FPSpanSnapshot *s=cached_spans();float y=-100;
 assert(s->count==512&&cached_span_height(s,511,2050,0,-10,&y)&&y==0);
 assert(guest_graph_count==512&&guest_routes_for(s)->route[511]==1);
 const FPBankGraph*g=bank_layout();
 assert(g->valid&&g->bridges==512&&g->edges==513&&g->nodes==514&&g->curves_valid&&g->widths_valid);
 assert(guest_source_access_candidate(s,2050,0,0xd81ffd0c));
 assert(guest_graph[511].a==512&&guest_graph[511].b==513);
 assert(!guest_route_topology("FP190 TOPOLOGY\nCOUNT 513 global_capacity512\n"));
 assert(guest_graph_count==512);
 float deck=0;
 assert(cached_near_deck(s,2050,0,0,.2f,&deck,NULL)&&deck==0);
 puts("PASS Lua to native 512 spans, final deck support, shared route and adjacent ordinary path");
}
/* Exercise the actual entry point and full park data on a game-sized stack. */
static DWORD WINAPI small_worker(void *arg){
 (void)arg;
 void (*volatile prepare)(void*)=fphv_prepare;
 prepare(NULL);
 check_fixture();
 return 0;
}
int main(int argc,char **argv){
 (void)argv;check_registry();
 spans[0]=(FPSpan){0,10,0,10,5,0,2};
 spans[1]=(FPSpan){10,5,0,10,5,8,2};
 span_count=guest_graph_count=2;
 guest_graph[0]=(FPRouteEdge){spans[0],1,2,1};
 guest_graph[1]=(FPRouteEdge){spans[1],2,3,1};
 invalidate_span_cache();
 const FPSpanSnapshot*s=cached_spans();
 /* Source permission follows only verified bridge cells and preserves other
    classes. A path mask outside the deck or with no native path is ignored. */
 assert(guest_source_access_candidate(s,5,0,0xd81ffd0c));
 assert(!guest_source_access_candidate(s,5,3,0xd81ffd0c));
 assert(!guest_source_access_candidate(s,5,0,0xd81ff90c));
 assert(!guest_source_access_candidate(s,5,0,0xf81ffd0c));
 assert(!guest_source_access_candidate(s,-1,0,0xd81ffd0c));
 /* Exercise the classifier's real staging layout, including a later rebuild
    where the prior published generation already grants guest access. */
 _Alignas(8) unsigned char grid[0x828]={0},frame[0x678]={0},view[16]={0};
 uint32_t published[256]={0},staged[256]={0};
 float cellStep=1.f,origin=-8.f;
 uint32_t dimension=1,index=29; /* Local view index differs from global 141. */
 uintptr_t address=(uintptr_t)published;
 memcpy(grid+0x2ec,&cellStep,4);memcpy(grid+0x2fc,&dimension,4);
 memcpy(grid+0x300,&dimension,4);memcpy(grid+0x3f0,&origin,4);
 memcpy(grid+0x3f8,&origin,4);memcpy(grid+0x4a0,&address,8);
 address=(uintptr_t)grid;memcpy(frame+0x630,&address,8);
 memcpy(frame+0x640,&index,4);address=(uintptr_t)view;memcpy(frame+0x670,&address,8);
 address=(uintptr_t)staged;memcpy(view+8,&address,8);
 const float sample[2]={5,0};
 published[index]=staged[index]=0xd81ffd0c;
 atomic_store(&water_world_active,1);
 restore_guest_source_access(sample,grid,frame);
 assert(staged[index]==0xf81ffd0c&&published[index]==0xd81ffd0c);
 published[index]=0xf81ffd0c;staged[index]=0xd81ffd0c;
 restore_guest_source_access(sample,grid,frame);
 assert(staged[index]==0xf81ffd0c);
 staged[index]=0xd81ff90c;
 restore_guest_source_access(sample,grid,frame);
 assert(staged[index]==0xd81ff90c);
 memcpy(frame+0x70,sample,sizeof(sample));
 staged[index]=0xd81ffd0c;
 original_guest_source_cleanup=mock_source_cleanup;
 guest_source_finalize(frame+0x2f0,frame);
 assert(staged[index]==0xf81ffd0c&&source_cleanup_calls==1);
 staged[index]=0xd81ffd0c;
 guest_source_finalize(frame+0x2f8,frame);
 assert(staged[index]==0xd81ffd0c&&source_cleanup_calls==2);
 atomic_store(&water_world_active,0);

 FPGuestContext a={.owner=0x10000,.row=7,.parent={9,5.5f,0}};
 FPGuestContext b=a;b.row+=8192;
 assert(deck_guest_slot(&a)==deck_guest_slot(&b));
 assert(fabsf(guest_deck_select(s,&a,0,9.4f,1.5f,0,0)-5.3f)<.001f);
 assert(fabsf(guest_deck_select(s,&b,0,9.4f,1.5f,0,0)-5.3f)<.001f);
 a.parent[0]=9.4f;a.parent[1]=5.3f;a.parent[2]=1.5f;
 FPGuestContext alone=a;alone.row++;
 alone.parent[0]=9;alone.parent[1]=5.5f;alone.parent[2]=0;
 assert(fabsf(guest_deck_select(s,&alone,0,9.4f,1.5f,0,0)-5.3f)<.001f);
 memcpy(alone.parent,a.parent,sizeof(a.parent));
 float no_collision=guest_deck_select(s,&alone,0,10,2.9f,0,0);
 float result=guest_deck_select(s,&a,0,10,2.9f,0,0);
 assert(result==5 && no_collision==5);
 assert(deck_guest_read(&b,deck_guest_slot(&b)).valid);
 FPGuestContext under=a;under.row+=2*8192;under.parent[1]=0;
 assert(guest_deck_select(s,&under,0,10,2.9f,0,5)==0);
 b.parent[0]=9.4f;b.parent[1]=5.3f;b.parent[2]=1.5f;
 guest_graph[1].a=77;atomic_fetch_add(&guest_graph_revision,1);
 assert(guest_deck_select(s,&b,0,10,2.9f,0,0)!=5);
 assert(guest_deck_select(s,&a,0,20,20,0,0)==0);
 assert(deck_guest_read(&b,deck_guest_slot(&b)).valid);
 atomic_fetch_add(&guest_graph_world,1);
 assert(!deck_guest_read(&b,deck_guest_slot(&b)).valid);
 if(argc>1){
  HANDLE worker=CreateThread(NULL,128*1024,small_worker,NULL,STACK_SIZE_PARAM_IS_A_RESERVATION,NULL);
  assert(worker && WaitForSingleObject(worker,15000)==WAIT_OBJECT_0);
  DWORD result=1;
  assert(GetExitCodeThread(worker,&result)&&result==0);
  CloseHandle(worker);
  puts("PASS 128 KiB game worker stack");
 }
 puts("PASS independent turn heights, underpass, departure and world reset");
 return 0;
}
