/* Forward the native result to the route observer. The engine owns both
   temporary node lists. No graph copy or diagnostic file is needed. */
typedef uintptr_t (*FPRegionalSearch)(void*,unsigned char,float,const void*,const void*,void*);
static FPRegionalSearch original_regional_search;
static uintptr_t observe_regional_search(void *search,unsigned char profile,float limit,const void *a,const void *b,void *costs){
 uintptr_t result=original_regional_search(search,profile,limit,a,b,costs);
 navigation_route(profile,result,a,b);
 return result;
}
