/* Read the same selected 2D layers as 0x14163acd0..ad18. No writes.
   The native loop uses global cell X/Z,64-byte layer descriptors,8-byte
   bit words, column&63 and the live shift at image RVA0x3538ed0. */
typedef struct {unsigned status,profile,hits,layers,x,z,words,shift;} FPBitmapObservation;
static FPBitmapObservation obstacle_bitmap(const float *xz,const void *grid,const void *frame,unsigned shift){
    FPBitmapObservation o={1,0,0,0,0,0,0,shift};
    if(shift!=6){o.status=2;return o;}
    if(!obstacle_readable(grid,0x9f8)){o.status=3;return o;}
    o.profile=read_u32(grid,0x9f4);
    float step=read_float(grid,0x2ec),ox=read_float(grid,0x3f0),oz=read_float(grid,0x3f8);
    unsigned width=read_u32(grid,0x2f0),height=read_u32(grid,0x2f4);
    if(!width||!height||width>65536||height>65536||!isfinite(step)||fabsf(step-1)>.0001f||!isfinite(ox)||!isfinite(oz)){o.status=4;return o;}
    float fx=floorf((xz[0]-ox)/step),fz=floorf((xz[1]-oz)/step);
    if(!isfinite(fx)||!isfinite(fz)||fx<0||fz<0||fx>=width||fz>=height){o.status=5;return o;}
    o.x=(unsigned)fx;o.z=(unsigned)fz;
    uintptr_t vector=read_pointer(frame,0x668);
    if(!obstacle_readable((void*)vector,16)){o.status=6;return o;}
    uintptr_t count=read_pointer((void*)vector,0),entries=read_pointer((void*)vector,8);
    if(count>32){o.status=7;return o;}o.layers=(unsigned)count;
    if(count&&!obstacle_readable((void*)entries,count*64)){o.status=8;return o;}
    for(unsigned i=0;i<count;i++){
        unsigned bit=1u<<i;if(!(o.profile&bit))continue;
        const void *layer=(void*)(entries+i*64);
        uintptr_t words=read_pointer(layer,0x10);unsigned stride=read_u32(layer,0x1c);
        if(!stride||stride<(width+63u)/64u||stride>1048576){o.status=9;return o;}
        size_t index=(size_t)o.z*stride+(o.x>>shift);
        if(index>(UINTPTR_MAX-words)/8||!obstacle_readable((void*)(words+index*8),8)){o.status=10;return o;}
        uint64_t word=read_pointer((void*)(words+index*8),0);o.words++;
        if(word&(1ull<<(o.x&63)))o.hits|=bit;
    }
    o.status=0;return o;
}
static FPBitmapObservation observe_live_bitmap(const float *xz,const void *grid,const void *frame){
    const void *p=(char*)GetModuleHandleW(NULL)+wb_refs[391];
    if(!obstacle_readable(p,4)){FPBitmapObservation o={11,0,0,0,0,0,0,0};return o;}
    return obstacle_bitmap(xz,grid,frame,read_u32(p,0));
}
