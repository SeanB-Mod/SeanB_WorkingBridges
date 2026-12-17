#ifndef FP_DINO_REGION_DECK_H
#define FP_DINO_REGION_DECK_H
/* A navigation cell must fit on the actual deck. Square bank joins,
   no rounded extension beyond the ends and no guest padding. */
static int dino_region_inside(const FPSpan *p,float x,float z,float *y){
    float dx=p->bx-p->ax,dz=p->bz-p->az,len2=dx*dx+dz*dz;
    if(!isfinite(len2)||len2<.25f||!(p->half_width>.5f))return 0;
    float along=(x-p->ax)*dx+(z-p->az)*dz;
    if(!(along>=0&&along<=len2))return 0;
    return fp_span_height_with_padding(p,x,z,-1000000.f,-.5f,y);
}
/* At an internal side join the inset belongs on the outside of the
   combined footprint. Require a facing, level neighbour within the same
   35 cm seam allowance as the movement code. Never extend a bank end. */
static int dino_region_connected(const FPSpan *spans,unsigned count,unsigned index,
                                  float x,float z,float *y){
    const FPSpan *a=spans+index;
    if(dino_region_inside(a,x,z,y))return 1;
    if(count<2||!(a->half_width>.5f)||
       !fp_span_height_with_padding(a,x,z,-1000000.f,.35f,y))return 0;
    float dx=a->bx-a->ax,dz=a->bz-a->az,l=hypotf(dx,dz);
    float u=((x-a->ax)*dx+(z-a->az)*dz)/l;
    if(!(u>=.5f&&u<=l-.5f))return 0;
    float nx=-dz/l,nz=dx/l;
    float side=(x-a->ax)*nx+(z-a->az)*nz;
    if(side<0){nx=-nx;nz=-nz;side=-side;}
    float ex=x+(a->half_width-side)*nx,ez=z+(a->half_width-side)*nz;
    for(unsigned j=0;j<count;j++){
        if(index==j)continue;
        const FPSpan *b=spans+j;
        float h;
        if(!(b->half_width>.5f)||!fp_span_height_with_padding(b,ex,ez,-1000000.f,.35f,&h)||
           fabsf(h-*y)>FP_DINOSAUR_SUPPORT_TOLERANCE)continue;
        float vx=b->bx-b->ax,vz=b->bz-b->az,m=hypotf(vx,vz);
        float t=((ex-b->ax)*vx+(ez-b->az)*vz)/m;
        if(!(t>=.5f&&t<=m-.5f)||fabsf((vx*dx+vz*dz)/(m*l))<.9f)continue;
        float toward=(b->ax+t*vx/m-ex)*nx+(b->az+t*vz/m-ez)*nz;
        if(toward>0&&fp_span_height_with_padding(b,ex+.5f*nx,ez+.5f*nz,-1000000.f,0,&h)
           &&fabsf(h-*y)<=FP_DINOSAUR_SUPPORT_TOLERANCE)return 1;
    }
    return 0;
}
static unsigned dino_region_grade(const FPSpan *p,float slope,const float limits[3]){
    if(!isfinite(slope))return 0;
    float gradient=fabsf(p->by-p->ay)/hypotf(p->bx-p->ax,p->bz-p->az);
    unsigned mask=0;
    for(unsigned n=0;n<3;n++)
        if(isfinite(limits[n])&&limits[n]>0&&gradient<limits[n]&&slope>=limits[n])
            mask|=0x20u<<n;
    return mask;
}
static unsigned dino_region_permissions(const FPSpan *p,float x,float z,float slope,const float limits[3]){
    float y;
    return dino_region_inside(p,x,z,&y)?dino_region_grade(p,slope,limits):0;
}

#endif
