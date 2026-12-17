/* Stock vehicle COMISS only. Prior blocks and later special predicates remain native. */
static int permit_vehicle_slope(const float *xz,void *grid,uintptr_t prior,float slope){
 if(FP_HYBRID_STOCK_GROUND)return 0;
 if((prior&255)||!xz||!isfinite(slope)||!readable(grid,0x820))return 0;
 float limit=read_float(grid,0x81c);if(!isfinite(limit)||limit<=0||limit>10||slope<limit)return 0;
 const FPSpanSnapshot *sp=cached_spans();float height;int inside=0;
 for(unsigned i=0;i<sp->count;i++)if(cached_span_height(sp,i,xz[0],xz[1],-1000000,&height)){inside=1;break;}
 if(!inside)return 0;
 FPSurveyGrid g;if(!survey_grid(grid,&g))return 0;
 float fx=floorf((xz[0]-g.ox)/g.step),fz=floorf((xz[1]-g.oz)/g.step);
 if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=g.nx*16.f||fz>=g.nz*16.f)return 0;
 unsigned x=(unsigned)fx,z=(unsigned)fz;size_t index=((size_t)(z>>4)*g.nx+(x>>4))*256+(z&15)*16+(x&15);
 if(index>(UINTPTR_MAX-g.flags)/4)return 0;const void *cell=(void*)(g.flags+index*4);
 if(!readable(cell,4)||(read_u32(cell,0)&0x400)==0)return 0;
 static volatile LONG reported;if(InterlockedCompareExchange(&reported,1,0)==0)startup_log_line("FP128: bridge-local vehicle slope comparison allowed;prior block preserved;source unchanged\r\n");
 return 1;
}
static PRUNTIME_FUNCTION vehicle_slope_table;
static size_t emit_vehicle_slope_relay_for_layout(unsigned char *out,uintptr_t destination,int layout_162){
 size_t n=0;unsigned char pro[]={0x48,0x81,0xec,0xc8,0,0,0};memcpy(out+n,pro,7);n+=7;
 const unsigned char prefix[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c};const unsigned char mods[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){out[n++]=prefix[i];out[n++]=0x89;out[n++]=mods[i];out[n++]=0x24;unsigned d=0x20+i*8;memcpy(out+n,&d,4);n+=4;}
 for(unsigned i=0;i<6;i++){unsigned char a[]={0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24};memcpy(out+n,a,5);n+=5;unsigned d=0x60+i*16;memcpy(out+n,&d,4);n+=4;}
 const unsigned char args[]={0x48,0x8d,0x4d,0x70,0x48,0x8b,0xd3,0x44,0x0f,0xb6,0x84,0x24,0x10,0x01,0,0,0x0f,0x28,0xd8,0x48,0xb8};
 /* 1.6.2 keeps the grid in R12 and the vehicle accumulator in R13B. */
 const unsigned char args_162[]={0x48,0x8d,0x4d,0x70,0x49,0x8b,0xd4,0x45,0x0f,0xb6,0xc5,0x0f,0x28,0xd8,0x48,0xb8};
 const unsigned char *arguments=layout_162?args_162:args;
 const size_t argument_bytes=layout_162?sizeof(args_162):sizeof(args);
 memcpy(out+n,arguments,argument_bytes);n+=argument_bytes;
 memcpy(out+n,&destination,8);n+=8;
 unsigned char call[]={0xff,0xd0,0x88,0x84,0x24,0x58,0,0,0};memcpy(out+n,call,sizeof(call));n+=sizeof(call);
 for(unsigned i=0;i<6;i++){unsigned char a[]={0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24};memcpy(out+n,a,5);n+=5;unsigned d=0x60+i*16;memcpy(out+n,&d,4);n+=4;}
 for(unsigned i=0;i<7;i++){out[n++]=prefix[i];out[n++]=0x8b;out[n++]=mods[i];out[n++]=0x24;unsigned d=0x20+i*8;memcpy(out+n,&d,4);n+=4;}
 unsigned char tail[]={0x48,0x83,0x84,0x24,0xc8,0,0,0,2,0x80,0xbc,0x24,0x58,0,0,0,0,0x74,0x0a,0x0f,0x2f,0x83,0x1c,8,0,0,0xf9,0xeb,7,0x0f,0x2f,0x83,0x1c,8,0,0,0x48,0x8d,0xa4,0x24,0xc8,0,0,0,0xc3};
 /* Advance past the native comparison and return with its flags for SETAE. */
 const unsigned char tail_162[]={
  0x48,0x83,0x84,0x24,0xc8,0,0,0,4,0x80,0xbc,0x24,0x58,0,0,0,0,0x74,0x0c,
  0x41,0x0f,0x2f,0x84,0x24,0x1c,8,0,0,0xf9,0xeb,9,
  0x41,0x0f,0x2f,0x84,0x24,0x1c,8,0,0,0x48,0x8d,0xa4,0x24,0xc8,0,0,0,0xc3
 };
 const unsigned char *finish=layout_162?tail_162:tail;
 const size_t finish_bytes=layout_162?sizeof(tail_162):sizeof(tail);
 memcpy(out+n,finish,finish_bytes);return n+finish_bytes;
}
static int register_vehicle_slope(unsigned char *page){
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+6656);t->BeginAddress=6144;t->EndAddress=6144+(DWORD)emit_vehicle_slope_relay_for_layout(page+6144,(uintptr_t)&permit_vehicle_slope,1)-1;t->UnwindData=6680;
 const unsigned char u[]={1,7,2,0,7,1,25,0};memcpy(page+6680,u,8);if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;vehicle_slope_table=t;return 1;
}
