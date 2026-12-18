/* Audited water-depth comparison only. Native threshold=1.1m.
   Neither staging nor published flags are directly written. A permitted bridge
   comparison follows native JBE, retaining bit28; other water/obstacle bits stay. */
static PRUNTIME_FUNCTION vehicle_water_depth_table;
/* Native163caf0 uses bounds in CELLS: (endX-startX)<<4 is the
   tile-major row length. The task stride at+08 is measured in TILES.
   Raster origin is bounds minimum plus the signed image offset. */
static int water_depth_worker_geometry(void*context,FPSurveyGrid*g){
 if(!atomic_load(&water_world_active)||!readable(context,0x68))return 0;
 uintptr_t bounds=read_pointer(context,0x18);if(!readable((void*)bounds,16))return 0;
 int b[4];memcpy(b,(void*)bounds,16);
 int64_t width=(int64_t)b[2]-b[0],height=(int64_t)b[3]-b[1];
 if(width<=0||height<=0||width>65536||height>65536||(width&15)||(height&15)||read_u32(context,8)!=(unsigned)(width/16))return 0;
 int dx,dz;memcpy(&dx,(char*)context+0x50,4);memcpy(&dz,(char*)context+0x58,4);
 int64_t ox=(int64_t)b[0]+dx,oz=(int64_t)b[1]+dz;
 if(ox< -100000||ox>100000||oz< -100000||oz>100000)return 0;
 *g=(FPSurveyGrid){(unsigned)(width/16),(unsigned)(height/16),1,(float)ox,(float)oz,0};return 1;
}
static int permit_vehicle_water_depth(const int*pixel,void*context,unsigned index,float depth,float floor_height){
 /* Use the worker's local lattice even during partial rebuilds. The extracted
    water surface must be below the actual deck. Bit 28 is shared. */
 if(!atomic_load(&water_world_active)||!pixel||!isfinite(depth)||depth<=1.1f||!isfinite(floor_height))return 0;
 FPSurveyGrid local;
 if(!water_depth_worker_geometry(context,&local))return 0;
 double ix=(double)pixel[0]-local.ox,iz=(double)pixel[1]-local.oz;
 if(!(ix>=0&&iz>=0&&ix<local.nx*16&&iz<local.nz*16))return 0;
 unsigned cx0=(unsigned)ix,cz0=(unsigned)iz;
 if(((uint64_t)(cz0>>4)*local.nx+(cx0>>4))*256+(cz0&15)*16+(cx0&15)!=index)return 0;
 const FPSpanSnapshot *bridges=cached_spans();
 for(unsigned n=0;n<bridges->count;n++){
    float height;
    if(dino_region_connected(bridges->spans,bridges->count,n,pixel[0]+.5f,pixel[1]+.5f,&height)&&
       height>depth+floor_height+.1f&&bridges->generation==atomic_load(&span_generation)){
       atomic_fetch_add(&dino_deck_depths,1);return 1;
    }
 }
 return 0;
}
static size_t emit_vehicle_water_depth(unsigned char*p,uintptr_t target,uintptr_t threshold){
 size_t n=0;const unsigned char pro[]={0x48,0x81,0xec,0xc8,0,0,0};memcpy(p+n,pro,7);n+=7;
 const unsigned char prefixes[]={0x48,0x48,0x48,0x4c,0x4c,0x4c,0x4c},mods[]={0x84,0x8c,0x94,0x84,0x8c,0x94,0x9c};
 for(unsigned i=0;i<7;i++){p[n++]=prefixes[i];p[n++]=0x89;p[n++]=mods[i];p[n++]=0x24;unsigned d=0x28+i*8;memcpy(p+n,&d,4);n+=4;}
 for(unsigned i=0;i<6;i++){unsigned char a[]={0xf3,0x0f,0x7f,(unsigned char)(0x84+i*8),0x24};memcpy(p+n,a,5);n+=5;unsigned d=0x60+i*16;memcpy(p+n,&d,4);n+=4;}
 /* Entry RSP=S-8; after C8 allocation, original [S+30] is [RSP+100]. */
 const unsigned char args[]={0x48,0x8d,0x8c,0x24,0,1,0,0,0x48,0x8b,0xd6,0x44,0x8b,0xc5,0x0f,0x28,0xde,0xf3,0x0f,0x11,0x6c,0x24,0x20,0x48,0xb8};memcpy(p+n,args,sizeof(args));n+=sizeof(args);memcpy(p+n,&target,8);n+=8;
 const unsigned char call[]={0xff,0xd0,0x88,0x84,0x24,0xc0,0,0,0};memcpy(p+n,call,sizeof(call));n+=sizeof(call);
 for(unsigned i=0;i<6;i++){unsigned char a[]={0xf3,0x0f,0x6f,(unsigned char)(0x84+i*8),0x24};memcpy(p+n,a,5);n+=5;unsigned d=0x60+i*16;memcpy(p+n,&d,4);n+=4;}
 for(unsigned i=0;i<7;i++){p[n++]=prefixes[i];p[n++]=0x8b;p[n++]=mods[i];p[n++]=0x24;unsigned d=0x28+i*8;memcpy(p+n,&d,4);n+=4;}
 const unsigned char tail[]={0x48,0x83,0x84,0x24,0xc8,0,0,0,2,0x80,0xbc,0x24,0xc0,0,0,0,0,0x74,0x0a};memcpy(p+n,tail,sizeof(tail));n+=sizeof(tail);
 for(unsigned i=0;i<2;i++){p[n++]=0x0f;p[n++]=0x2f;p[n++]=0x35;intptr_t delta=(intptr_t)threshold-(intptr_t)(p+n+4);if(delta<INT32_MIN||delta>INT32_MAX)return 0;int32_t d=(int32_t)delta;memcpy(p+n,&d,4);n+=4;if(!i){p[n++]=0xf9;p[n++]=0xeb;p[n++]=7;}}
 const unsigned char done[]={0x48,0x8d,0xa4,0x24,0xc8,0,0,0,0xc3};memcpy(p+n,done,sizeof(done));return n+sizeof(done);
}
static int register_vehicle_water_depth(unsigned char*page,uintptr_t base){
 /* The game stores this 1.1 m constant in read-only data. Copy its exact
    bits to the unused space after the unwind record, before sealing the page.
    This keeps the two comparisons in range even on the DLL-owned fallback. */
 float value;
 memcpy(&value,(const void*)(base+wb_refs[388]),sizeof(value));
 if(value!=1.1f)return 0;
 memcpy(page+3936,&value,sizeof(value));
 size_t size=emit_vehicle_water_depth(page+3504,(uintptr_t)&permit_vehicle_water_depth,(uintptr_t)(page+3936));if(!size||size>392)return 0;
 PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+3896);t->BeginAddress=3504;t->EndAddress=3504+(DWORD)size-1;t->UnwindData=3920;
 const unsigned char u[]={1,7,2,0,7,1,25,0};memcpy(page+3920,u,8);if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;vehicle_water_depth_table=t;return 1;
}
