/* At a true bridge->bank exit, perform the native state's existing
   resolve/clear/PeopleOnPath request sequence once. No final goal/channel edit.
   No speculative completion flag: discard only the old field's completion bit
   after a successful replacement, so native cannot consume stale evidence. */
typedef unsigned char (*FPBankResolve)(void*,const float*,unsigned char,unsigned char,void*,float*,uint64_t*,unsigned char);
typedef void (*FPBankClear)(void*);
typedef void (*FPBankWalk)(void*,uint64_t,void*,const void*,const float*);
static FPBankResolve bank_resolve;
static FPBankClear bank_clear;
static FPBankWalk bank_walk;
__declspec(dllexport) atomic_uint bank_exit_attempts,bank_exit_refreshed,bank_exit_rejected[5];
typedef struct {atomic_uint ready;unsigned result;uint64_t entity,goal,endpoint,old_key,new_key;float x,z;unsigned terminal;uint64_t candidate_goal;unsigned descriptor[3];float query_y;} FPBankExitEvidence;
_Static_assert(sizeof(FPBankExitEvidence)==88,"Exit evidence layout");
__declspec(dllexport) FPBankExitEvidence bank_exit_evidence[64];
__declspec(dllexport) atomic_uint bank_exit_evidence_count;
static int bank_refresh_exit(unsigned site,const void*path,void*frame,const float*pending){
    FPBankExit e=bank_exit;
    if(site!=1||e.path!=path||!e.actor||!e.context||!frame||!bank_resolve||!bank_clear||!bank_walk)return 0;
    float dx=pending[0]-e.x,dz=pending[2]-e.z;
    float forward=dx*e.ux+dz*e.uz,lateral=dx*e.uz-dz*e.ux;
    if(!e.terminal&&(!isfinite(forward)||!isfinite(lateral)||forward<.5f||forward>3.f||fabsf(lateral)>1.25f))return 0;
    if(!e.terminal&&e.actor->exit_endpoint==e.endpoint&&e.actor->exit_goal==e.goal)return 0;
    /* One attempt per endpoint/goal/traversal, including rejected queries. */
    e.actor->exit_endpoint=e.endpoint;e.actor->exit_goal=e.goal;
    atomic_fetch_add(&bank_exit_attempts,1);
    uint64_t old_key=read_pointer(path,0x40),goal=e.goal;
    _Alignas(16) unsigned char descriptor[16]={0};unsigned invalid=UINT32_MAX;memcpy(descriptor,&invalid,4);
    _Alignas(16) float position[4]={pending[0],pending[1],pending[2],0},offset[4]={0};
    unsigned result=0;
    unsigned char profile=*((const unsigned char*)path+0xc4);
    void*manager=(void*)read_pointer(e.context,0xd0);
    if(!manager||!bank_resolve(manager,position,profile,0,descriptor,offset,&goal,0))result=1;
    else if(goal!=e.goal)result=2;
    else if(read_u32(descriptor,0)==UINT32_MAX)result=3;
    else for(unsigned i=0;i<4;i++)if(!isfinite(offset[i])||fabsf(offset[i])>100000)result=4;
    if(!result){
        bank_clear((char*)path+0x78);
        bank_walk((void*)e.context,e.actor->entity,(void*)path,descriptor,offset);
        /* RBP+838 is the original field's result at the one audited branch.
           Its descriptor/key has just been replaced; clear stale completion. */
        *((unsigned char*)frame+0x838)=0;
        atomic_fetch_add(&bank_exit_refreshed,1);
    }else atomic_fetch_add(&bank_exit_rejected[result],1);
    if(atomic_load(&bank_exit_evidence_count)<64){
        unsigned i=atomic_fetch_add(&bank_exit_evidence_count,1);
        if(i<64){FPBankExitEvidence*v=&bank_exit_evidence[i];v->result=result;v->entity=e.actor->entity;v->goal=e.goal;v->endpoint=e.endpoint;
            v->old_key=old_key;v->new_key=read_pointer(path,0x40);v->x=pending[0];v->z=pending[2];v->terminal=e.terminal;v->candidate_goal=goal;memcpy(v->descriptor,descriptor,12);v->query_y=position[1];atomic_store_explicit(&v->ready,1,memory_order_release);}
    }
    return result==0;
}
