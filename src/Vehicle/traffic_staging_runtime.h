/* Release outstanding staging evidence on reset. Cancel native requests
   only while the original owner is still available. */
static void fphv_staging_discard(FPHVActor*a,int same){
 for(unsigned j=0;j<FPH_LEGS;j++)for(unsigned k=0;k<2;k++)if(a->staging_certificate[j][k]){fphp_certificate_release(&a->staging_adapter,a->staging_certificate[j][k]);a->staging_certificate[j][k]=NULL;}
 if(a->staging_initialized)for(unsigned j=0;j<FPG_SLOTS;j++)if(atomic_load(&a->staging_broker.slot[j].state)!=FPG_FREE){
  FPGSlot*slot=&a->staging_broker.slot[j];if(same)fpg_cancel(&a->staging_broker,j);
  else {unsigned old=atomic_exchange(&slot->state,FPG_CANCELLED);if(old==FPG_COMPLETE&&slot->certificate){slot->api.release(slot->api.context,slot->certificate);slot->certificate=NULL;}}
 }
 a->staging_slot=-1;a->staging_ready=a->staging_index=0;a->staging_identity=(FPHIdentity){0};memset(a->bay,0,sizeof(a->bay));
}
static int fphv_staging_lane(FPHVActor*a,FPHVBridge*b){
 if(!b||b->span.half_width<FPF_WIDE||hypot(b->span.bx-b->span.ax,b->span.bz-b->span.az)<FPF_MIN_LENGTH)return 0;
 if(b->edge.a.id==1||b->edge.b.id==1)return 0; /* uncertain on-deck restart remains exclusive */
 int valid=0;AcquireSRWLockShared(&fphv_proof_lock);FPHVProofSet*p=&fphv_proofs;
 if(p->valid&&p->grid==a->grid&&p->native_revision==a->native_revision&&p->epoch==a->epoch&&p->world==a->world&&p->revision==a->identity.revision)
  for(unsigned j=0;j<p->count;j++)if(fphv_span_equal(&b->span,&p->proof[j].span)&&p->proof[j].state==FPH_APPROVED&&p->lane[j].state==2&&p->lane[j].continuous&&fabsf(p->lane[j].offset-(float)FPF_LANE)<.001f)valid=1;
 ReleaseSRWLockShared(&fphv_proof_lock);return valid;
}
