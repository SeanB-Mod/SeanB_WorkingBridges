#include "../guest_height.c"
#include <assert.h>
static unsigned source_cleanup_calls;
static void mock_source_cleanup(void *object){assert(object);source_cleanup_calls++;}
int main(void){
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
 puts("PASS independent turn heights, underpass, departure and world reset");
 return 0;
}
