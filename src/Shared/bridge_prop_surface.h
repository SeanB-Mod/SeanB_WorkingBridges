/* FP202: owned bridge-prop transform only, at the guarded B134CF call.
   The caller's native connection provider is live input. Kind0 is its exact
   linear height formula (B05CCD..B05D26); kind2 is constant. No terrain query,
   retained pointer, frame polling, physics-result synthesis or route edit. */
typedef float *(*FPPropTransform)(void*,float*,const float*);
static FPPropTransform original_prop_transform;
static int bridge_prop_name(const void*record){
 if(!readable(record,24))return 0;uintptr_t name=read_pointer(record,0);if(name<65536||name>UINT64_C(0x7fffffffffff))return 0;
 const char *p=(const char*)name;
 return !strcmp(p,"FP_Bridge_Collider_Small")||!strcmp(p,"FP_Bridge_Collider_Medium")||!strcmp(p,"FP_Bridge_Collider_Large");
}
static int bridge_prop_tilt(float*m,float gx,float gz){
 if(!m||!isfinite(gx)||!isfinite(gz))return 0;
 float n[3]={-gx,1,-gz};float l=sqrtf(gx*gx+1+gz*gz);if(!isfinite(l)||l<=0)return 0;
 for(unsigned i=0;i<3;i++)n[i]/=l;
 float right[3]={m[0],gx*m[0]+gz*m[2],m[2]};l=sqrtf(right[0]*right[0]+right[1]*right[1]+right[2]*right[2]);
 if(!isfinite(l)||l<.0001f)return 0;for(unsigned i=0;i<3;i++)right[i]/=l;
 float forward[3]={right[1]*n[2]-right[2]*n[1],right[2]*n[0]-right[0]*n[2],right[0]*n[1]-right[1]*n[0]};
 if(forward[0]*m[8]+forward[2]*m[10]<=0)return 0;
 for(unsigned i=0;i<3;i++){m[i]=right[i];m[4+i]=n[i];m[8+i]=forward[i];}return 1;
}
static float *bridge_prop_transform(void*curve,float*matrix,const float*parameter,const void*prop){
 float *result=original_prop_transform(curve,matrix,parameter);
 if(result!=matrix||!bridge_prop_name(prop)||!readable(curve,0x20))return result;
 uintptr_t provider=read_pointer(curve,8);if(!readable((void*)provider,0x70))return result;
 if(read_pointer(curve,0x10)!=0)return result;
 unsigned kind=read_u32((void*)provider,0);if(kind==2)return result;if(kind!=0)return result;
 float denominator=read_float((void*)provider,0x30),a=read_float((void*)provider,0x40),b=read_float((void*)provider,0x50);
 if(!isfinite(denominator)||!isfinite(a)||!isfinite(b)||denominator<=.000001f)return result;
 float delta=(b-a)/denominator;float gx=delta*read_float((void*)provider,0x20),gz=delta*read_float((void*)provider,0x24);
 (void)bridge_prop_tilt(matrix,gx,gz);return result;
}
static size_t emit_bridge_prop_relay(unsigned char*out,uintptr_t target){
 const unsigned char code[]={0x49,0x89,0xf9,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xe0};
 memcpy(out,code,sizeof(code));memcpy(out+5,&target,8);return sizeof(code);
}

/* FP203: owned floor colliders cover native junction trims as well. Native
   prop selection expands spacing to fit its interval. Round the local budget
   upward to a spacing multiple so physical3D distance never exceeds the
   requested spacing, including short spans and leftover fractions. */
typedef void (*FPPropGenerate)(void*,void*,const float*,unsigned char,unsigned char,const float*);
static FPPropGenerate original_prop_generate;
static void bridge_prop_generate(void*builder,void*curve,const float*range,unsigned char kind,unsigned char side,const float*limit){
 float previous=0;int changed=0;_Alignas(16) float coverage[4];const float*effective_range=range;
 if(readable(builder,0x10)&&readable(curve,0x20)){
  uintptr_t element=read_pointer(builder,8);
  if(readable((void*)element,0x1f0)&&read_pointer((void*)element,0x1e8)==1){
   const void*prop=(void*)read_pointer((void*)element,0x1e0);
   if(bridge_prop_name(prop)){
    if(readable(range,16)){memcpy(coverage,range,16);coverage[0]=coverage[1]=0;effective_range=coverage;}
    uintptr_t provider=read_pointer(curve,8);previous=read_float(curve,0x18);float physical=previous;
    if(readable((void*)provider,0x70)&&read_u32((void*)provider,0)==0&&read_pointer(curve,0x10)==0){
     float denominator=read_float((void*)provider,0x30),a=read_float((void*)provider,0x40),b=read_float((void*)provider,0x50);
     if(isfinite(denominator)&&denominator>.000001f&&isfinite(a)&&isfinite(b)){
      float v=(b-a)/denominator,gx=v*read_float((void*)provider,0x20),gz=v*read_float((void*)provider,0x24);
      physical=previous*sqrtf(1+gx*gx+gz*gz);
     }
    }
    float spacing=read_float(prop,8);
    if(isfinite(previous)&&previous>0&&isfinite(physical)&&physical>=previous&&isfinite(spacing)&&spacing>0&&spacing<=4.2f){
     float budget=nextafterf(ceilf(physical/spacing)*spacing,INFINITY);
     if(isfinite(budget)){memcpy((char*)curve+0x18,&budget,4);changed=1;}
    }
   }
  }
 }
 original_prop_generate(builder,curve,effective_range,kind,side,limit);
 if(changed)memcpy((char*)curve+0x18,&previous,4);
}
