#include "../guest_height.c"
#include <assert.h>
int main(void){
 spans[0]=(FPSpan){0,10,0,10,5,0,2};
 spans[1]=(FPSpan){10,5,0,10,5,8,2};
 span_count=guest_graph_count=2;
 guest_graph[0]=(FPRouteEdge){spans[0],1,2,1};
 guest_graph[1]=(FPRouteEdge){spans[1],2,3,1};
 invalidate_span_cache();
 const FPSpanSnapshot*s=cached_spans();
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
