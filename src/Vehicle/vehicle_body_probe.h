/* Confirmed CarPhysics update. Observe only; never force physics modes. */
typedef void (*FPCarUpdate)(void *,float,const void *,void *);
static FPCarUpdate original_car_update;
typedef struct { uintptr_t body; unsigned valid,f8,fc,flags; float pos[4],translation[4]; } FPCarBody;
static volatile LONG car_notes,car_scopes;
static DWORD car_last;
static SRWLOCK car_lock=SRWLOCK_INIT;
static FPCarBody read_car_body(const void *record){
    FPCarBody out={0};
    if(!ranger_readable(record,0x100))return out;
    out.body=read_pointer(record,8);out.f8=((const unsigned char*)record)[0xf8];out.fc=((const unsigned char*)record)[0xfc];
    if(!ranger_readable((void*)out.body,0x1e0))return out;
    const unsigned char *b=(const unsigned char*)out.body;float local[4],m[4][4];
    memcpy(local,b+0x1d0,16);memcpy(m,b+0x90,64);memcpy(out.translation,m[3],16);
    for(unsigned i=0;i<4;i++)out.pos[i]=(local[2]*m[2][i]+local[1]*m[1][i])+(local[0]*m[0][i]+m[3][i]);
    out.flags=read_u32(b,0x24);out.valid=isfinite(out.pos[0])&&isfinite(out.pos[1])&&isfinite(out.pos[2]);return out;
}
static void observe_car_update(void *manager,float dt,const void *key,void *record){
#ifdef FP_WIDE_CAPACITY
    if(FP_WIDE_TRACE_ENABLED&&atomic_load(&water_world_active)){
        FPCarBody body=read_car_body(record);
        if(body.valid)fp_wide_record(FP_WIDE_VEHICLE,(uintptr_t)manager,body.body,
            body.pos[0],body.pos[1],body.pos[2],0,0,body.flags);
    }
#endif
    if(!FP_VEHICLE_OBSERVATIONS){original_car_update(manager,dt,key,record);return;}
    /* Forward exactly once, including when diagnostics are exhausted. */
    int selected=0;FPCarBody before={0};FPVehicleFootprint footprint={0};unsigned sample=0;uint64_t id=0;
    if(InterlockedCompareExchange(&car_notes,0,0)<384&&TryAcquireSRWLockExclusive(&car_lock)){
        DWORD now=GetTickCount();
        if(car_notes<384&&(!car_notes||(DWORD)(now-car_last)>=1000)&&car_scopes<65536){
            InterlockedIncrement(&car_scopes);before=read_car_body(record);
            if(before.valid&&vehicle_footprint(before.pos[0],before.pos[2],&footprint)){
                selected=1;sample=(unsigned)InterlockedIncrement(&car_notes);car_last=now;
                if(ranger_readable(key,8))id=read_pointer(key,0);
            }
        }
        ReleaseSRWLockExclusive(&car_lock);
    }
    original_car_update(manager,dt,key,record);
    if(!selected)return;
    FPCarBody after=read_car_body(record);char line[1000];
    snprintf(line,sizeof(line),"FP143 BODY tick=%lu sample=%u key=%llx record=%llx dt=%.6f before_valid=%u after_valid=%u before_body=%llx after_body=%llx before=%.4f,%.4f,%.4f after=%.4f,%.4f,%.4f translation_before=%.4f,%.4f,%.4f translation_after=%.4f,%.4f,%.4f f8=%u,%u fc=%u,%u flags=%08x,%08x span=%u deck=%.4f distance=%.4f;unchanged\r\n",
        (unsigned long)GetTickCount(),sample,(unsigned long long)id,(unsigned long long)(uintptr_t)record,dt,before.valid,after.valid,
        (unsigned long long)before.body,(unsigned long long)after.body,before.pos[0],before.pos[1],before.pos[2],after.pos[0],after.pos[1],after.pos[2],
        before.translation[0],before.translation[1],before.translation[2],after.translation[0],after.translation[1],after.translation[2],before.f8,after.f8,before.fc,after.fc,before.flags,after.flags,footprint.span,footprint.deck,footprint.distance);
    startup_log_line(line);
}
