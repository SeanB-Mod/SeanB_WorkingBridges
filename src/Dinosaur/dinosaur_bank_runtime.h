#ifndef FP_DINOSAUR_BANK_RUNTIME_H
#define FP_DINOSAUR_BANK_RUNTIME_H

#include <stddef.h>
#include <string.h>
#include "dinosaur_bank_exit.h"

typedef struct {
    unsigned char (*contains)(const float *,void *);
    float (*height)(const float *,void *,void *);
    unsigned char (*water)(const float *,void *,float *);
} FPDinosaurTerrainMethods;

typedef struct {
    const FPDinosaurTerrainMethods *methods;
    void *grid,*terrain;
} FPDinosaurTerrainView;

/* The movement job holds these providers for the duration of its callback.
   Callers may keep bank coordinates, but must not cache the provider pointers. */
static int dinosaur_bank_registry_view(FPDinosaurTerrainView *view,
                                         const FPDinosaurTerrainMethods *methods,
                                         const void *services_registry,
                                         unsigned grid_index,unsigned terrain_index){
    *view=(FPDinosaurTerrainView){0};
    if(!services_registry||!methods||!methods->contains||!methods->height||!methods->water)return 0;
    const unsigned char *registry=services_registry;
    size_t count;
    void *const *services;
    memcpy(&count,registry+0x60,sizeof(count));
    memcpy(&services,registry+0x68,sizeof(services));
    if(!services||grid_index>=count||terrain_index>=count||
       !services[grid_index]||!services[terrain_index])return 0;
    *view=(FPDinosaurTerrainView){methods,services[grid_index],services[terrain_index]};
    return 1;
}

static int dinosaur_bank_terrain_view(FPDinosaurTerrainView *view,
                                      const FPDinosaurTerrainMethods *methods,
                                      const void *job,unsigned grid_index,unsigned terrain_index){
    const void *registry=NULL;
    if(job)memcpy(&registry,(const unsigned char *)job+8,sizeof(registry));
    return dinosaur_bank_registry_view(view,methods,registry,grid_index,terrain_index);
}

static float dinosaur_stock_ground_y(const FPDinosaurTerrainView *view,float x,float z){
    _Alignas(16) const float xz[4]={x,z,0,0};
    if(!view->methods->contains(xz,view->grid))return NAN;
    return view->methods->height(xz,view->grid,view->terrain);
}

static float dinosaur_dry_bank_y(void *context,float x,float z){
    FPDinosaurTerrainView *view=context;
    float height=dinosaur_stock_ground_y(view,x,z);
    if(!isfinite(height))return NAN;
    _Alignas(16) const float xz[4]={x,z,0,0};
    float water=0;
    if(view->methods->water(xz,view->grid,&water)&&(!isfinite(water)||water>height+.02f))
        return NAN;
    return height;
}

#endif
