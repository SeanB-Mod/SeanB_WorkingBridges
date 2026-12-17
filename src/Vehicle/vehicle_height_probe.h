/* Three caller-scoped route-target/avoidance terrain samples in the vehicle
   controller. Observation only: the stock sampler always supplies the result. */
typedef float (*FPVehicleHeightFn)(const float*,void*,void*);
static FPVehicleHeightFn original_vehicle_height;
typedef struct { int x,z; } FPVehicleHeightKey;
static volatile LONG vehicle_height_calls[3];
static unsigned vehicle_height_notes[3];
static FPVehicleHeightKey vehicle_height_keys[3][32];
static SRWLOCK vehicle_height_lock=SRWLOCK_INIT;
static float observe_vehicle_height(unsigned site,const float *xz,void *grid,void *terrain){
    float ground=original_vehicle_height(xz,grid,terrain);
#ifdef FP_WIDE_CAPACITY
    fp_wide_record(FP_WIDE_VEHICLE_TERRAIN,(uintptr_t)grid,0,xz[0],ground,xz[1],0,0,site);
#endif
    /* Once the capture budget expires, only the original call remains. */
    if(InterlockedCompareExchange(&vehicle_height_calls[site],0,0)>=16384)return ground;
    LONG call=InterlockedIncrement(&vehicle_height_calls[site]);
    if(call==1){char line[160];snprintf(line,sizeof(line),
        "FP139 VEHICLE_HEIGHT site=%u reached;stock result retained\r\n",site);startup_log_line(line);}
    if(call>16384||!isfinite(ground)||!isfinite(xz[0])||!isfinite(xz[1]))return ground;
    float deck;
    if(!cached_max_deck(cached_spans(),xz[0],xz[1],&deck))return ground;
    float fx=floorf(xz[0]/5.f),fz=floorf(xz[1]/5.f);
    if(fx < -1000000.f||fx > 1000000.f||fz < -1000000.f||fz > 1000000.f)return ground;
    FPVehicleHeightKey key={(int)fx,(int)fz};
    if(!TryAcquireSRWLockExclusive(&vehicle_height_lock))return ground;
    unsigned count=vehicle_height_notes[site],fresh=count<32;
    for(unsigned i=0;i<count;i++)if(vehicle_height_keys[site][i].x==key.x&&vehicle_height_keys[site][i].z==key.z)fresh=0;
    if(fresh){vehicle_height_keys[site][count]=key;vehicle_height_notes[site]=count+1;}
    ReleaseSRWLockExclusive(&vehicle_height_lock);
    if(fresh){char line[256];snprintf(line,sizeof(line),
        "FP139 VEHICLE_HEIGHT site=%u sample=%u x=%.3f z=%.3f ground=%.3f deck=%.3f delta=%.3f;unchanged\r\n",
        site,count+1,xz[0],xz[1],ground,deck,deck-ground);startup_log_line(line);}
    return ground;
}
static float vehicle_height_avoidance(const float *xz,void *g,void *t){return observe_vehicle_height(0,xz,g,t);}
static float vehicle_height_target(const float *xz,void *g,void *t){return observe_vehicle_height(1,xz,g,t);}
static float vehicle_height_route(const float *xz,void *g,void *t){return observe_vehicle_height(2,xz,g,t);}
