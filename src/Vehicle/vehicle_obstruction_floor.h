/* Conservative column floor. A registered bridge footprint must exist, and the
   lowest recorded supporting deck is used when footprints overlap. Never let
   a higher bridge hide an obstruction that reaches the lower bridge. */
typedef struct {unsigned valid,generation,inside;float x,z,lowest;unsigned count;float decks[WB_MAX_SPANS];} FPVehicleFloorCache;
static _Thread_local FPVehicleFloorCache vehicle_floor_cache;
static int vehicle_obstruction_floor(float x,float z,float*out){
 if(!isfinite(x)||!isfinite(z))return 0;
 const FPSpanSnapshot*sp=cached_spans();FPVehicleFloorCache*c=&vehicle_floor_cache;
 if(c->valid&&c->generation==sp->generation&&c->x==x&&c->z==z){if(c->inside)*out=c->lowest;return c->inside;}
 float lowest=INFINITY;unsigned found=0;c->count=0;
 for(unsigned i=0;i<sp->count;i++){
  const FPSpan*p=&sp->spans[i];if(!(fabsf(p->half_width-2)<.01f||fabsf(p->half_width-3)<.01f||fabsf(p->half_width-4)<.01f))continue;
  float y;if(!cached_span_height(sp,i,x,z,-1000000,&y))continue;
  found=1;lowest=fminf(lowest,y);if(c->count<WB_MAX_SPANS)c->decks[c->count++]=y;
 }
 unsigned inside=found&&isfinite(lowest);c->valid=1;c->generation=sp->generation;c->inside=inside;c->x=x;c->z=z;c->lowest=lowest;if(inside)*out=lowest;return inside;
}

/* Shared source cells may represent several decks. Ignore this contribution
   only if the shape clears EVERY deck's conservative driving envelope.
   A25cm surface band admits native20cm path slabs;4m overhead clearance
   retains obstacles for taller ground vehicles. Physical collision stays on. */
static int vehicle_scenery_clear(float x,float z,const float*b){
 float floor;if(!vehicle_obstruction_floor(x,z,&floor))return 0;
 if(!isfinite(b[1])||!isfinite(b[5])||b[1]>b[5])return 0;
 for(unsigned i=0;i<vehicle_floor_cache.count;i++){
  float deck=vehicle_floor_cache.decks[i];if(b[5]>deck+.25f&&b[1]<deck+4.f)return 0;
 }
 return 1;
}
