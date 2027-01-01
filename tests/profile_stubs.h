#pragma once
#include <map>
#include <string>
namespace esphome { inline uint32_t clock_ms=0; inline uint32_t millis(){return clock_ms;} }
#ifndef REAL_CATALOG
namespace p997 { inline bool standard_valid(const Row &r){return r.id=="std_ok";} }
#endif
inline uint32_t esp_random(){static uint32_t seed=50;return seed+=1000;}
using nvs_handle_t=unsigned;
enum {ESP_OK=0,NVS_READONLY,NVS_READWRITE,ESP_ERR_NVS_NOT_FOUND};
inline std::map<std::string,std::string> blobs;
inline uint8_t active=255;
inline uint64_t marker=0,staged=0;
inline bool fail_write=false,fail_select=false,fail_commit=false,damage=false;
inline int nvs_open(const char*,int,unsigned*h){*h=1;return 0;}
inline void nvs_close(unsigned){staged=0;}
inline int nvs_get_u8(unsigned,const char*,uint8_t*x){
  if(active==255)return ESP_ERR_NVS_NOT_FOUND;
  *x=active;return 0;
}
inline int nvs_get_u64(unsigned,const char*,uint64_t*x){
  if(!marker)return ESP_ERR_NVS_NOT_FOUND;
  *x=marker;return 0;
}
inline int nvs_set_u64(unsigned,const char*,uint64_t x){
  if(fail_select)return 1;
  staged=x;return 0;
}
inline int nvs_commit(unsigned){
  if(staged&&fail_commit)return 1;
  if(staged)marker=staged;
  staged=0;return 0;
}
inline int nvs_get_blob(unsigned,const char*k,void*out,size_t*n){
  if(!blobs.count(k))return ESP_ERR_NVS_NOT_FOUND;
  if(out){
    if(*n<blobs[k].size())return 1;
    std::memcpy(out,blobs[k].data(),blobs[k].size());
  }
  *n=blobs[k].size();return 0;
}
inline int nvs_set_blob(unsigned,const char*k,const void*d,size_t n){
  if(fail_write)return 1;
  blobs[k]=damage?"broken":std::string((const char*)d,n);return 0;
}
