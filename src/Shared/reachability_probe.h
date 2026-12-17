/* Caller-scoped stock reachability submission. Opaque bytes;no invented semantics. */
typedef uintptr_t (*FPReachSubmit)(void*,uintptr_t,const void*);
static FPReachSubmit original_reach_submit;
static volatile LONG reach_submit_notes;
/* Native copy routine uses 24byte count/data/capacity lists of uint32 cells. */
static int reach_copy_cells(const unsigned char *request,unsigned offset,uint32_t out[64],unsigned *count){
 uint64_t raw,capacity;uintptr_t data;*count=0;memcpy(&raw,request+offset,8);memcpy(&data,request+offset+8,8);memcpy(&capacity,request+offset+16,8);
 uint64_t length=raw&UINT64_C(0x3fffffffffffffff);
 if(length>64||length>capacity||capacity>1048576)return 0;
 if(!length)return 1;
 if(!ranger_readable((void*)data,(size_t)length*4))return 0;
 memcpy(out,(void*)data,(size_t)length*4);*count=(unsigned)length;return 1;
}
static int reach_cell_flags(const FPSurveyGrid *g,uint32_t cell,uint32_t *flags){
 uint64_t total=(uint64_t)g->nx*g->nz*256;if(!g->nx||!g->nz||cell>=total||cell>(UINTPTR_MAX-g->flags)/4)return 0;
 const void *p=(const void*)(g->flags+(size_t)cell*4);if(!ranger_readable(p,4))return 0;memcpy(flags,p,4);return 1;
}
static void reach_log_cells(LONG sample,void *grid,const unsigned char request[72]){
 FPSurveyGrid g;int valid=ranger_readable(grid,0x4a8)&&survey_grid(grid,&g);
 char line[1000];if(valid){snprintf(line,sizeof(line),"FP132 GRID sample=%ld nx=%u nz=%u step=%.6g ox=%.6g oz=%.6g\r\n",sample,g.nx,g.nz,g.step,g.ox,g.oz);startup_log_line(line);}
 for(unsigned i=0;i<2;i++){
  uint32_t cells[64];unsigned count;int copied=reach_copy_cells(request,i?0x20:8,cells,&count);
  size_t used=(size_t)snprintf(line,sizeof(line),"FP132 CELLS sample=%ld list=%c valid=%u count=%u ids=",sample,'A'+i,copied,count);
  for(unsigned j=0;j<count;j++){int w=snprintf(line+used,sizeof(line)-used,"%08x,",cells[j]);if(w>0&&(size_t)w<sizeof(line)-used)used+=(size_t)w;}
  if(used+3<sizeof(line)){memcpy(line+used,"\r\n",3);startup_log_line(line);}
  if(valid&&sample<=8&&copied)for(unsigned j=0;j<count;j++){
   uint32_t flags=0;int known=reach_cell_flags(&g,cells[j],&flags);unsigned tile=cells[j]>>8,local=cells[j]&255;
   float x=g.ox+((tile%g.nx)*16+(local&15)+.5f)*g.step,z=g.oz+((tile/g.nx)*16+(local>>4)+.5f)*g.step;
   snprintf(line,sizeof(line),"FP133 ENDPOINT sample=%ld list=%c index=%u cell=%08x known=%u x=%.3f z=%.3f flags=%08x missing=%u\r\n",sample,'A'+i,j,cells[j],known,x,z,flags,known?ranger_missing_class(flags):255);startup_log_line(line);
  }

 }
}
static uintptr_t observe_reach_submit(void *grid,uintptr_t identifier,const void *request){
 LONG slot=InterlockedIncrement(&reach_submit_notes);
 if(slot<=32){char line[600],hex[145]={0};unsigned valid=ranger_readable(request,72);
  if(valid){unsigned char copy[72];memcpy(copy,request,72);for(unsigned i=0;i<72;i++)snprintf(hex+i*2,3,"%02x",copy[i]);reach_log_cells(slot,grid,copy);}
  snprintf(line,sizeof(line),"FP130 REACH_SUBMIT sample=%ld id=%llx readable=%u request72=%s;original request unchanged\r\n",slot,(unsigned long long)identifier,valid,hex);startup_log_line(line);
 }
 return original_reach_submit(grid,identifier,request);
}
