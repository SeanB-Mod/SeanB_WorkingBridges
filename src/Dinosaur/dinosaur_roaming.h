/* Forecast only the next two normal steps. The movement callback samples
   the ground outside the lock. Only the existing edge check can release
   support, and only if the real step matches the forecast within 25 mm. */
static void dino_predict_landing(const FPSpanSnapshot *s,const FPDinosaurContact *c,
                                 float x,float z,DWORD now){
    float dx=x-c->x,dz=z-c->z,d2=dx*dx+dz*dz;
    if(d2<.000001f||d2>.25f)return;
    FPDinoLanding *q=&dino_landings[(c->id^(c->id>>32))&255];
    if(q->actor==c->id&&q->generation==s->generation&&q->span==c->span&&
       (q->pending||(!q->predicted&&now-q->checked<=250)))return;
    float ex,ez,nx,nz,h,n[3];
    const FPSpan *a=s->spans+c->span;
    float px=x+dx,pz=z+dz;
    if(!dinosaur_edge_point(a,px,pz,&ex,&ez,&nx,&nz)&&
       !dinosaur_edge_point(a,px+dx,pz+dz,&ex,&ez,&nx,&nz))return;
    if(!dinosaur_span_surface(a,ex,ez,&h,n))return;
    float sx=ex+.03f*nx,sz=ez+.03f*nz,bx=ex+.51f*nx,bz=ez+.51f*nz;
    if(q->actor==c->id&&q->generation==s->generation&&q->span==c->span&&
       now-q->checked<=250&&hypotf(q->x-sx,q->z-sz)<.025f&&
       hypotf(q->bx-bx,q->bz-bz)<.025f)return;
    *q=(FPDinoLanding){c->id,++dino_landing_serial,s->generation,c->span,1,0,
                       sx,sz,bx,bz,h,NAN,1};
    atomic_store(&dino_landing_pending,1);
}

/* Observation only. Count where steering would have applied, while
   feeding the original native coordinates to the controller. Both adjoining
   legs must stay inside the same convex span. Never change an exit,
   a destination, a deck handoff or the native route buffer. */
static int dino_side_candidate(const FPSpanSnapshot *s,const FPDinosaurContact *c,
                           const float point[4],const float after[3]){
    const FPSpan *a=s->spans+c->span;
    float dx=a->bx-a->ax,dz=a->bz-a->az,len=hypotf(dx,dz);
    if(c->seam||!(len>4.f)||!(a->half_width>1.f))return 0;
    dx/=len;dz/=len;
    float x=point[0],z=point[2],u=(x-a->ax)*dx+(z-a->az)*dz;
    float side=(z-a->az)*dx-(x-a->ax)*dz,gap=a->half_width-fabsf(side);
    if(!(gap>=0.f&&gap<.5f&&u>2.f&&u<len-2.f))return 0;
    float nx=side>0?-dz:dz,nz=side>0?dx:-dx;
    float along=(x-c->x)*dx+(z-c->z)*dz;
    float onward=(after[0]-x)*dx+(after[2]-z)*dz;
    if(!(along*onward>0.f)||fabsf(along)<.1f||fabsf(onward)<.1f)return 0;
    float h,n[3];
    if(!dinosaur_span_surface(a,after[0],after[2],&h,n)||
       !dinosaur_span_surface(a,x,z,&h,n))return 0;
    for(unsigned i=0;i<s->count;i++){
        float y;
        if(i!=c->span&&fp_span_height_with_padding(s->spans+i,x+nx*gap,z+nz*gap,
           -1000000.f,.35f,&y)&&fabsf(y-h)<=FP_DINOSAUR_SUPPORT_TOLERANCE)return 0;
    }
    return 1;
}
