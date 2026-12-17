/* Correlated observations at existing AI pose and car ground-ray calls.
   No extra engine calls. Opaque controller bytes are not labelled as modes. */
typedef struct {void *provider,*record,*manager;const float *position;} FPVehicleContext;
static float actual_curve_floor(const float*,const FPVehicleContext*,float);
/* Current AI record+08 is the native vehicle key. The controller's
   manager+2D0 owns the exact map used by151B1C0/830DF0. Read its current rigid
   body's world translation, not the provider's planar Y=0. No game function,
   allocation, lock, timer, OS query or retained pointer. */
static uint32_t vehicle_state_hash(uint32_t key){
 uint32_t v=key*0x1001u;v=(v^(v>>22))*0x11u;v=(v^(v>>9))*0x401u;v=(v^(v>>2))*0x81u;return v^(v>>12);
}
static _Thread_local unsigned vehicle_body_stage;
static int vehicle_physical_position(const FPVehicleContext*ctx,float out[3]){
 vehicle_body_stage=1;
 /* The live Ranger CarAI manager is a different native class from the legacy
    controller below. Its CarPhysics map has512-byte rows and a16-byte key
    prefix, verified at1594018 and830F90. Never interpret its+2D0 count as a pointer. */
 if(ctx&&readable(ctx->manager,0x370)&&readable(ctx->record,12)&&guest_context_base&&read_pointer(ctx->manager,0)==guest_context_base+wb_refs[382]){
  vehicle_body_stage=2;
  unsigned key=read_u32(ctx->record,8);uintptr_t physics=read_pointer(ctx->manager,0x310);if(!readable((void*)physics,0x3c0))return 0;
  const void*map=(void*)(physics+0x3a0);uint64_t count=read_pointer(map,8),capacity=read_pointer(map,0x10),data=read_pointer(map,0x18);
  vehicle_body_stage=3;
  if(!count||capacity<8||capacity>65536||count>capacity||(capacity&(capacity-1)))return 0;size_t prefix=((size_t)(capacity>>3)+15)&~(size_t)15;
  vehicle_body_stage=4;
  if(!readable((void*)data,prefix+(size_t)capacity*512))return 0;unsigned slot=vehicle_state_hash(key)&(unsigned)(capacity-1);
  vehicle_body_stage=5;
  for(unsigned probe=0;probe<64&&probe<capacity;probe++,slot=(slot+1)&(unsigned)(capacity-1)){
   uint64_t bits=read_pointer((void*)data,(slot>>6)*8);if(!(bits&(UINT64_C(1)<<(slot&63))))return 0;const void*row=(void*)(data+prefix+(size_t)slot*512);if(read_u32(row,0)!=key)continue;
   vehicle_body_stage=6;
   uintptr_t native_body=read_pointer(row,0x18);if(!readable((void*)native_body,0xd0))return 0;memcpy(out,(char*)native_body+0xc0,12);return isfinite(out[0])&&isfinite(out[1])&&isfinite(out[2]);
  }return 0;
 }

 vehicle_body_stage=7;
 if(!ctx||!readable(ctx->manager,0x2d8)||!readable(ctx->record,12))return 0;
 unsigned key=read_u32(ctx->record,8);if(key==UINT32_MAX)return 0;
 uintptr_t manager=read_pointer(ctx->manager,0x2d0);if(!readable((void*)manager,0x370))return 0;
 vehicle_body_stage=8;
 const void*map=(const void*)(manager+0x350);uint64_t count=read_pointer(map,8),capacity=read_pointer(map,0x10),data=read_pointer(map,0x18);
 if(!count||capacity<8||capacity>65536||count>capacity||(capacity&(capacity-1)))return 0;
 size_t prefix=((size_t)(capacity>>3)+7)&~(size_t)7;
 if(!readable((void*)data,prefix+(size_t)capacity*0xe0))return 0;
 vehicle_body_stage=9;
 uintptr_t rows=data+prefix;unsigned slot=vehicle_state_hash(key)&(unsigned)(capacity-1);
 for(unsigned probe=0;probe<64&&probe<capacity;probe++,slot=(slot+1)&(unsigned)(capacity-1)){
  uint64_t bits=read_pointer((void*)data,(slot>>6)*8);if(!(bits&(UINT64_C(1)<<(slot&63))))return 0;
  const void*row=(const void*)(rows+(size_t)slot*0xe0);
  if(read_u32(row,0)!=key)continue;
  uintptr_t body=read_pointer(row,0x18);if(!readable((void*)body,0xd0))return 0;
  memcpy(out,(const char*)body+0xc0,12);
  return isfinite(out[0])&&isfinite(out[1])&&isfinite(out[2])&&fabsf(out[0])<=100000&&fabsf(out[1])<=100000&&fabsf(out[2])<=100000;
 }
 return 0;
}
static float vehicle_current_bridge_height(const float*xz,const FPVehicleContext*ctx,float original){
 if(!atomic_load(&water_world_active)||!xz||!ctx||!readable(ctx->position,16))return original;
 float planar[3];memcpy(planar,ctx->position,12);
 if(!isfinite(xz[0])||!isfinite(xz[1])||!isfinite(planar[0])||!isfinite(planar[2])||fabsf(xz[0]-planar[0])>.02f||fabsf(xz[1]-planar[2])>.02f)return original;
 const FPSpanSnapshot*sp=cached_spans();int inside=0;
 for(unsigned i=0;i<sp->count;i++){float y;if(cached_span_height(sp,i,xz[0],xz[1],-1000000.f,&y)){inside=1;break;}}
 if(!inside)return original;
 float physical[3];if(!vehicle_physical_position(ctx,physical))return original;
 float dx=physical[0]-xz[0],dz=physical[2]-xz[1];if(dx*dx+dz*dz>16.f)return original;
 unsigned found=0;float chosen=0;
 for(unsigned i=0;i<sp->count;i++){
  float y;if(!cached_span_height(sp,i,xz[0],xz[1],-1000000.f,&y))continue;
  float clearance=physical[1]-y;if(clearance<-.25f||clearance>3.f)continue;
  if(found&&fabsf(y-chosen)>.02f)return original;chosen=y;found=1;
 }
 return found?chosen:original;
}

typedef struct {unsigned span;float distance,deck,margin;} FPVehicleFootprint;
static int vehicle_footprint(float x,float z,FPVehicleFootprint *out){
    const FPSpanSnapshot *s=cached_spans();float best=144.f;int found=0;
    if(!isfinite(x)||!isfinite(z))return 0;
    for(unsigned i=0;i<s->count;i++){
        const FPSpan *p=&s->spans[i];float dx=p->bx-p->ax,dz=p->bz-p->az,l=dx*dx+dz*dz;
        if(!isfinite(l)||l<.25f)continue;
        float t=((x-p->ax)*dx+(z-p->az)*dz)/l;t=fminf(1,fmaxf(0,t));
        float ex=x-p->ax-t*dx,ez=z-p->az-t*dz,d=ex*ex+ez*ez;
        if(d<best){best=d;found=1;*out=(FPVehicleFootprint){i,sqrtf(d),p->ay+t*(p->by-p->ay),p->half_width+.75f-sqrtf(d)};}
    }
    return found;
}
static SRWLOCK combined_lock=SRWLOCK_INIT;
static volatile LONG combined_notes[2];
static DWORD combined_last[2];
static volatile LONG combined_armed,combined_arm_checks,combined_ray_scopes;
static int combined_slot(unsigned kind,unsigned *slot){
    if(InterlockedCompareExchange(&combined_notes[kind],0,0)>=384)return 0;
    if(!TryAcquireSRWLockExclusive(&combined_lock))return 0;
    DWORD now=GetTickCount();int ok=combined_notes[kind]<384&&(!combined_notes[kind]||(DWORD)(now-combined_last[kind])>=1000);
    if(ok){combined_last[kind]=now;*slot=(unsigned)InterlockedIncrement(&combined_notes[kind]);}
    ReleaseSRWLockExclusive(&combined_lock);return ok;
}
static float vehicle_height_context(const float *xz,void *grid,void *terrain,const FPVehicleContext *ctx){
    float ground=original_vehicle_height(xz,grid,terrain);unsigned sample;
    ground=actual_curve_floor(xz,ctx,vehicle_current_bridge_height(xz,ctx,ground));
    if(!FP_VEHICLE_OBSERVATIONS)return ground;
    if(InterlockedCompareExchange(&combined_notes[0],0,0)>=384)return ground;
    int armed=InterlockedCompareExchange(&combined_armed,0,0)!=0;
    if(armed&&!combined_slot(0,&sample))return ground;
    if(!armed&&(InterlockedCompareExchange(&combined_arm_checks,0,0)>=16384||InterlockedIncrement(&combined_arm_checks)>16384))return ground;
    /* Position/quaternion are the caller-owned 32-byte provider output at
       RBP-90/RBP-80, verified by the virtual slot38 producer and its consumer. */
    float pos[4],quat[4];memcpy(pos,ctx->position,16);memcpy(quat,ctx->position-4,16);
    FPVehicleFootprint f;int in_vicinity=vehicle_footprint(pos[0],pos[2],&f);
    if(!armed){if(!in_vicinity)return ground;InterlockedCompareExchange(&combined_armed,1,0);if(!combined_slot(0,&sample))return ground;}
    uint64_t uid=0;uint32_t index=0,transform=0,status=0;uintptr_t vt=0;
    int record_ok=ranger_readable(ctx->record,0x18),provider_ok=ranger_readable(ctx->provider,8);
    if(record_ok){uid=read_pointer(ctx->record,0);index=read_u32(ctx->record,8);transform=read_u32(ctx->record,0x10);status=read_u32(ctx->record,0x14);}
    if(provider_ok)vt=read_pointer(ctx->provider,0);
    uintptr_t base=(uintptr_t)GetModuleHandleW(NULL);
    char line[700];snprintf(line,sizeof(line),
        "FP143 LOGICAL tick=%lu sample=%u uid=%llx record=%u index=%u transform=%u status14=%08x provider=%llx in_vicinity=%u span=%u pos=%.4f,%.4f,%.4f quat=%.4f,%.4f,%.4f,%.4f distance=%.4f nominal_margin=%.4f deck=%.4f ground=%.4f;unchanged\r\n",
        (unsigned long)GetTickCount(),sample,(unsigned long long)uid,record_ok,index,transform,status,
        (unsigned long long)(vt>=base?vt-base:vt),in_vicinity,in_vicinity?f.span:0,
        pos[0],pos[1],pos[2],quat[0],quat[1],quat[2],quat[3],in_vicinity?f.distance:0,in_vicinity?f.margin:0,in_vicinity?f.deck:0,ground);
    startup_log_line(line);return ground;
}
static size_t emit_vehicle_context_relay(unsigned char *p,uintptr_t target){
    /* Windows x64 stack alignment/shadow space plus four borrowed pointers.
       No nonvolatile register is changed. XMM0 remains the native float result. */
    const unsigned char code[]={0x48,0x83,0xec,0x58,
        0x48,0x89,0x7c,0x24,0x20,0x4c,0x89,0x7c,0x24,0x28,
        0x4c,0x89,0x74,0x24,0x30,0x48,0x8d,0x45,0x80,
        0x48,0x89,0x44,0x24,0x38,0x4c,0x8d,0x4c,0x24,0x20,
        0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0,0x48,0x83,0xc4,0x58,0xc3};
    memcpy(p,code,sizeof(code));memcpy(p+35,&target,8);return sizeof(code);
}
static PRUNTIME_FUNCTION vehicle_context_table;
static int register_vehicle_context(unsigned char *page,unsigned region_offset,size_t region_size){
    PRUNTIME_FUNCTION t=(PRUNTIME_FUNCTION)(void*)(page+336);
    t->BeginAddress=144;t->EndAddress=144+(DWORD)emit_vehicle_context_relay(page+144,(uintptr_t)&vehicle_height_context);t->UnwindData=352;
    if(t->EndAddress>region_offset||region_offset>336||region_size>336-region_offset)return 0;
    const unsigned char u[]={1,4,1,0,4,0xa2,0,0};memcpy(page+352,u,8);
    if(!RtlAddFunctionTable(t,1,(DWORD64)(uintptr_t)page))return 0;vehicle_context_table=t;return 1;
}

static int vehicle_physical_layout_valid(uintptr_t base){
 static const unsigned char car_physics_map[]={0x49,0x8b,0x9d,0x10,0x3,0x0,0x0,0x48,0x81,0xc3,0xa0,0x3,0x0,0x0,0x48,0x83,0x7b,0x8,0x0,0x74,0x3c,0x4c,0x8d,0x85,0xf8,0x0,0x0,0x0,0x48,0x8b,0xcb,0x48,0x8d,0x95,0xf0,0x0,0x0,0x0,0xe8};
 if(memcmp((const void*)(base+wb_refs[244]),car_physics_map,sizeof(car_physics_map)))return 0;
 static const unsigned char wb_reader[3][169]={{72,137,92,36,16,72,137,116,36,32,68,137,68,36,24,87,72,131,236,32,72,141,185,80,3,0,0,72,139,242,72,131,127,8,0,116,56,76,141,68,36,48,72,139,207,72,141,84,36,64,232,9,145,40,255,132,192,116,34,72,105,68,36,48,224,0,0,0,72,139,95,16,72,193,235,3,72,131,195,7,72,131,227,248,72,3,95,24,72,3,216,235,2,51,219,72,139,207,232,137,65,8,0,72,139,67,24,72,139,92,36,56,15,40,128,144,0,0,0,15,40,136,160,0,0,0,15,41,6,15,40,128,176,0,0,0,15,41,78,16,15,40,136,192,0,0,0,72,139,198,15,41,70,32,15,41,78,48,72,139,116,36,72,72,131,196,32,95,195},{72,137,92,36,16,72,137,116,36,32,68,137,68,36,24,87,72,131,236,32,72,141,185,80,3,0,0,72,139,242,72,131,127,8,0,116,56,76,141,68,36,48,72,139,207,72,141,84,36,64,232,105,144,40,255,132,192,116,34,72,105,68,36,48,224,0,0,0,72,139,95,16,72,193,235,3,72,131,195,7,72,131,227,248,72,3,95,24,72,3,216,235,2,51,219,72,139,207,232,137,65,8,0,72,139,67,24,72,139,92,36,56,15,40,128,144,0,0,0,15,40,136,160,0,0,0,15,41,6,15,40,128,176,0,0,0,15,41,78,16,15,40,136,192,0,0,0,72,139,198,15,41,70,32,15,41,78,48,72,139,116,36,72,72,131,196,32,95,195},{72,137,92,36,16,72,137,116,36,32,68,137,68,36,24,87,72,131,236,32,72,141,185,80,3,0,0,72,139,242,72,131,127,8,0,116,56,76,141,68,36,48,72,139,207,72,141,84,36,64,232,185,176,40,255,132,192,116,34,72,105,68,36,48,224,0,0,0,72,139,95,16,72,193,235,3,72,131,195,7,72,131,227,248,72,3,95,24,72,3,216,235,2,51,219,72,139,207,232,137,65,8,0,72,139,67,24,72,139,92,36,56,15,40,128,144,0,0,0,15,40,136,160,0,0,0,15,41,6,15,40,128,176,0,0,0,15,41,78,16,15,40,136,192,0,0,0,72,139,198,15,41,70,32,15,41,78,48,72,139,116,36,72,72,131,196,32,95,195}};
#define reader (wb_reader[wb_version])

 if(memcmp((const void*)(base+wb_refs[232]),reader,sizeof(reader)))return 0;
 static const unsigned char lookup[]={0x48,0x89,0x5c,0x24,0x08,0x4c,0x8b,0x51,0x18,0x49,0x8b,0xd8,0x4c,0x8b,0x59,0x10,0x44,0x8b,0x02,0x4d,0x8b,0xcb,0x41,0x69,0xc0,0x01,0x10,0x00,0x00,0x49,0xc1,0xe9,0x03,0x49,0x83,0xc1,0x07,0x49,0x83,0xe1,0xf8,0x4d,0x03,0xca,0x8b,0xc8,0xc1,0xe9,0x16,0x33,0xc8,0x6b,0xc1,0x11,0x8b,0xc8,0xc1,0xe9,0x09,0x33,0xc8,0x69,0xc1,0x01,0x04,0x00,0x00,0x8b,0xc8,0xc1,0xe9,0x02,0x33,0xc8,0x69,0xc1,0x81,0x00,0x00,0x00,0x8b,0xc8,0x48,0xc1,0xe8,0x0c,0x48,0x33,0xc1,0x49,0x8d,0x4b,0xff,0x48,0x23,0xc1,0x0f,0xb6,0xc8,0x80,0xe1,0x3f,0x0f,0xb6,0xd1,0x48,0x8b,0xc8,0x48,0xc1,0xe9,0x06,0x49,0x8b,0x0c,0xca,0x48,0x0f,0xa3,0xd1,0x73,0x3a,0x66,0x0f,0x1f,0x44,0x00,0x00,0x48,0x69,0xc8,0xe0,0x00,0x00,0x00,0x46,0x3b,0x04,0x09,0x74,0x32,0x48,0x8d,0x48,0x01,0x33,0xc0,0x49,0x3b,0xcb,0x48,0x0f,0x45,0xc1,0x0f,0xb6,0xc8,0x80,0xe1,0x3f,0x0f,0xb6,0xd1,0x48,0x8b,0xc8,0x48,0xc1,0xe9,0x06,0x49,0x8b,0x0c,0xca,0x48,0x0f,0xa3,0xd1,0x72,0xcc,0x48,0x89,0x03,0x32,0xc0,0x48,0x8b,0x5c,0x24,0x08,0xc3,0x48,0x89,0x03,0xb0,0x01,0x48,0x8b,0x5c,0x24,0x08,0xc3};
 if(memcmp((const void*)(base+wb_refs[70]),lookup,sizeof(lookup)))return 0;
 return 1;
}

#undef reader
