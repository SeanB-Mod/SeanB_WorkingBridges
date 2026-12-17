/* Inspect only the callback-owned result. Never assume a non-null
   result implies success, or attribute a superseded query to a new goal. */
static int dino_visit_outcome(uint64_t actor,const void *ref,uint64_t expected,int current){
    if(!FP_DINO_VISIT_DIAGNOSTICS||!current||expected==UINT64_MAX)return DINO_UNMATCHED;
    unsigned key=(actor^(actor>>32))&255;
    AcquireSRWLockShared(&dinosaur_contact_lock);
    int active=dino_visits[key].id==actor&&dino_visit_notes<192;
    ReleaseSRWLockShared(&dinosaur_contact_lock);
    if(!active||!readable(ref,sizeof(uintptr_t)))return DINO_UNMATCHED;
    const void *r=(const void *)read_pointer(ref,0);
    if(!readable(r,0x88)||read_pointer(r,0)!=guest_context_base+wb_refs[385]||
       read_pointer(r,0x80)!=expected||read_pointer(r,0x78)!=actor)return DINO_UNMATCHED;
    if(((const unsigned char *)r)[0x50])return DINO_STATUS;
    const unsigned char *out=(const unsigned char *)read_pointer(r,0x18);
    if(!readable(out,1))return DINO_UNMATCHED;
    if(!*out)return DINO_UNREACHABLE;
    const void *nodes=(const void *)read_pointer(r,0x60);
    if(!readable(nodes,16))return DINO_UNMATCHED;
    return read_pointer(nodes,0)?DINO_NODES:DINO_EMPTY;
}

