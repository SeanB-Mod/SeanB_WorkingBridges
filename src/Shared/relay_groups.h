/* Fallback only. Keep the existing unwind tables and code together in our
   DLL. Group callers by address reach, since guest, vehicle and dinosaur
   sites are interleaved. Each site gets a fixed slot in one of two pages.
   Neither page is published until every relative branch has been checked. */
#define FP_GROUP_BYTES 4096u
#define FP_SLOT_BYTES 16u
_Static_assert(FP_SITE_COUNT*FP_SLOT_BYTES<=FP_GROUP_BYTES,"relay slot overflow");

static void release_relay_groups(void){
    for(unsigned k=0;k<2;k++)if(relay_groups[k]){
        VirtualFree(relay_groups[k],0,MEM_RELEASE);
        relay_groups[k]=NULL;
    }
}
static int group_reachable(uintptr_t base,uintptr_t page,unsigned i){
    int64_t delta=(int64_t)page+i*FP_SLOT_BYTES-((int64_t)base+fp_sites[i]+5);
    return delta>=INT32_MIN && delta<=INT32_MAX;
}
static int group_for_site(uintptr_t base,unsigned i){
    for(int k=0;k<2;k++)
        if(relay_groups[k] && group_reachable(base,(uintptr_t)relay_groups[k],i))return k;
    return -1;
}
static int groups_cover_all(uintptr_t base){
    for(unsigned i=0;i<FP_SITE_COUNT;i++)
        if(!fp_pointer_site(i) && group_for_site(base,i)<0)return 0;
    return 1;
}
/* The shared interval has already been exhausted. Search each narrow
   outer band from the inside out, maximizing the number of sites served.
   Skip whole occupied regions and never claim another allocator's pages. */
static unsigned char *reserve_band(uintptr_t start,uintptr_t end,uintptr_t step,int down){
    if(start>end)return NULL;
    uintptr_t at=down?end:start;
    for(unsigned n=0;n<1024 && at>=start && at<=end;n++){
        MEMORY_BASIC_INFORMATION m={0};
        startup_queries++;
        if(!FP_RELAY_QUERY((void*)at,&m,sizeof(m)))break;
        uintptr_t first=(uintptr_t)m.BaseAddress;
        if(first>at || m.RegionSize>UINTPTR_MAX-first)break;
        uintptr_t next=first+m.RegionSize;
        if(next<=at)break;
        if(m.State==MEM_FREE && next-at>=FP_GROUP_BYTES){
            startup_allocations++;
            void *p=FP_RELAY_RESERVE((void*)at,FP_GROUP_BYTES,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
            if(p==(void*)at)return p;
            if(p)VirtualFree(p,0,MEM_RELEASE);
            if(down){if(at==start)break;at-=step;}
            else {if(at==end)break;at+=step;}
        }else if(down){
            if(first<=start)break;
            at=(first-1)&~(step-1);
        }else{
            if(next>end)break;
            at=(next+step-1)&~(step-1);
        }
    }
    return NULL;
}
static void *reserve_relay_groups(uintptr_t base,uintptr_t low,uintptr_t high,
                                  uintptr_t step,uintptr_t minimum,uintptr_t last){
    int64_t smallest=INT64_MAX,largest=0;
    for(unsigned i=0;i<FP_SITE_COUNT;i++)if(!fp_pointer_site(i)){
        int64_t origin=(int64_t)base+fp_sites[i]+5-i*FP_SLOT_BYTES;
        if(origin<smallest)smallest=origin;
        if(origin>largest)largest=origin;
    }
    int64_t left=smallest+INT32_MIN,right=largest+INT32_MAX;
    uintptr_t begin=left<(int64_t)minimum?minimum:(uintptr_t)left;
    uintptr_t end=right>(int64_t)last?last:(uintptr_t)right;
    begin=(begin+step-1)&~(step-1);end&=~(step-1);
    if(low>minimum)relay_groups[0]=reserve_band(begin,low-step,step,1);
    if(!groups_cover_all(base) && high<last)
        relay_groups[1]=reserve_band(high+step,end,step,0);
    if(!groups_cover_all(base)){release_relay_groups();return NULL;}
    relay_source="grouped-DLL-pages";relay_address=(uintptr_t)owned_relay;
    return owned_relay;
}
static uintptr_t relay_destination(uintptr_t base,unsigned char *relay,unsigned i){
    if(!relay_groups[0]&&!relay_groups[1])return (uintptr_t)relay+fp_relay_offset(i);
    int k=group_for_site(base,i);
    return k<0?0:(uintptr_t)(relay_groups[k]+i*FP_SLOT_BYTES);
}
static int finish_relay_groups(uintptr_t base,unsigned char *relay){
    if(!relay_groups[0]&&!relay_groups[1])return 1;
    if(!groups_cover_all(base))return 0;
    for(unsigned i=0;i<FP_SITE_COUNT;i++)if(!fp_pointer_site(i)){
        unsigned char *slot=(unsigned char*)relay_destination(base,relay,i);
        uintptr_t target=(uintptr_t)(relay+fp_relay_offset(i));
        /* Same register-preserving absolute jump as the queue continuations. */
        memcpy(slot,absolute_jump,sizeof(absolute_jump));
        memcpy(slot+sizeof(absolute_jump),&target,sizeof(target));
    }
    for(unsigned k=0;k<2;k++)if(relay_groups[k]){
        DWORD old;
        if(!VirtualProtect(relay_groups[k],FP_GROUP_BYTES,PAGE_EXECUTE_READ,&old) ||
           !FlushInstructionCache(GetCurrentProcess(),relay_groups[k],FP_GROUP_BYTES))return 0;
    }
    return 1;
}
