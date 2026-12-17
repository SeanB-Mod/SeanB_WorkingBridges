/* Caller-scoped regional solver diagnostic. All nine arguments forwarded. */
typedef uintptr_t (*FPRegionalReach)(void*,unsigned,float,const void*,const void*,unsigned,unsigned char,void*,void*);
static FPRegionalReach original_regional_reach;
static volatile LONG regional_reach_notes;
static _Atomic uint64_t guest_regional_budget;
static void observe_guest_regional(unsigned profile,const void*a,const void*b,
                                    unsigned mode,uintptr_t result,const void*output){
 if(profile!=14)return;
 unsigned world=atomic_load(&guest_graph_world);
 uint64_t old=atomic_load(&guest_regional_budget),next;
 do{
  unsigned count=(unsigned)(old>>32)==world?(unsigned)old:0;
  if(count>=32)return;
  next=((uint64_t)world<<32)|(count+1);
 }while(!atomic_compare_exchange_weak(&guest_regional_budget,&old,next));
 uint64_t na=UINT64_MAX,nb=UINT64_MAX,outputs=UINT64_MAX;
 if(ranger_readable(a,8))memcpy(&na,a,8);
 if(ranger_readable(b,8))memcpy(&nb,b,8);
 if(ranger_readable(output,8))memcpy(&outputs,output,8);
 char line[260];
 snprintf(line,sizeof(line),"GUEST REGIONAL world=%u mode=%u inputA=%llu inputB=%llu result=%llx output=%llx\r\n",
          world,mode,(unsigned long long)na,(unsigned long long)nb,
          (unsigned long long)result,(unsigned long long)outputs);
 startup_log_line(line);
}

static uintptr_t observe_regional_reach(void *owner,unsigned profile,float limit,const void *a,const void *b,unsigned mode,unsigned char option,void *scratch,void *output){
 uintptr_t result=original_regional_reach(owner,profile,limit,a,b,mode,option,scratch,output);
 observe_guest_regional(profile,a,b,mode,result,output);
 if(profile!=16)return result;
 LONG sample=InterlockedIncrement(&regional_reach_notes);if(sample>32)return result;
 uint64_t na=UINT64_MAX,nb=UINT64_MAX;if(ranger_readable(a,8))memcpy(&na,a,8);if(ranger_readable(b,8))memcpy(&nb,b,8);
 char line[1000];snprintf(line,sizeof(line),"FP134 REGIONAL sample=%ld profile=%u limit=%.6g mode=%u option=%u inputA=%llu inputB=%llu;original unchanged\r\n",sample,profile,limit,mode,(unsigned)option,(unsigned long long)na,(unsigned long long)nb);startup_log_line(line);
 if(ranger_readable(output,0x48))for(unsigned k=0;k<2;k++){
  unsigned offset=k?0x30:0x10,unit=k?4:1;uint64_t count=read_pointer(output,offset),capacity=read_pointer(output,offset+16);uintptr_t data=read_pointer(output,offset+8);
  count&=UINT64_C(0x3fffffffffffffff);int valid=count<=64&&count<=capacity&&capacity<=1048576&&(!count||ranger_readable((void*)data,(size_t)count*unit));
  size_t used=(size_t)snprintf(line,sizeof(line),"FP134 OUTPUT sample=%ld vector_offset=%x valid=%u count=%llu raw=",sample,offset,valid,(unsigned long long)count);
  if(valid&&count){unsigned char copy[256];memcpy(copy,(void*)data,(size_t)count*unit);for(unsigned j=0;j<count*unit;j++){snprintf(line+used,3,"%02x",copy[j]);used+=2;}}
  memcpy(line+used,"\r\n",3);startup_log_line(line);
 }
 return result;
}
