/* Parse published spans and reset actor state when the active park changes. */
static int parse_spans(char *text,FPSpan *out,unsigned *count){
    if(strncmp(text,"FP10\n",5)&&strncmp(text,"FP10\r\n",6)) return 0;
    unsigned n=0,expected=0;char *p=strchr(text,'\n');
    if(!p)return 0;p++;
    while(*p){
        char *next=strchr(p,'\n');if(next)*next=0;
        if(!strncmp(p,"END ",4)){
            if(sscanf(p+4,"%u",&expected)!=1||expected!=n)return 0;
            *count=n;return 1;
        }
        FPSpan s;int used=0;
        if(n>=WB_MAX_SPANS||sscanf(p,"S %f %f %f %f %f %f %f %n",
            &s.ax,&s.ay,&s.az,&s.bx,&s.by,&s.bz,&s.half_width,&used)!=7)return 0;
        if(p[used]&&p[used]!='\r')return 0;
        if(!isfinite(s.ax)||!isfinite(s.ay)||!isfinite(s.az)||
           !isfinite(s.bx)||!isfinite(s.by)||!isfinite(s.bz)||
           !isfinite(s.half_width)||s.half_width<=0||s.half_width>20)return 0;
        out[n++]=s;
        if(!next)return 0;p=next+1;
    }
    return 0;
}
#include "native_feed_observer.h"
#define FPNF_WITH_CONTROL 1
static int fpnf_control_command(const char*value);
#include "anchor_diagnostic_transport.h"
#include "native_feed_runtime.h"
/* Called under span_lock after validating the entire candidate. No reader
   can see a partially copied buffer. Drop back to inline storage on reset. */
#ifndef WB_ALLOC_SPANS
#define WB_ALLOC_SPANS(bytes) HeapAlloc(GetProcessHeap(),0,(bytes))
#endif
static int replace_spans(const FPSpan *candidate,unsigned count){
    if(count>WB_MAX_SPANS)return 0;
    unsigned capacity=span_capacity;
    FPSpan *next=spans;
    if(!count){next=initial_spans;capacity=WB_INITIAL_SPANS;}
    else if(count>capacity){
        while(capacity<count)capacity*=2;
        next=WB_ALLOC_SPANS(capacity*sizeof(*next));
        if(!next)return 0;
    }
    if(count)memcpy(next,candidate,count*sizeof(*next));
    if(next!=spans&&spans!=initial_spans)HeapFree(GetProcessHeap(),0,spans);
    spans=next;span_capacity=capacity;span_count=count;
    invalidate_span_cache();
    return 1;
}
static void publish_span_text(const char *value,size_t n,char *text,FPSpan *candidate);
static void bridge_annotation(const char *key,const char *value){
    /* Diagnostic only. Keep gameplay and other development logging unchanged. */
    if(key&&!strcmp(key,"WorkingBridges/Corner8")){
        /* Keep separate budgets for rendered corners, junction validation
           and first-person movement so active construction cannot suppress
           the other useful release diagnostics. */
        static atomic_uint messages[3];
        if(!value)return;
        const unsigned channel=!strncmp(value,"first-person ",13)?2:
            (!strncmp(value,"junction ",9)?1:0);
        const unsigned limits[3]={150,120,64};
        if(atomic_fetch_add(&messages[channel],1)<limits[channel]){
            char line[512];
            snprintf(line,sizeof(line),"Corner8 %llu %.440s\r\n",(unsigned long long)GetTickCount64(),value);
            failure_log_line(line);
        }
        return;
    }
    if(key&&!strcmp(key,"FloatingPathsHybridDeck/v1")){fphv_annotation(value);return;}
    if(key&&!strcmp(key,"FloatingPathsAnchorDiagnostic/v1")){if(value&&!strcmp(value,"feed-report"))fphv_annotation("H1 REPORT");fpad_command(value);return;}
    if(key&&!strcmp(key,"FloatingPathsGyroRoutes/v1")){
        if(value&&strlen(value)<16384){startup_log_line(value);startup_log_line("\r\n");}
        return;
    }
    if(key&&!strcmp(key,"FloatingPathsGuestTopology/v1")){
        size_t length=0;
        if(!value)return;
        while(length<WB_MAX_TOPOLOGY_BYTES&&value[length])length++;
        if(length<WB_MAX_TOPOLOGY_BYTES)guest_route_topology(value);
        return;
    }
    if(key&&!strcmp(key,"FloatingPathsNavigation/v1")){navigation_topology(value);return;}
    if(key&&!strcmp(key,"FloatingPathsWaterWorld/v1")){
        if(value&&(!strcmp(value,"load")||!strcmp(value,"deactivate")||(!strcmp(value,"activate")&&!atomic_load(&water_world_active)))){
            fpad_cancel(); /* Pending one-shot must not carry into another world. */
            guest_route_reset();
            wheel_capture_reset();
            navigation_reset();
            nature_reset_world();
            obstacle_reset();
            dinosaur_contact_reset();
#ifdef FP_DINOSAUR_WATER_ROUTE_PROBE
            dino_retire_live_plan(!strcmp(value,"deactivate")&&atomic_load(&water_world_active));
            dino_reset_route_stops();
#endif
            dinosaur_drink_reset();
            reset_bridge_water_world(strcmp(value,"deactivate")!=0);
            log_line(!strcmp(value,"load")?"FP44: water context reset for park load\r\n":"FP44: water context disabled for park deactivation\r\n");
        }
        return;
    }
    if(key&&!strcmp(key,"FloatingPathsSourceSurvey/v1")){
        if(!FP_PLACEMENT_DIAGNOSTICS)return;
        if(survey_arm(value))obstacle_arm();else log_line("FP30: malformed source survey request rejected\r\n");return;
    }
    if(key&&!strcmp(key,"FloatingPathsPlacementAudit/v1")){
        if(!FP_PLACEMENT_DIAGNOSTICS||!value)return;
        size_t n=0;while(n<2048&&value[n])n++;
        if(n==2048)return;
        char line[2100];const char *prefix="FP25 placement: ";
        size_t offset=strlen(prefix);memcpy(line,prefix,offset);
        for(size_t i=0;i<n;i++)line[offset+i]=(value[i]>=32&&value[i]<=126)?value[i]:'?';
        line[offset+n]='\r';line[offset+n+1]='\n';line[offset+n+2]=0;
        log_line(line);return;
    }
    if(!key||strcmp(key,"FloatingPathsGuestSpans/v1")){
        original_annotation(key,value);return;
    }
    if(!value)return;
    size_t n=0;while(n<WB_MAX_SPAN_BYTES&&value[n])n++;
    if(n==WB_MAX_SPAN_BYTES){log_line("FP24: oversized span message rejected\r\n");return;}
    /* The message length and the parsed array can together exceed the
       callback stack. Allocate only for a changed publication. */
    FPSpan *candidate=HeapAlloc(GetProcessHeap(),0,WB_MAX_SPANS*sizeof(FPSpan)+n+1);
    if(!candidate){failure_log_line("Working Bridges span staging failed\r\n");return;}
    publish_span_text(value,n,(char*)(candidate+WB_MAX_SPANS),candidate);
    HeapFree(GetProcessHeap(),0,candidate);
}
static void publish_span_text(const char *value,size_t n,char *text,FPSpan *candidate){
    unsigned count=0;
    memcpy(text,value,n+1);
    if(!parse_spans(text,candidate,&count)){
        log_line("FP24: malformed span message rejected\r\n");return;
    }
    AcquireSRWLockExclusive(&span_lock);
    if(count==span_count&&!memcmp(spans,candidate,count*sizeof(FPSpan))){
        ReleaseSRWLockExclusive(&span_lock);return;
    }
    unsigned previous_count=span_count;
    if(!replace_spans(candidate,count)){
        ReleaseSRWLockExclusive(&span_lock);
        failure_log_line("Working Bridges 1.2 span growth failed, previous snapshot retained\r\n");
        return;
    }
    if(FP_PLACEMENT_DIAGNOSTICS||!count||!previous_count){
        InterlockedExchange(&first_height_logged,0);
        InterlockedExchange(&slope_reason_logged,0);
        InterlockedExchange(&slope_allowed,0);
    }
    ReleaseSRWLockExclusive(&span_lock);
    if(count) start_dinosaur_capture();
    ranger_note_publication(count,previous_count);
    if(count)final_gate_arm();
    /* Cursor changes still publish immediately; only synchronous diagnostic
       file writes are throttled. Never debounce actual bridge geometry. */
    if(!FP_PLACEMENT_DIAGNOSTICS)return;
    LONG now=(LONG)GetTickCount(),last=InterlockedCompareExchange(&span_log_tick,0,0);
    if(!FP_PLACEMENT_DIAGNOSTICS&&count&&previous_count&&(DWORD)(now-last)<1000)return;
    InterlockedExchange(&span_log_tick,now);
    char message[96];snprintf(message,sizeof(message),"FP24: received %u bridge span(s) directly\r\n",count);
    log_line(message);
    for(unsigned i=0;FP_PLACEMENT_DIAGNOSTICS&&i<count&&i<8;i++){
        char bounds[240];FPSpan *s=&candidate[i];
        snprintf(bounds,sizeof(bounds),"FP24: span %u A %.3f %.3f %.3f B %.3f %.3f %.3f half-width %.3f; edge allowance %.2f\r\n",
            i,s->ax,s->ay,s->az,s->bx,s->by,s->bz,s->half_width,FP_GUEST_EDGE_ALLOWANCE);
        log_line(bounds);
    }
}
