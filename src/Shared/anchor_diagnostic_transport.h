/* Annotation control path only. No command is issued automatically.
   One file handle per manual report; no callback writes files. */
typedef struct {HANDLE file;int failed;} FPADDisk;
static void fpad_disk_write(void*ctx,const char*line){
 FPADDisk*d=ctx;DWORD written=0,length=(DWORD)strlen(line);
 if(!d->failed&&(!WriteFile(d->file,line,length,&written,NULL)||written!=length))d->failed=1;
}
static int fpad_parse_uid(const char*text,uint64_t*out){
 if(!text)return 0;uint64_t uid=0;unsigned n=0;
 for(;n<17&&text[n];n++){
  unsigned char c=(unsigned char)text[n];unsigned v=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:16;
  if(v>=16||n>=16)return 0;uid=(uid<<4)|v;
 }
 if(!n||n>16||!uid)return 0;*out=uid;return 1;
}
static int fpad_disk_report(void){
 wchar_t path[MAX_PATH];size_t length=wcslen(log_path),base=length;
 while(base&&log_path[base-1]!=L'\\'&&log_path[base-1]!=L'/')base--;
 static const wchar_t name[]=L"FloatingPathsAnchorDiagnostic.jsonl";
 if(base+sizeof(name)/sizeof(name[0])>MAX_PATH){startup_log_line("AnchorDiagnostic: report path too long\r\n");return -1;}
 memcpy(path,log_path,base*sizeof(wchar_t));memcpy(path+base,name,sizeof(name));
 HANDLE file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
 if(file==INVALID_HANDLE_VALUE){startup_log_line("AnchorDiagnostic: report open failed; capture retained\r\n");return -1;}
 FPADDisk disk={file,0};int captured=fpad_report(fpad_disk_write,&disk);CloseHandle(file);
 startup_log_line(disk.failed?"AnchorDiagnostic: incomplete report; capture retained\r\n":"AnchorDiagnostic: report appended\r\n");
 return disk.failed?-1:captured;
}
static void fpad_arm_log(uint64_t uid){char line[128];if(fpad_arm(uid))snprintf(line,sizeof(line),"AnchorDiagnostic: armed uid=%llx\r\n",(unsigned long long)uid);else strcpy(line,"AnchorDiagnostic: busy; unchanged\r\n");startup_log_line(line);}
static _Atomic unsigned fpad_ui_marks;
static void fpad_command(const char*value){
 if(!value)return;size_t n=0;while(n<32&&value[n])n++;if(n==32)return;
/* Manual control handoff updates live routing state even in a quiet build. */
 if(n>7&&!strncmp(value,"resync ",7)){
  uint64_t uid;if(!fpad_parse_uid(value+7,&uid)){startup_log_line("AnchorDiagnostic: invalid handoff UID\r\n");return;}
  actual_manual_handoff(uid);char line[128];snprintf(line,sizeof(line),"AnchorDiagnostic: manual handoff uid=%llx; mod cache invalidated\r\n",(unsigned long long)uid);startup_log_line(line);return;
 }
 if(!FP_DEVELOPMENT_LOGS)return;
#ifdef FPNF_WITH_CONTROL
 if(fpnf_control_command(value))return;
#endif
 if(!strcmp(value,"ui-task-hook")||!strcmp(value,"ui-inspect-hook")){
  unsigned bit=!strcmp(value,"ui-task-hook")?1u:2u;
  if(!(atomic_fetch_or(&fpad_ui_marks,bit)&bit))startup_log_line(bit==1?"AnchorDiagnostic: task UI hook installed\r\n":"AnchorDiagnostic: inspect UI hook installed\r\n");return;
 }
 if(n>6&&!strncmp(value,"cycle ",6)){
  uint64_t uid;if(!fpad_parse_uid(value+6,&uid)){startup_log_line("AnchorDiagnostic: invalid UID; unchanged\r\n");return;}
  int saved=fpad_disk_report();if(saved<0)return;
  unsigned state=atomic_load_explicit(&fpad_state,memory_order_acquire);
  if(state==FPAD_ARMED){if(!fpad_cancel())return;}
  else if(state==FPAD_COMPLETE){if(!saved){startup_log_line("AnchorDiagnostic: newly completed capture retained; reopen panel to report\r\n");return;}}
  else if(state!=FPAD_IDLE){startup_log_line("AnchorDiagnostic: in-progress capture retained\r\n");return;}
  fpad_arm_log(uid);return;
 }
 if(n>4&&!strncmp(value,"arm ",4)){
  uint64_t uid;if(!fpad_parse_uid(value+4,&uid)){startup_log_line("AnchorDiagnostic: invalid UID; unchanged\r\n");return;}
  fpad_arm_log(uid);return;
 }
 if(!strcmp(value,"cancel")){startup_log_line(fpad_cancel()?"AnchorDiagnostic: cancelled\r\n":"AnchorDiagnostic: not armed; unchanged\r\n");return;}
 if(strcmp(value,"report"))return;
 (void)fpad_disk_report();
}
