#ifndef FP_DINOSAUR_PROFILE_H
#define FP_DINOSAUR_PROFILE_H
#include <stdatomic.h>
#ifdef FP_LEGACY_DINOSAUR_TEST
static inline int fp_profile_enabled(unsigned k){(void)k;return 1;}
static inline uint64_t fp_profile_begin(unsigned k){(void)k;return 0;}
static inline void fp_profile_end(unsigned k,uint64_t s){(void)k;(void)s;}
static inline void fp_profile_notification(void){}
static inline void fp_profile_recursion(void){}
static inline void fp_profile_cache(unsigned hit){(void)hit;}
static inline void fp_profile_lock_miss(void){}
static inline void fp_profile_start(void){}
#else
/* Six bounded 20-second windows. Height remains enabled in every window.
   QPC is sampled once in 256 invocations. Only the timer writes to disk. */
static atomic_uint fp_profile_phase,fp_profile_started;
static atomic_ullong fp_profile_calls[4],fp_profile_ticks[4],fp_profile_samples[4],fp_profile_peak[4];
static atomic_ullong fp_profile_notifications,fp_profile_nested,fp_profile_cache_counts[2],fp_profile_locks;
static _Thread_local unsigned fp_cache_local[2],fp_lock_local;
static _Thread_local unsigned fp_profile_local[4];
static LARGE_INTEGER fp_profile_frequency;
static HANDLE fp_profile_timer;
/* Deck animation uses confirmed contact rather than the old pose probe. */
static inline int fp_profile_enabled(unsigned k){
#ifdef FP_DINO_DECK_ANIMATION
    return k==1;
#else
    (void)k;return 0;
#endif
}
static inline uint64_t fp_profile_begin(unsigned k){
 if(atomic_load_explicit(&fp_profile_started,memory_order_relaxed)!=2 || atomic_load_explicit(&fp_profile_phase,memory_order_relaxed)>=6)return 0;
 atomic_fetch_add_explicit(&fp_profile_calls[k],1,memory_order_relaxed);
 unsigned n=++fp_profile_local[k];
 (void)n; /* Low observed hook rate: time every call for this bounded run. */

 LARGE_INTEGER t;QueryPerformanceCounter(&t);return (uint64_t)t.QuadPart;
}
static inline void fp_profile_end(unsigned k,uint64_t start){
 if(!start)return;LARGE_INTEGER end;QueryPerformanceCounter(&end);
 uint64_t elapsed=(uint64_t)end.QuadPart-start,peak=atomic_load_explicit(&fp_profile_peak[k],memory_order_relaxed);
 while(elapsed>peak && !atomic_compare_exchange_weak_explicit(&fp_profile_peak[k],&peak,elapsed,memory_order_relaxed,memory_order_relaxed)){}
 atomic_fetch_add_explicit(&fp_profile_ticks[k],elapsed,memory_order_relaxed);
 atomic_fetch_add_explicit(&fp_profile_samples[k],1,memory_order_relaxed);
}
static inline void fp_profile_notification(void){
 if(atomic_load_explicit(&fp_profile_phase,memory_order_relaxed)<6)
 atomic_fetch_add_explicit(&fp_profile_notifications,1,memory_order_relaxed);
}
static inline void fp_profile_recursion(void){
 atomic_fetch_add_explicit(&fp_profile_nested,1,memory_order_relaxed);
}
static inline void fp_profile_cache(unsigned hit){
 if(atomic_load_explicit(&fp_profile_started,memory_order_relaxed)==2 && atomic_load_explicit(&fp_profile_phase,memory_order_relaxed)<6 && !(++fp_cache_local[hit]&255))
 atomic_fetch_add_explicit(&fp_profile_cache_counts[hit],256,memory_order_relaxed);
}
static inline void fp_profile_lock_miss(void){
 if(!(++fp_lock_local&255))atomic_fetch_add_explicit(&fp_profile_locks,256,memory_order_relaxed);
}
static VOID CALLBACK fp_profile_report(PVOID context,BOOLEAN fired){
 (void)context;(void)fired;
 unsigned p=atomic_load(&fp_profile_phase);if(p>=6)return;
 const char *names[]={"height-only"};
 char line[512];
 snprintf(line,sizeof(line),"FP190 PERF window=%u mode=%s notifications=%llu nested=%llu\r\n",p,names[p],
 (unsigned long long)atomic_exchange(&fp_profile_notifications,0),(unsigned long long)atomic_exchange(&fp_profile_nested,0));startup_log_line(line);
 snprintf(line,sizeof(line),"FP190 PERF estimated_cache_misses=%llu hits=%llu lock_misses=%llu\r\n",
 (unsigned long long)atomic_exchange(&fp_profile_cache_counts[0],0),(unsigned long long)atomic_exchange(&fp_profile_cache_counts[1],0),(unsigned long long)atomic_exchange(&fp_profile_locks,0));startup_log_line(line);
 for(unsigned k=0;k<4;k++){
 unsigned long long calls=atomic_exchange(&fp_profile_calls[k],0),ticks=atomic_exchange(&fp_profile_ticks[k],0),samples=atomic_exchange(&fp_profile_samples[k],0);
 double us=samples?1e6*(double)ticks/(double)fp_profile_frequency.QuadPart/(double)samples:0;
 snprintf(line,sizeof(line),"FP190 PERF hook=%u calls=%llu sampled=%llu mean_us=%.3f peak_us=%.3f\r\n",k,calls,samples,us,1e6*(double)atomic_exchange(&fp_profile_peak[k],0)/(double)fp_profile_frequency.QuadPart);startup_log_line(line);
 }
 atomic_store(&fp_profile_phase,6);
 startup_log_line("FP190 PERF complete;height-only remains active;profiling stopped\r\n");
}
static inline void fp_profile_start(void){
 unsigned expected=0;
 if(!atomic_compare_exchange_strong(&fp_profile_started,&expected,1))return;
 QueryPerformanceFrequency(&fp_profile_frequency);
 atomic_store_explicit(&fp_profile_started,2,memory_order_release);
 if(!CreateTimerQueueTimer(&fp_profile_timer,NULL,fp_profile_report,NULL,120000,0,WT_EXECUTEONLYONCE))
 startup_log_line("FP190 PERF timer failed;height-only remains enabled\r\n");
 else startup_log_line("FP190 PERF first bridge dinosaur reached;120-second height-only capture started;no per-frame file logging\r\n");
}
#endif
#endif
