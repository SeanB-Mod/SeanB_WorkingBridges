/* Correct the pending horizontal step at the point where the engine commits
   it. Five branches use stack vectors and two use XMM7. Retain the native
   speed, vertical component and destination. Frame pointers expire on return. */
#include "guest_step_layout.h"
__declspec(dllexport) atomic_uint bank_steps,bank_step_reasons[8],bank_step_sites[7];
typedef struct {
    atomic_uint ready;unsigned world,site,row;
    uint64_t entity,goal;
    float old_x,old_z,native_x,native_z,corrected_x,corrected_z,delta,distance;
} FPBankStepEvidence;
_Static_assert(sizeof(FPBankStepEvidence)==64,"Pending-step evidence layout");
__declspec(dllexport) FPBankStepEvidence bank_step_evidence[64];
__declspec(dllexport) atomic_uint bank_step_evidence_count;
static _Thread_local unsigned gyro_step_reason;
static int bank_pending_step(uintptr_t caller,const void*path,void*frame,float*register_position,float delta,const float*native_velocity,const float*corrected_velocity){
    int site=-1;
    for(unsigned i=0;i<7;i++)if(caller==guest_context_base+fp_sites[33+i]+5){site=(int)i;break;}
    if(site<0){gyro_step_reason=1;atomic_fetch_add(&bank_step_reasons[0],1);return 0;}
    atomic_fetch_add(&bank_step_sites[site],1);
    float*pending=bank_step_offsets[site]?(float*)((char*)frame+bank_step_offsets[site]):register_position;
    if(!pending){gyro_step_reason=3;atomic_fetch_add(&bank_step_reasons[2],1);return 0;}
    float x=read_float(path,0x34),z=read_float(path,0x3c),nx=pending[0],nz=pending[2];
    if(!isfinite(delta)||delta<=0||delta>.25f){
        /* A stale field can clamp to another tile even with zero movement
           time. Preserve the paused position without advancing or refreshing. */
        if(delta==0&&bank_transit_steering&&(!isfinite(nx)||!isfinite(nz)||hypotf(nx-x,nz-z)>.05f)){
            pending[0]=x;pending[2]=z;if(site==1)*((unsigned char*)frame+0x838)=0;atomic_fetch_add(&bank_arrival_blocked,1);
        }
        gyro_step_reason=2;atomic_fetch_add(&bank_step_reasons[1],1);return 0;
    }
    if((!isfinite(nx)||!isfinite(nz))&&!bank_arrival_guard){gyro_step_reason=4;atomic_fetch_add(&bank_step_reasons[3],1);return 0;}
    float corrected_speed=hypotf(corrected_velocity[0],corrected_velocity[1]);
    if(!isfinite(corrected_speed)||corrected_speed<.001f){gyro_step_reason=7;atomic_fetch_add(&bank_step_reasons[6],1);return 0;}
    /* FP195: the old field's proposed distance collapses at tile boundaries.
       Advance active bridge travel using preferred native walk speed and
       native frame delta, rather than preserving that collapsing distance. */
    float distance=corrected_speed*delta;
    if(!isfinite(distance)||distance>1.f){gyro_step_reason=5;atomic_fetch_add(&bank_step_reasons[4],1);return 0;}
    if(bank_arrival_guard&&site==1&&isfinite(nx)&&isfinite(nz)&&hypotf(nx-x,nz-z)<=fmaxf(.05f,distance*1.5f+.02f)&&hypotf(nx-bank_arrival_x,nz-bank_arrival_z)<=2.f){
        gyro_step_reason=9;atomic_fetch_add(&bank_arrival_passed,1);bank_transit_steering=0;return 0;
    }
    if(bank_arrival_guard)atomic_fetch_add(&bank_arrival_blocked,1);
    if(bank_transit_steering)distance=fminf(distance,bank_step_limit);
    if(!isfinite(distance)||distance>1.f){gyro_step_reason=5;atomic_fetch_add(&bank_step_reasons[4],1);return 0;}
    float cx=x+corrected_velocity[0]/corrected_speed*distance,cz=z+corrected_velocity[1]/corrected_speed*distance;
    /* Preserve the full native sideways pending step, including the part
       already represented by native velocity. Reject tile snaps and bound every change
       to the selected edge's walking width and this frame's travel distance. */
    if(bank_lateral_valid&&native_velocity&&isfinite(native_velocity[0])&&isfinite(native_velocity[1])&&isfinite(nx)&&isfinite(nz)&&hypotf(nx-x,nz-z)<=distance*1.5f+.02f){
        float side=(nx-x)*bank_lateral_nx+(nz-z)*bank_lateral_nz;
        side=fmaxf(-distance,fminf(distance,side))*bank_lateral_native_weight;cx+=side*bank_lateral_nx;cz+=side*bank_lateral_nz;
        float offset=(cx-bank_lateral_x)*bank_lateral_nx+(cz-bank_lateral_z)*bank_lateral_nz;
        float excess=offset-fmaxf(-bank_lateral_radius,fminf(bank_lateral_radius,offset));cx-=excess*bank_lateral_nx;cz-=excess*bank_lateral_nz;
        float travel=hypotf(cx-x,cz-z);if(travel>distance&&travel>.00001f){cx=x+(cx-x)*distance/travel;cz=z+(cz-z)*distance/travel;}
    }
    /* Mutation is limited to the already-computed, same-frame position
       consumed by the original state/transform commits after this call. */
    pending[0]=cx;pending[2]=cz;atomic_fetch_add(&bank_steps,1);
    float dot=(nx-x)*corrected_velocity[0]+(nz-z)*corrected_velocity[1];
    if(dot<distance*corrected_speed*.95f&&atomic_load(&bank_step_evidence_count)<64){
        unsigned i=atomic_fetch_add(&bank_step_evidence_count,1);
        if(i<64){
            FPBankStepEvidence*e=&bank_step_evidence[i];e->world=atomic_load(&guest_graph_world);e->site=(unsigned)site;
            e->row=read_u32(path,0x2c);e->entity=read_pointer((const char*)path-16,0);e->goal=read_pointer(path,0xd0);
            e->old_x=x;e->old_z=z;e->native_x=nx;e->native_z=nz;e->corrected_x=cx;e->corrected_z=cz;e->delta=delta;e->distance=distance;
            atomic_store_explicit(&e->ready,1,memory_order_release);
        }
    }
    if(bank_transit_steering&&site==1)*((unsigned char*)frame+0x838)=0;
    int accepted=bank_refresh_exit((unsigned)site,path,frame,pending);
    if(site==1&&bank_transit_steering)bank_transit_commit(&bank_exit,accepted);
    return 1;
}
