#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <assert.h>
static uintptr_t allowed[2];
static int restricted;
static SIZE_T test_query(void *p,MEMORY_BASIC_INFORMATION *m,SIZE_T size){
    if(!restricted)return VirtualQuery(p,m,size);
    uintptr_t a=(uintptr_t)p;
    m->BaseAddress=p;m->RegionSize=65536;
    m->State=(a==allowed[0]||a==allowed[1])?MEM_FREE:MEM_RESERVE;
    if(m->State!=MEM_FREE){
        uintptr_t next=a+0x10000000;
        for(int k=0;k<2;k++)if(allowed[k]>a&&allowed[k]<next)next=allowed[k];
        m->RegionSize=next-a;
    }
    return sizeof(*m);
}
#define FP_RELAY_QUERY test_query
#define FP_RELAY_RESERVE VirtualAlloc
#define FP_RELAY_RESOLVE() (restricted?NULL:resolve_relay_allocator())
#include "../guest_height.c"
static void verify(uintptr_t base,unsigned char *r){
    unsigned used[2]={0};
    assert(r);
    assert(finish_relay_groups(base,r));
    for(unsigned i=0;i<FP_SITE_COUNT;i++)if(!fp_pointer_site(i)){
        uintptr_t dest=relay_destination(base,r,i);
        int64_t delta=(int64_t)dest-(int64_t)(base+fp_sites[i]+5);
        assert(delta>=INT32_MIN&&delta<=INT32_MAX);
        if(r==owned_relay && (relay_groups[0]||relay_groups[1])){
            int k=group_for_site(base,i);
            assert(k>=0);used[k]++;
            uintptr_t target=0;
            assert(!memcmp((void*)dest,absolute_jump,6));
            memcpy(&target,(void*)(dest+6),8);
            assert(target==(uintptr_t)(r+fp_relay_offset(i)));
            MEMORY_BASIC_INFORMATION m;
            assert(VirtualQuery((void*)dest,&m,sizeof(m))&&m.Protect==PAGE_EXECUTE_READ);
        }else assert(dest==(uintptr_t)(r+fp_relay_offset(i)));
    }
    if(relay_groups[0]&&relay_groups[1])assert(used[0]&&used[1]);
    free_guest_relay(r);
    assert(!relay_groups[0]&&!relay_groups[1]);
}
int main(void){
    uintptr_t base=0x140000000ULL,lo,hi,step=65536;
    assert(relay_interval(base,step,&lo,&hi));
    assert(lo<0xc3260000 && hi==0x1c0310000ULL);
    printf("usable range %llx..%llx\n",(unsigned long long)lo,(unsigned long long)hi);
    assert(!relay_interval(base,0,&lo,&hi));
    assert(!relay_interval(UINTPTR_MAX,step,&lo,&hi));
    assert(relay_interval(base,step,&lo,&hi));
    verify(base,allocate_relay(base));
    restricted=1;
    /* Use a synthetic game base well away from the test executable. */
    base=0x10140000000ULL;
    assert(relay_interval(base,step,&lo,&hi));
    allowed[0]=lo;
    unsigned char *r=allocate_relay(base);
    assert((uintptr_t)r==lo);verify(base,r);
    allowed[0]=lo-step;
    assert(!allocate_relay(base)&&GetLastError()==ERROR_NOT_ENOUGH_MEMORY);
    assert(!relay_groups[0]&&!relay_groups[1]);
    allowed[1]=hi+step;
    for(int j=0;j<8;j++){
        r=allocate_relay(base);
        assert(r==owned_relay&&relay_groups[0]&&relay_groups[1]);
        verify(base,r);
    }
    allowed[0]=0;assert(!allocate_relay(base)&&!relay_groups[1]);
    allowed[1]=0;assert(!allocate_relay(base)&&!relay_groups[0]&&!relay_groups[1]);
    allowed[0]=lo-0x1000000;allowed[1]=hi+0x1000000;
    assert(!allocate_relay(base)&&!relay_groups[0]&&!relay_groups[1]);
    puts("PASS direct, expanded, split, incomplete, exhausted, cleanup and retry");
    return 0;
}
