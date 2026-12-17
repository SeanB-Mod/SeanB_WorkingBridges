/* The animation workers run separately from the movement publisher. Never
   infer support from the XZ footprint alone or dereference a saved manager. */
static int fp_animation_surface(uint64_t id,const float *root,float *height,float normal[3],float accepted[2]){
    if(!id||!atomic_load(&water_world_active))return 0;
    AcquireSRWLockShared(&dinosaur_contact_lock);
    FPDinosaurContact c=dinosaur_contacts[(id^(id>>32))&255];
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    DWORD now=GetTickCount();
    if(c.id!=id||now-c.tick>FP_DINO_POSE_GAP_MS)return 0;
    const FPSpanSnapshot *s=cached_spans();
    if(c.generation!=s->generation||c.span>=s->count)return 0;
    float x=c.x,z=c.z;
    if(root){
        x=root[4];z=root[6];
        if(!isfinite(root[5])||!dinosaur_contact_near(&c,now,x,z))return 0;
    }
    if(!dinosaur_span_surface(&s->spans[c.span],x,z,height,normal)){
        /* A worker may still hold the rejected step. Use only fresh,
           verified contact on the same generation. */
        if(c.seam){
            if(!fp_span_surface(&s->spans[c.span],c.x,c.z,height,normal))return 0;
        }else if(!root||now-c.tick>100||!dinosaur_span_surface(&s->spans[c.span],c.x,c.z,height,normal))return 0;
        x=c.x;z=c.z;
    }
    if(accepted){accepted[0]=x;accepted[1]=z;}
    return !root||root[5]<=*height+FP_DINOSAUR_TRACKED_RISE;
}
static void fp_animation_note(unsigned stage,uint64_t actor,float deck){
    static atomic_uint seen[2];
    if(atomic_load(&seen[stage])>=4||atomic_fetch_add(&seen[stage],1)>=4)return;
    char line[128];
    snprintf(line,sizeof(line),"DINOSAUR DECK ANIMATION stage=%s id=%llx y=%.3f\r\n",
        stage?"foot":"ground",(unsigned long long)actor,deck);
    startup_log_line(line);
}
/* At 312657 the component consumes a 20-byte height/normal/valid record. */
__attribute__((used,noinline)) void fp_deck_ground(const unsigned char *component,unsigned char *result){
    if(!component||!result)return;
    uint64_t id;memcpy(&id,component+0x18,sizeof(id));
    float ground[4];
    if(!fp_animation_surface(id,NULL,ground,ground+1,NULL))return;
    memcpy(result,ground,sizeof(ground));result[16]=1;
    fp_animation_note(0,id,ground[0]);
}
/* 312811 calls the solver only on the unplanted branch. Pass a private
   root transform and preserve the stock gait, joint state and output. */
__attribute__((used,noinline)) float *fp_deck_foot_solve(const unsigned char *joint,void *out,const float *root,uint64_t id){
    _Alignas(16) float copy[8];
    float deck,normal[3],q[4],accepted[2];
    if(root&&fp_animation_surface(id,root,&deck,normal,accepted)){
        memcpy(copy,root,sizeof(copy));copy[4]=accepted[0];copy[5]=deck;copy[6]=accepted[1];
        if(bridge_dinosaur_rotation_normal(root,root,normal,q))memcpy(copy,q,sizeof(q));
        root=copy;
        fp_animation_note(1,id,deck);
    }
    return ((DinosaurFootSolve)fp_foot_original)(joint,out,root);
}

#ifdef FP_DINO_JOINT_DECK
/* The secondary solver consumes two 48-byte ray results per chain.
   Use the actor on each ray, not the current selected animal. */
typedef struct { float xyz[3],radius,normal[3],extra; uint64_t actor; int material; unsigned char hit,pad[3]; } FPJointRay;
typedef struct { size_t count;FPJointRay *data;size_t capacity; } FPJointRays;
_Static_assert(sizeof(FPJointRay)==48,"joint query layout");
typedef void (*FPJointPair)(const unsigned char*,FPJointRays*,const float*,const void*);
static FPJointPair fp_stock_joint_pair;
static void fp_joint_pair(const unsigned char *chain,FPJointRays *batch,const float *root,const void *dt){
    size_t idx[2];
    memcpy(idx,chain+0x298,8);memcpy(idx+1,chain+0x4e8,8);
    if(batch->data&&batch->count<=batch->capacity&&idx[0]<batch->count&&idx[1]<batch->count&&idx[0]!=idx[1]){
        FPJointRay *a=batch->data+idx[0],*b=batch->data+idx[1];
        float h,n[3],accepted[2];
        if(a->actor==b->actor&&fp_animation_surface(a->actor,root,&h,n,accepted)&&n[1]>.1f){
            FPJointRay saved[2]={*a,*b};
            /* Preserve gait XZ, use the supporting plane at each sample.
               A limb may overhang an edge without changing root support. */
            for(unsigned k=0;k<2;k++){
                FPJointRay *r=batch->data+idx[k];
                float dx=r->xyz[0]-accepted[0],dz=r->xyz[2]-accepted[1];
                if(!isfinite(dx)||!isfinite(dz)||dx*dx+dz*dz>1600.f)continue;
                r->xyz[1]=h-(dx*n[0]+dz*n[2])/n[1];
                memcpy(r->normal,n,sizeof(n));r->hit=1;
            }
            static atomic_uint logs;
            if(atomic_load(&logs)<8&&atomic_fetch_add(&logs,1)<8){
                char line[200];snprintf(line,sizeof(line),"DINOSAUR JOINT DECK id=%llx native=%.3f,%.3f deck=%.3f,%.3f\r\n",
                    (unsigned long long)a->actor,saved[0].xyz[1],saved[1].xyz[1],a->xyz[1],b->xyz[1]);startup_log_line(line);
            }
            /* 32146c replaces world Y with the component's ground height. */
            _Alignas(16) float pose[8],q[4];
            memcpy(pose,root,sizeof(pose));pose[4]=accepted[0];pose[5]=h;pose[6]=accepted[1];
            if(bridge_dinosaur_rotation_normal(root,root,n,q))memcpy(pose,q,sizeof(q));
            fp_stock_joint_pair(chain,batch,pose,dt);
            *a=saved[0];*b=saved[1];return;
        }
    }
    fp_stock_joint_pair(chain,batch,root,dt);
}
#endif
