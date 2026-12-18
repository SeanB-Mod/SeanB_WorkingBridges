#include <assert.h>
#include <stdio.h>
#include "../Shared/bridge_math.h"
#include "../Dinosaur/dino_region_deck.h"
static unsigned dino_region_permissions(const FPSpan *p,float x,float z,float slope,const float limits[3]){
    float y;
    return dino_region_inside(p,x,z,&y)?dino_region_grade(p,slope,limits):0;
}

int main(void){
 FPSpan deck={0,1,0,0,1,80,5};float y;
 float limits[]={.7f,.5f,.3f};
 assert(dino_region_permissions(&deck,0,40,1,limits)==0xe0);
 assert(dino_region_permissions(&deck,-4.5f,30,.4f,limits)==0x80);
 assert(dino_region_permissions(&deck,4.5f,30,.6f,limits)==0xc0);
 assert(!dino_region_permissions(&deck,4.51f,30,2,limits));
 assert(!dino_region_permissions(&deck,0,30,0,limits));
 assert(!dino_region_inside(&deck,0,-.01f,&y));
 assert(!dino_region_inside(&deck,0,80.01f,&y));
 assert(!dino_region_inside(&deck,NAN,10,&y));
 assert(dino_region_inside(&deck,0,0,&y)&&y==1);
 assert(dino_region_inside(&deck,0,80,&y)&&y==1);
 deck.by=81;assert(!dino_region_permissions(&deck,0,40,2,limits));
 FPSpan spans[]={{-513.99f,-.83f,-307.77f,-519.53f,-.83f,-386.95f,4},
 {-567.179f,-.83f,-250.541f,-630.386f,-.83f,-280.689f,4}};
 for(int n=0;n<2;n++){
 FPSpan p=spans[n];float dx=p.bx-p.ax,dz=p.bz-p.az,len=hypotf(dx,dz);
 for(int i=1;i<100;i++)for(int lane=-3;lane<=3;lane++){
 float x=p.ax+dx*i/100-lane*dz/len,z=p.az+dz*i/100+lane*dx/len;
 assert(dino_region_permissions(&p,x,z,2,limits)==0xe0);
 }}
 FPSpan pair[]={{0,1,0,0,1,80,4},{8.25f,1,80,8.25f,1,0,4}};
 for(int i=0;i<=125;i++){
    float x=3.5f+i*.01f;
    assert(dino_region_connected(pair,2,0,x,40,&y)||dino_region_connected(pair,2,1,x,40,&y));
 }
 assert(!dino_region_connected(pair,2,0,-3.51f,40,&y));
 assert(!dino_region_connected(pair,2,0,4.1f,-.01f,&y));
 pair[1].ay=pair[1].by=1.5f;assert(!dino_region_connected(pair,2,0,4.1f,40,&y));
 pair[1].ay=pair[1].by=1;pair[1].ax=pair[1].bx=8.36f;
 assert(!dino_region_connected(pair,2,0,4.1f,40,&y));
 puts("PASS contiguous navigation across facing joins, outer margins, bank ends, gap and height rejection");
 puts("Deck classification geometry and slope checks passed");
}