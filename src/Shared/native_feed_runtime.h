/* Native callback: exactly one original call, then selected bounded copy.
   Reporting is exclusively through the explicit annotation control thread. */
static FPNFObserver fpnf_observer=FPNF_INITIALIZER;
static _Atomic unsigned fpnf_hook_seen,fpnf_selected_seen;
typedef void (*FPNFNativeHeight)(void*,uint64_t,void*);
static FPNFNativeHeight fpnf_original_height;
#ifndef FPNF_QUERY_MEMORY
#define FPNF_QUERY_MEMORY VirtualQuery
#endif
static int fpnf_native_read(void*ctx,uintptr_t source,void*out,size_t length){
 (void)ctx;if(!source||!length||length>8192||source>UINTPTR_MAX-length)return 0;
 uintptr_t end=source+length,at=source;
 for(unsigned queries=0;at<end;queries++){
  if(queries>=4)return 0;MEMORY_BASIC_INFORMATION info;
  if(FPNF_QUERY_MEMORY((const void*)at,&info,sizeof(info))!=sizeof(info)||info.State!=MEM_COMMIT||
     (info.Protect&(PAGE_NOACCESS|PAGE_GUARD))||
     !(info.Protect&(PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return 0;
  uintptr_t begin=(uintptr_t)info.BaseAddress;
  if(begin>at||info.RegionSize>UINTPTR_MAX-begin||begin+info.RegionSize<=at)return 0;
  uintptr_t next=begin+info.RegionSize;at=next<end?next:end;
 }
 memcpy(out,(const void*)source,length);return 1;
}
static FPNFMeta fpnf_native_meta(void*ctx){
 (void)ctx;return(FPNFMeta){atomic_load(&nature_world_epoch),atomic_load(&bank_revision),
 atomic_load(&guest_graph_world),atomic_load(&vp_surface_revision)};
}
static void fpnf_local_height(void*service,uint64_t uid,void*payload){
 fpnf_original_height(service,uid,payload);
 uint64_t selected=atomic_load_explicit(&fpnf_observer.uid,memory_order_acquire);
 if(!selected||atomic_load_explicit(&fpnf_observer.count,memory_order_acquire)>=FPNF_RECORDS)return;
 if(!atomic_load_explicit(&fpnf_hook_seen,memory_order_relaxed))atomic_store_explicit(&fpnf_hook_seen,1,memory_order_relaxed);
 if(selected!=uid)return;
 if(!atomic_load_explicit(&fpnf_selected_seen,memory_order_relaxed))atomic_store_explicit(&fpnf_selected_seen,1,memory_order_relaxed);
 DWORD previous_error=GetLastError();
 fpnf_collect(&fpnf_observer,(uintptr_t)service,uid,(uintptr_t)payload,
 fpnf_native_read,NULL,fpnf_native_meta,NULL);
 SetLastError(previous_error);
}
static int fpnf_disk_write(void*ctx,const char*line){
 FPADDisk*d=ctx;fpad_disk_write(d,line);return !d->failed;
}
static int fpnf_disk_report(void){
 unsigned ready=0;for(unsigned i=0;i<FPNF_RECORDS;i++)
  ready|=atomic_load_explicit(&fpnf_observer.record[i].state,memory_order_acquire)==FPNF_READY;
 if(!ready)return 0;
 wchar_t path[MAX_PATH];size_t base=wcslen(log_path);while(base&&log_path[base-1]!=L'\\'&&log_path[base-1]!=L'/')base--;
 static const wchar_t name[]=L"FloatingPathsNativeFeedDiagnostic.jsonl";
 if(base+sizeof(name)/sizeof(name[0])>MAX_PATH){startup_log_line("NativeFeedObserver: report path too long; retained\r\n");return -1;}
 memcpy(path,log_path,base*sizeof(wchar_t));memcpy(path+base,name,sizeof(name));
 HANDLE file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
 if(file==INVALID_HANDLE_VALUE){startup_log_line("NativeFeedObserver: report open failed; retained\r\n");return -1;}
 FPADDisk disk={file,0};int saved=fpnf_report(&fpnf_observer,fpnf_disk_write,&disk);CloseHandle(file);
 if(saved<0||disk.failed){startup_log_line("NativeFeedObserver: incomplete report; retained for retry\r\n");return -1;}
 if(saved)startup_log_line("NativeFeedObserver: prepared-route report appended\r\n");return saved;
}
static int fpnf_control_command(const char*value){
 if(!strcmp(value,"feed-report")){
  (void)fpnf_disk_report();char line[224];
  snprintf(line,sizeof(line),"NativeFeedObserver: status uid=%llx hook_seen=%u selected_seen=%u captures=%u/2\r\n",
   (unsigned long long)atomic_load(&fpnf_observer.uid),atomic_load(&fpnf_hook_seen),
   atomic_load(&fpnf_selected_seen),atomic_load(&fpnf_observer.count));startup_log_line(line);return 1;
 }
 if(!strncmp(value,"feed-arm ",9)){
  uint64_t uid;if(!fpad_parse_uid(value+9,&uid)){startup_log_line("NativeFeedObserver: invalid UID; unchanged\r\n");return 1;}
  (void)fpnf_disk_report();
  if(fpnf_arm(&fpnf_observer,uid,GetTickCount64())){
   char line[160];snprintf(line,sizeof(line),"NativeFeedObserver: selected uid=%llx; at most2 prepared targets this session\r\n",(unsigned long long)uid);startup_log_line(line);
  }else startup_log_line("NativeFeedObserver: selected actor/captures retained; unchanged\r\n");
  return 1;
 }
 return 0;
}
