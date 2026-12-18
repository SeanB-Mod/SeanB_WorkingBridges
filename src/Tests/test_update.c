static int notice_count;
#define FP_COMPAT_NOTICE(body) ((void)(body),++notice_count)
#include "../guest_height.c"
int main(int argc,char **argv){
 fp_compat_notice(0,1,0,1);
 fp_compat_notice(0,0,1,1);
 if(notice_count)return 21;
 fp_compat_notice(1,0,0,0);fp_compat_notice(1,0,0,0);
 if(notice_count!=1)return 22;
 puts("PASS compatibility notice suppressed on success and retry, shown once on mismatch");
 if(argc!=3)return 2;
 FILE *f=fopen(argv[1],"rb");
 if(!f)return 3;
 unsigned char *raw=malloc(0x3700000);
 if(!raw)return 3;
 DWORD count=(DWORD)fread(raw,1,0x3700000,f);
 rewind(f);
 const char *reason=wb_resolve(raw,count,NULL);
 if(!strcmp(argv[2],"reject")){
    if(!reason||wb_ready||attached)return 23;
    printf("PASS safely inactive: %s\n",reason);
    return 0;
 }
 if(reason||strcmp(argv[2],wb_profile_name())){printf("Wrong layout %s\n",reason?reason:"version");return 24;}
 printf("PASS %s 357 code and 38 data references\n",argv[2]);
 if(!wb_resolve(raw,128,NULL))return 25;
 raw[0x100000]^=1;
 if(!wb_resolve(raw,count,NULL))return 26;
 raw[0x100000]^=1;
 IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64*)(raw+((IMAGE_DOS_HEADER*)raw)->e_lfanew);
 nt->FileHeader.TimeDateStamp^=1;
 if(wb_resolve(raw,count,NULL))return 27;
 nt->FileHeader.TimeDateStamp^=1;
 if(wb_resolve(raw,count,NULL))return 29;
 puts("PASS truncation, modified code and timestamp-only rebuild");
 free(raw);wb_ready=TRUE;
 unsigned char *base=calloc(1,0x3600000);
 if(!base||fread(base,1,1024,f)!=1024||fread(base+4096,1,0x35a0000,f)!=0x35a0000)return 4;
 fclose(f);
 for(unsigned r=0x3100000;r<0x3340000;r+=8){
    uintptr_t *v=(uintptr_t*)(base+r);
    if(*v>=0x140001000ull&&*v<0x142785000ull)*v=*v-0x140000000ull+(uintptr_t)base;
 }
 float water;
 memcpy(&water,base+wb_refs[388],4);
 if(water!=1.1f)return 10;
 if(!register_vehicle_water_depth(owned_relay,(uintptr_t)base))return 11;
 if(memcmp(owned_relay+3936,base+wb_refs[388],4))return 12;
 free_guest_relay(owned_relay);
 for(unsigned i=0;i<FP_SITE_COUNT;i++){
    unsigned char bytes[22];
    fp_expected_hook(bytes,(uintptr_t)base,i);
    if(memcmp(base+fp_sites[i],bytes,fp_site_width(i))){printf("FAIL hook %u width %u\\n",i,fp_site_width(i));return 30;}
 }
 printf("PASS all %u exact patch widths and relocated pointer guards\n",FP_SITE_COUNT);
 if(!validate_hook_layout(base)){printf("FAIL %s\\n",startup_stage);return 5;}
 if(!fphv_layout_valid((uintptr_t)base))return 6;
 if(!vehicle_physical_layout_valid((uintptr_t)base))return 7;
 if(!vehicle_route_layout_valid((uintptr_t)base))return 8;
 if(!fp_fx_guards((uintptr_t)base))return 9;
 printf("PASS offline startup, renderer, hybrid and physical layouts, %u sites\\n",FP_SITE_COUNT);
 free(base);return 0;
}
