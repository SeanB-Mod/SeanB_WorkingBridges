/* Observe native wandering decisions and their result handoff. */
typedef unsigned char (*FPDinoWanderEval)(void *,const void *,const void *,uint64_t,
                                          unsigned,void *);
static FPDinoWanderEval stock_dino_wander_eval;

static unsigned char dino_observe_wander_goals(void *node,const void *request,const void *goals,
                                                uint64_t actor,unsigned row,void *state){
    static atomic_uint samples,entry_reported,reason_reported;
    unsigned reason=1;
    size_t size=0;
    if(!atomic_exchange(&entry_reported,1))startup_log_line("DINOSAUR WANDER evaluator entered\r\n");
    unsigned count=0,available=0;
    unsigned bank_count[sizeof(((FPSpanSnapshot *)0)->spans)/sizeof(FPSpan)][2]={0};
    unsigned bank_available[sizeof(bank_count)/sizeof(bank_count[0])][2]={0};
    unsigned span_count=0;
    float min_x=INFINITY,max_x=-INFINITY,min_z=INFINITY,max_z=-INFINITY;
    if(actor&&atomic_load(&water_world_active)&&atomic_load(&samples)<12&&
       readable(request,8)&&readable(goals,0x30)){
        reason=2;
        const void *object=(const void *)read_pointer(request,0);
        if(readable(object,0x20)){
            reason=3;
            size=read_pointer(object,0x10);
            const unsigned char *allowed=(const unsigned char *)read_pointer(object,0x18);
            const unsigned char *positions=(const unsigned char *)read_pointer(goals,0x28);
            if(size&&size<=4096&&readable(allowed,size)&&
               readable(positions,size*32)){
                reason=4;
                const FPSpanSnapshot *snapshot=cached_spans();
                span_count=snapshot->count;
                for(size_t i=0;i<size;i++){
                    FPDinosaurBankExit point;
                    memcpy(&point,positions+i*32+16,sizeof(point));
                    if(!isfinite(point.x)||!isfinite(point.z))continue;
                    count++;
                    available+=allowed[i]!=0;
                    min_x=fminf(min_x,point.x);
                    max_x=fmaxf(max_x,point.x);
                    min_z=fminf(min_z,point.z);
                    max_z=fmaxf(max_z,point.z);
                    for(unsigned span=0;span<span_count;span++){
                        const FPSpan *bridge=&snapshot->spans[span];
                        float dx=bridge->bx-bridge->ax,dz=bridge->bz-bridge->az;
                        float length=hypotf(dx,dz);
                        if(!isfinite(length)||length<12.f)continue;
                        float along=((point.x-bridge->ax)*dx+(point.z-bridge->az)*dz)/length;
                        unsigned end=along>=length;
                        if(!end&&along>0.f)continue;
                        float x=end?bridge->bx:bridge->ax,z=end?bridge->bz:bridge->az;
                        if(hypotf(point.x-x,point.z-z)>20.f)continue;
                        bank_count[span][end]++;
                        bank_available[span][end]+=allowed[i]!=0;
                    }
                }
            }
        }
    }
    if(!count&&atomic_load(&samples)<12){
        unsigned bit=1u<<reason;
        if(!(atomic_fetch_or(&reason_reported,bit)&bit)){
            char line[150];
            snprintf(line,sizeof(line),"DINOSAUR WANDER skipped stage=%u actor=%llx active=%u size=%zu\r\n",
                     reason,(unsigned long long)actor,atomic_load(&water_world_active),size);
            startup_log_line(line);
        }
    }
    unsigned char result=stock_dino_wander_eval(node,request,goals,actor,row,state);
    if(count&&atomic_fetch_add(&samples,1)<12){
        char line[240];
        snprintf(line,sizeof(line),"DINOSAUR WANDER GOALS actor=%llx count=%u available=%u "
                 "bounds=%.2f,%.2f..%.2f,%.2f result=%u\r\n",
                 (unsigned long long)actor,count,available,min_x,min_z,max_x,max_z,(unsigned)result);
        startup_log_line(line);
        for(unsigned span=0;span<span_count;span++){
            if(!bank_count[span][0]&&!bank_count[span][1])continue;
            snprintf(line,sizeof(line),"DINOSAUR WANDER BANKS actor=%llx span=%u "
                     "A=%u/%u B=%u/%u (available/total)\r\n",
                     (unsigned long long)actor,span,bank_available[span][0],bank_count[span][0],
                     bank_available[span][1],bank_count[span][1]);
            startup_log_line(line);
        }
    }
    return result;
}

typedef uintptr_t (*FPDinoReplaceMovement)(void *,uint64_t,const void *,unsigned char,
                                            const void *,const void *,unsigned,unsigned char);
static FPDinoReplaceMovement stock_dino_replace_movement;

typedef struct {uint64_t actor,command; const void *controller; unsigned source;} FPDinoResultSeen;
static FPDinoResultSeen dino_result_seen[256];

#include "../dinosaur_visit_result.h"
static uintptr_t dino_observe_result_handoff(void *controller,uint64_t actor,const void *result,
                                            unsigned char status,const void *goal,const void *points,
                                            unsigned profile,unsigned char option){
    uintptr_t caller=(uintptr_t)__builtin_return_address(0)-guest_context_base;
    unsigned source=caller==wb_refs[323]?1:caller==wb_refs[325]?2:caller==wb_refs[303]?3:0;
    if(source&&atomic_load(&water_world_active)){
        static atomic_uint reported;
        unsigned bit=1u<<source;
        if(!(atomic_fetch_or(&reported,bit)&bit)){
            char line[120];
            snprintf(line,sizeof(line),"DINOSAUR RESULT HANDLER source=%u actor=%llx has_result=%d\r\n",
                     source,(unsigned long long)actor,result!=NULL);
            startup_log_line(line);
        }
    }
    if(actor&&result&&atomic_load(&water_world_active)){
        const unsigned slot=(actor^(actor>>32))&255;
        AcquireSRWLockExclusive(&dino_route_stop_lock);
        const FPDinoMoveContext *move=&dino_moves[slot];
        uint64_t expected=move->query_handle;
        int current=move->actor==actor&&move->command&&move->grid&&move->world==atomic_load(&dino_route_stop_world);
        if(move->actor==actor&&move->command)
            dino_result_seen[slot]=(FPDinoResultSeen){actor,move->command,controller,source};
        ReleaseSRWLockExclusive(&dino_route_stop_lock);
        dino_visit_stage(actor,DINO_VISIT_RESULT,dino_visit_outcome(actor,result,expected,current),0);
    }
    if(source&&actor&&atomic_load(&water_world_active)&&readable(result,sizeof(uintptr_t))){
        const unsigned slot=(actor^(actor>>32))&255;
        AcquireSRWLockShared(&dino_accepted_goal_lock);
        FPDinoAcceptedGoal approved=dino_bridge_approved_goals[slot];
        ReleaseSRWLockShared(&dino_accepted_goal_lock);
        if(approved.actor==actor&&approved.world==atomic_load(&dino_route_stop_world)&&
           approved.generation==atomic_load(&span_generation)&&GetTickCount()-approved.tick<=15000){
            AcquireSRWLockShared(&dino_route_stop_lock);
            FPDinoMoveContext move=dino_moves[slot];
            ReleaseSRWLockShared(&dino_route_stop_lock);
            const void *native_result=(void *)read_pointer(result,0);
            const FPDinosaurBankExit destination={move.target[4],move.target[5],move.target[6]};
            if(move.actor==actor&&move.world==approved.world&&
               dinosaur_same_position(destination,approved.goal,.5f)&&readable(native_result,0x88)){
                const uint64_t handle=read_pointer(native_result,0x80);
                const void *nodes=(void *)read_pointer(native_result,0x60);
                const unsigned char *outcome=(void *)read_pointer(native_result,0x18);
                unsigned reachable=readable(outcome,1)?*outcome:UINT_MAX;
                char line[235];
                snprintf(line,sizeof(line),"DINOSAUR BRIDGE MOVE RESULT actor=%llx source=%u handleMatch=%u reachable=%u nodes=%llu status=%u nativeStatus=%u\r\n",
                         (unsigned long long)actor,source,(unsigned)(handle==move.query_handle),
                         reachable,(unsigned long long)read_pointer(nodes,0),(unsigned)status,
                         (unsigned)*((const unsigned char *)native_result+0x50));
                startup_log_line(line);
            }
        }
    }
    return stock_dino_replace_movement(controller,actor,result,status,goal,points,profile,option);
}
