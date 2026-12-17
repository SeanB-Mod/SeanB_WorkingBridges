/* Bounded native-output observer. No native mutation, allocation or filesystem IO.
   Integration supplies a bounded memory reader and atomic world metadata reader.
   Only manual control/report transport performs IO, after a slot is published. */
#ifndef FP_NATIVE_FEED_OBSERVER_H
#define FP_NATIVE_FEED_OBSERVER_H
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#define FPNF_RECORDS 2u
#define FPNF_KEYS 128u
#define FPNF_ROWS 256u
#define FPNF_MAX_CAPACITY 1048576ull
#define FPNF_EMPTY 0u
#define FPNF_WRITING 1u
#define FPNF_READY 2u
#define FPNF_REPORTING 3u
#define FPNF_SAVED 4u
typedef struct {uint64_t generation;uintptr_t data;uint64_t capacity,head,count;} FPNFDeque;
typedef struct {uint32_t pose[4];uint64_t key,tail;} FPNFRow;
typedef struct {unsigned epoch,revision,world,surface;} FPNFMeta;
typedef int (*FPNFRead)(void*,uintptr_t,void*,size_t);
typedef FPNFMeta (*FPNFReadMeta)(void*);
typedef int (*FPNFWrite)(void*,const char*);
enum {FPNF_OK,FPNF_HEADER,FPNF_GOAL,FPNF_ROW_CAP,FPNF_ROW_LAYOUT,FPNF_ROW_READ,
 FPNF_KEY_CAP,FPNF_KEY_LAYOUT,FPNF_KEY_READ,FPNF_STALE};
typedef struct {
 _Atomic unsigned state;
 uint64_t session,uid;unsigned serial,status;FPNFMeta meta;
 uint32_t goal[8];unsigned goal_readable;
 uint64_t native_rows,native_keys;unsigned rows,keys;
 unsigned ready,terminal,invalidated,cursor,local_state;
 unsigned layout_available,columns,grid_rows_raw;uint32_t sample_step,origin_x,origin_z;
 FPNFRow row[FPNF_ROWS];uint64_t key[FPNF_KEYS];
} FPNFRecord;
typedef struct {
 atomic_flag reservation;
 _Atomic uint64_t uid;
 _Atomic unsigned count;
 uint64_t session;
 FPNFRecord record[FPNF_RECORDS];
} FPNFObserver;
#define FPNF_INITIALIZER {.reservation=ATOMIC_FLAG_INIT}
_Static_assert(sizeof(uintptr_t)==8&&sizeof(FPNFDeque)==40,"x64 native key deque");
_Static_assert(sizeof(FPNFRow)==32&&offsetof(FPNFRow,key)==16,"native route row");
static uint64_t fpnf_u64(const void*p){uint64_t v;memcpy(&v,p,8);return v;}
static unsigned fpnf_u32(const void*p){unsigned v;memcpy(&v,p,4);return v;}
static int fpnf_memory(FPNFRead read,void*ctx,uintptr_t at,void*out,size_t n){
 return read&&at&&n&&at<=UINTPTR_MAX-(n-1)&&read(ctx,at,out,n);
}
static int fpnf_add(uintptr_t at,uint64_t offset,uintptr_t*out){
 if(!at||offset>UINTPTR_MAX-at)return 0;*out=at+(uintptr_t)offset;return 1;
}
static int fpnf_arm(FPNFObserver*o,uint64_t uid,uint64_t session){
 if(!uid||atomic_flag_test_and_set_explicit(&o->reservation,memory_order_acquire))return 0;
 uint64_t current=atomic_load_explicit(&o->uid,memory_order_relaxed);int ok=current==uid;
 if(!atomic_load_explicit(&o->count,memory_order_relaxed)){
  o->session=session;atomic_store_explicit(&o->uid,uid,memory_order_release);ok=1;
 }
 atomic_flag_clear_explicit(&o->reservation,memory_order_release);return ok;
}
static int fpnf_meta_equal(FPNFMeta a,FPNFMeta b){
 return a.epoch==b.epoch&&a.revision==b.revision&&a.world==b.world&&a.surface==b.surface;
}
static void fpnf_collect(FPNFObserver*o,uintptr_t service,uint64_t uid,uintptr_t payload,
 FPNFRead read,void*read_ctx,FPNFReadMeta meta_read,void*meta_ctx){
 if(!uid||atomic_load_explicit(&o->uid,memory_order_acquire)!=uid||
    atomic_load_explicit(&o->count,memory_order_acquire)>=FPNF_RECORDS)return;
 FPNFMeta before=meta_read?meta_read(meta_ctx):(FPNFMeta){0};
 unsigned char header[0x70]={0};uint32_t goal[8]={0};
 int header_ok=fpnf_memory(read,read_ctx,payload,header,sizeof(header));
 if(header_ok)memcpy(goal,header+0x40,sizeof(goal));
 if(atomic_flag_test_and_set_explicit(&o->reservation,memory_order_acquire))return;
 unsigned count=atomic_load_explicit(&o->count,memory_order_relaxed);
 if(atomic_load_explicit(&o->uid,memory_order_relaxed)!=uid||count>=FPNF_RECORDS){
  atomic_flag_clear_explicit(&o->reservation,memory_order_release);return;
 }
 for(unsigned i=0;i<count;i++)if(o->record[i].goal_readable==(unsigned)header_ok&&
    !memcmp(o->record[i].goal,goal,sizeof(goal))){
  atomic_flag_clear_explicit(&o->reservation,memory_order_release);return;
 }
 FPNFRecord*r=&o->record[count];
 r->session=o->session;r->uid=uid;r->serial=count+1;r->goal_readable=(unsigned)header_ok;
 memcpy(r->goal,goal,sizeof(goal));
 atomic_store_explicit(&r->state,FPNF_WRITING,memory_order_relaxed);
 atomic_store_explicit(&o->count,count+1,memory_order_release);
 atomic_flag_clear_explicit(&o->reservation,memory_order_release);
 r->meta=before;
 if(!header_ok){r->status=FPNF_HEADER;goto complete;}
 for(unsigned i=4;i<7;i++){float f;memcpy(&f,&goal[i],4);if(!isfinite(f)||fabsf(f)>100000.f){r->status=FPNF_GOAL;goto complete;}}
 r->terminal=header[0x60];r->ready=header[0x61];r->invalidated=header[0x62];
 r->cursor=fpnf_u32(header+0x64);r->local_state=fpnf_u32(header+0x6c);
 r->native_rows=fpnf_u64(header);uintptr_t row_data=(uintptr_t)fpnf_u64(header+8);
 uint64_t row_capacity=fpnf_u64(header+16);FPNFDeque deque;memcpy(&deque,header+0x18,sizeof(deque));
 r->native_keys=deque.count;
 if(r->native_rows>FPNF_ROWS){r->status=FPNF_ROW_CAP;goto complete;}
 if(row_capacity>FPNF_MAX_CAPACITY||r->native_rows>row_capacity||(!row_data&&r->native_rows)){
  r->status=FPNF_ROW_LAYOUT;goto complete;
 }
 if(deque.count>FPNF_KEYS){r->status=FPNF_KEY_CAP;goto complete;}
 if(deque.capacity>FPNF_MAX_CAPACITY||deque.count>deque.capacity||
    (deque.count&&(!deque.data||!deque.capacity||deque.head>=deque.capacity))){
  r->status=FPNF_KEY_LAYOUT;goto complete;
 }
 if(r->native_rows&&!fpnf_memory(read,read_ctx,row_data,r->row,(size_t)r->native_rows*sizeof(FPNFRow))){
  r->status=FPNF_ROW_READ;goto complete;
 }
 r->rows=(unsigned)r->native_rows;
 if(deque.count){
  uint64_t first=deque.capacity-deque.head;if(first>deque.count)first=deque.count;
  uintptr_t at;if(deque.head>UINT64_MAX/8||!fpnf_add(deque.data,deque.head*8,&at)||
     !fpnf_memory(read,read_ctx,at,r->key,(size_t)first*8)||
     (first<deque.count&&!fpnf_memory(read,read_ctx,deque.data,r->key+first,(size_t)(deque.count-first)*8))){
   r->status=FPNF_KEY_READ;goto complete;
  }
 }
 r->keys=(unsigned)deque.count;
 /* Optional, already-resolved native grid layout. No engine query or map walk. */
 uintptr_t at,grid=0;unsigned char layout[0x110];
 if(fpnf_add(service,0x2c0,&at)&&fpnf_memory(read,read_ctx,at,&grid,8)&&
    fpnf_add(grid,0x2ec,&at)&&fpnf_memory(read,read_ctx,at,layout,sizeof(layout))){
  float step,x,z;memcpy(&step,layout,4);memcpy(&x,layout+0x104,4);memcpy(&z,layout+0x10c,4);
  unsigned columns=fpnf_u32(layout+0x10);
  if(isfinite(step)&&step>0&&step<10000&&isfinite(x)&&isfinite(z)&&columns&&columns<=1048576){
   r->layout_available=1;r->columns=columns;r->grid_rows_raw=fpnf_u32(layout+0x14);memcpy(&r->sample_step,&step,4);
   memcpy(&r->origin_x,&x,4);memcpy(&r->origin_z,&z,4);
  }
 }
complete:
 if(meta_read&&!fpnf_meta_equal(r->meta,meta_read(meta_ctx)))r->status=FPNF_STALE;
 atomic_store_explicit(&r->state,FPNF_READY,memory_order_release);
}
static const char*fpnf_status(unsigned v){
 static const char*name[]={"ok","header_unreadable","goal_invalid","row_cap","row_layout","row_unreadable",
 "key_cap","key_layout","key_unreadable","stale_world"};return v<sizeof(name)/sizeof(name[0])?name[v]:"unknown";
}
static int fpnf_emit(FPNFRecord*r,FPNFWrite write,void*ctx){
 char line[1024];int n=snprintf(line,sizeof(line),
 "{\"type\":\"native_feed_begin\",\"schema\":1,\"session\":\"%llx\",\"capture\":%u,\"uid\":\"%llx\",\"status\":\"%s\",\"epoch\":%u,\"revision\":%u,\"world\":%u,\"surface\":%u,\"native_rows\":%llu,\"native_keys\":%llu,\"rows\":%u,\"keys\":%u,\"readiness\":%u,\"terminal\":%u,\"cursor\":%u,\"local_state\":%u,\"goal_bits\":[%u,%u,%u,%u,%u,%u,%u,%u]}\n",
 (unsigned long long)r->session,r->serial,(unsigned long long)r->uid,fpnf_status(r->status),
 r->meta.epoch,r->meta.revision,r->meta.world,r->meta.surface,(unsigned long long)r->native_rows,
 (unsigned long long)r->native_keys,r->rows,r->keys,r->ready,r->terminal,r->cursor,r->local_state,
 r->goal[0],r->goal[1],r->goal[2],r->goal[3],r->goal[4],r->goal[5],r->goal[6],r->goal[7]);
 if(n<0||(size_t)n>=sizeof(line)||!write(ctx,line))return 0;
 n=snprintf(line,sizeof(line),"{\"type\":\"native_feed_layout\",\"capture\":%u,\"available\":%u,\"columns\":%u,\"grid_rows_raw_300\":%u,\"sample_step_bits\":%u,\"origin_x_bits\":%u,\"origin_z_bits\":%u}\n",r->serial,r->layout_available,r->columns,r->grid_rows_raw,r->sample_step,r->origin_x,r->origin_z);
 if(n<0||(size_t)n>=sizeof(line)||!write(ctx,line))return 0;
 for(unsigned i=0;i<r->keys;i++){
  n=snprintf(line,sizeof(line),"{\"type\":\"native_feed_key\",\"capture\":%u,\"index\":%u,\"key\":\"%016llx\"}\n",r->serial,i,(unsigned long long)r->key[i]);
  if(n<0||(size_t)n>=sizeof(line)||!write(ctx,line))return 0;
 }
 for(unsigned i=0;i<r->rows;i++){
  FPNFRow*q=&r->row[i];n=snprintf(line,sizeof(line),"{\"type\":\"native_feed_row\",\"capture\":%u,\"index\":%u,\"pose_bits\":[%u,%u,%u,%u],\"key\":\"%016llx\",\"tail\":\"%016llx\"}\n",r->serial,i,q->pose[0],q->pose[1],q->pose[2],q->pose[3],(unsigned long long)q->key,(unsigned long long)q->tail);
  if(n<0||(size_t)n>=sizeof(line)||!write(ctx,line))return 0;
 }
 n=snprintf(line,sizeof(line),"{\"type\":\"native_feed_end\",\"session\":\"%llx\",\"capture\":%u,\"uid\":\"%llx\",\"status\":\"%s\"}\n",(unsigned long long)r->session,r->serial,(unsigned long long)r->uid,fpnf_status(r->status));
 return n>=0&&(size_t)n<sizeof(line)&&write(ctx,line);
}
static int fpnf_report(FPNFObserver*o,FPNFWrite write,void*ctx){
 int saved=0;if(!write)return 0;
 for(unsigned i=0;i<FPNF_RECORDS;i++){
  unsigned expected=FPNF_READY;
  if(!atomic_compare_exchange_strong_explicit(&o->record[i].state,&expected,FPNF_REPORTING,memory_order_acq_rel,memory_order_acquire))continue;
  int ok=fpnf_emit(&o->record[i],write,ctx);
  atomic_store_explicit(&o->record[i].state,ok?FPNF_SAVED:FPNF_READY,memory_order_release);
  if(!ok)return -1;saved++;
 }
 return saved;
}
#endif
