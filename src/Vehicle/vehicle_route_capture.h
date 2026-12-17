/* Bounded read-only classifier evidence. No mutation of native inputs.
   Runs only in the existing guarded source-slope callback, with its current RBP.
   All retained values are copied scalars/bounds, never game pointers. */
#define FP_VEHICLE_SOURCE_CAP 32u
typedef struct {uint64_t flags;float bounds[8];unsigned ready,overlap;} FPVehicleSourceObject;
typedef struct {
 unsigned generation,epoch,overlaps,published,staging,bitmap,block,solid,no_solid,objects,scanned,truncated;
 float x,z,low,high,reference,slope,query_low,query_high;
 FPVehicleSourceObject shapes[16];
} FPVehicleSourceEvidence;
_Static_assert(sizeof(FPVehicleSourceEvidence)==848,"FP204 reader record layout");
static FPVehicleSourceEvidence vehicle_source_evidence[FP_VEHICLE_SOURCE_CAP];
static _Atomic unsigned vehicle_source_count,vehicle_source_attempts;
static SRWLOCK vehicle_source_lock=SRWLOCK_INIT;
static void vehicle_source_capture(const float*xz,void*grid,const void*frame,float slope){
 if(!attached||!atomic_load(&water_world_active)||!xz||!frame||atomic_load(&vehicle_source_count)>=FP_VEHICLE_SOURCE_CAP||atomic_load(&vehicle_source_attempts)>=4096)return;
 const FPSpanSnapshot*sp=cached_spans();unsigned overlaps=0;float low=INFINITY,high=-INFINITY;
 for(unsigned i=0;i<sp->count;i++){float y;if(cached_span_height(sp,i,xz[0],xz[1],-1000000,&y)){overlaps++;low=fminf(low,y);high=fmaxf(high,y);}}
 if(!overlaps||atomic_fetch_add(&vehicle_source_attempts,1)>=4096)return;
 uintptr_t fp=(uintptr_t)frame;if(fp<0x10100||!readable((void*)(fp-0x100),0x7a0)||!readable(grid,0xa00))return;
 FPSurveyGrid g;if(!survey_grid(grid,&g)||fabsf(g.step-1)>.0001f||read_u32(grid,0x9f4)!=15)return;
 float fx=floorf((xz[0]-g.ox)/g.step),fz=floorf((xz[1]-g.oz)/g.step);
 if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=g.nx*16.f||fz>=g.nz*16.f)return;
 unsigned x=(unsigned)fx,z=(unsigned)fz;size_t cell=((size_t)(z>>4)*g.nx+(x>>4))*256+(z&15)*16+(x&15);
 if(cell>(UINTPTR_MAX-g.flags)/4||!readable((void*)(g.flags+cell*4),4))return;
 unsigned block=*((const unsigned char*)frame-0xc0),solid=*((const unsigned char*)frame-0xb9),no_solid=*((const unsigned char*)frame-0xa0);
 if(!TryAcquireSRWLockExclusive(&vehicle_source_lock))return;
 unsigned count=atomic_load(&vehicle_source_count);if(count>=FP_VEHICLE_SOURCE_CAP)goto finish;
 unsigned bucket=0;for(unsigned i=0;i<count;i++)if((vehicle_source_evidence[i].block!=0)==(block!=0)&&(vehicle_source_evidence[i].overlaps>1)==(overlaps>1))bucket++;
 if(bucket>=(overlaps>1?4u:12u))goto finish;
 for(unsigned i=0;i<count;i++){const FPVehicleSourceEvidence*e=&vehicle_source_evidence[i];if(e->block==block&&e->overlaps==overlaps&&floorf(e->x/16)==floorf(xz[0]/16)&&floorf(e->z/16)==floorf(xz[1]/16))goto finish;}
 FPVehicleSourceEvidence e={0};e.generation=sp->generation;e.epoch=atomic_load(&nature_world_epoch);e.overlaps=overlaps;e.published=read_u32((void*)(g.flags+cell*4),0);e.bitmap=nature_raw_hits(frame,grid);e.block=block;e.solid=solid;e.no_solid=no_solid;e.x=xz[0];e.z=xz[1];e.low=low;e.high=high;e.reference=read_float((void*)(fp-0x68),0);e.slope=slope;e.query_low=read_float(frame,0x84);e.query_high=read_float(frame,0x94);
 uintptr_t output=read_pointer(frame,0x670);unsigned index=read_u32(frame,0x640);
 if(index<65536&&readable((void*)output,16)){uintptr_t words=read_pointer((void*)output,8);if(index<=(UINTPTR_MAX-words)/4&&readable((void*)(words+(size_t)index*4),4))e.staging=read_u32((void*)(words+(size_t)index*4),0);}
 uintptr_t list=read_pointer(frame,0x638);
 if(readable((void*)list,16)){
  uint64_t size=read_pointer((void*)list,0);uintptr_t rows=read_pointer((void*)list,8);
  if(size<=4096){unsigned scan=(unsigned)(size<128?size:128);e.truncated=size>scan;
   if(!scan||readable((void*)rows,scan*32))for(unsigned i=0;i<scan;i++){
    const void*entry=(void*)(rows+i*32);uint64_t flags=read_pointer(entry,0x18);e.scanned++;
    if(flags&(UINT64_C(1)<<50))continue;uintptr_t wrapper=read_pointer(entry,8);if(!readable((void*)wrapper,0x30)||*(unsigned char*)wrapper!=1)continue;
    float b[8];memcpy(b,(void*)(wrapper+0x10),32);unsigned valid=1;for(unsigned k=0;k<3;k++)if(!isfinite(b[k])||!isfinite(b[k+4])||b[k]>b[k+4])valid=0;
    if(!valid||b[0]>xz[0]+.5f||b[4]<xz[0]-.5f||b[2]>xz[1]+.5f||b[6]<xz[1]-.5f)continue;
    if(e.objects<16){FPVehicleSourceObject*o=&e.shapes[e.objects++];o->flags=flags;memcpy(o->bounds,b,32);o->ready=o->overlap=1;}else e.truncated=1;
   }
  }
 }
 if(e.generation==atomic_load(&span_generation)&&e.epoch==atomic_load(&nature_world_epoch)&&atomic_load(&water_world_active)){vehicle_source_evidence[count]=e;atomic_store_explicit(&vehicle_source_count,count+1,memory_order_release);}
finish:ReleaseSRWLockExclusive(&vehicle_source_lock);
}
