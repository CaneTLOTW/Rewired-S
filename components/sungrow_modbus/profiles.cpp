#include "profiles.h"
#include <cJSON.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstring>
#ifndef PROFILE_TEST
#include "esphome/core/hal.h"
#include <nvs.h>
#include <esp_random.h>
#else
#include "profile_stubs.h"
#endif

namespace p997 {
namespace {
using Json = std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
using Rows = std::vector<Row>;
struct Set {
  std::string raw = R"({"version":1,"registers":[]})";
  Rows rows;
  size_t cursor=0;
};
Set live,draft;
uint32_t gen=1,change=1,started=0,serial=0;
bool testing=false,loaded=false;
// One atomic NVS u64 selects the committed blobs. The upper half is the
// newest version number. Each low byte is slot + 1, newest first (zero
// means absent). A fifth slot stages writes outside the committed ring.
constexpr int depth=4;
const char *key(int i){
  static const char *names[]={"profile_a","profile_b","profile_c","profile_d","profile_e"};
  return names[i];
}
struct Ring {
  uint32_t newest=0;
  int slots[depth]={-1,-1,-1,-1};
  int counts[depth]={};
  int current=-1;
  int previous() const {
    for(int i=current+1;i<depth;++i)if(slots[i]>=0)return i;
    return -1;
  }
  uint64_t marker() const {
    uint64_t m=uint64_t(newest)<<32;
    for(int i=0;i<depth;++i)m|=uint64_t(slots[i]+1)<<(8*i);
    return m;
  }
  int spare() const {
    for(int i=0;i<=depth;++i)
      if(std::find(slots,slots+depth,i)==slots+depth)return i;
    return -1;
  }
  void append(int target,int count){
    for(int i=depth-1;i>0;--i){
      slots[i]=slots[i-1];counts[i]=counts[i-1];
    }
    slots[0]=target;counts[0]=count;current=0;++newest;
  }
} ring;
bool storage_fault=false;
void advance(){if(!++gen)++gen;}
uint32_t now(){return esphome::millis();}
cJSON *field(const cJSON *j,const char *k){return cJSON_GetObjectItemCaseSensitive(j,k);}
std::string compact(cJSON *j){
  char *p=cJSON_PrintUnformatted(j);
  std::string text=p?p:"";
  cJSON_free(p);
  return text;
}
// Limit depth before handing untrusted input to the recursive parser.
Json parse(const std::string &s){
  bool str=false,escape=false;
  int level=0;
  if(s.size()>12500 || s.find('\0')!=s.npos || s.find("\\u0000")!=s.npos)
    return Json(nullptr,cJSON_Delete);
  for(char c:s){
    if(escape){escape=false;continue;}
    if(str && c=='\\'){escape=true;continue;}
    if(c=='"') str=!str;
    if(str) continue;
    if((c=='{'||c=='[') && ++level>6) return Json(nullptr,cJSON_Delete);
    if(c=='}'||c==']') --level;
  }
  return Json(cJSON_ParseWithOpts(s.c_str(),nullptr,true),cJSON_Delete);
}
bool fields(cJSON *j,const std::string &allowed){
  if(!cJSON_IsObject(j))return false;
  for(auto p=j->child;p;p=p->next){
    if(!p->string || !*p->string || strchr(p->string,' ') ||
       allowed.find(" "+std::string(p->string)+" ")==allowed.npos || field(j,p->string)!=p)return false;
  }
  return true;
}
bool slug(const std::string &s){
  return !s.empty() && s[0]>='a' && s[0]<='z' && s.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789")==s.npos;
}
bool read_set(cJSON *j,Set &s){
  auto list=field(j,"registers"),v=field(j,"version");
  if(!fields(j," version registers ")||!cJSON_IsNumber(v)||v->valuedouble!=1||
     !cJSON_IsArray(list)||cJSON_GetArraySize(list)>32)return false;
  s.raw=compact(j);
  if(s.raw.empty()||s.raw.size()>12000)return false;
  for(auto p=list->child;p;p=p->next){
    if(!fields(p," id name device class state_class symbol formula type order unit fc address scale offset min max mask shift interval precision alias mqtt enabled dashboard invalid "))return false;
    Row r;
    bool ok=true;
    auto text=[&](const char*k,std::string def,size_t max){
      auto x=field(p,k);
      if(!x)return def;
      if(!cJSON_IsString(x)||strlen(x->valuestring)>max){ok=false;return def;}
      return std::string(x->valuestring);
    };
    auto num=[&](const char*k,double def){
      auto x=field(p,k);
      if(!x)return def;
      if(!cJSON_IsNumber(x)||!detail::finite_value(x->valuedouble)){ok=false;return def;}
      return x->valuedouble;
    };
    auto integer=[&](const char*k,int def,int lo,int hi){
      double d=num(k,def);
      if(d<lo || d>hi || d!=int(d)){ok=false;return def;}
      return int(d);
    };
    auto flag=[&](const char*k,bool def){
      auto x=field(p,k);
      if(!x)return def;
      if(!cJSON_IsBool(x))ok=false;
      return bool(cJSON_IsTrue(x));
    };
    r.id=text("id","",40);
    r.name=text("name",r.id,72);r.device=text("device","Sungrow",48);
    r.device_class=text("class","",40);r.state_class=text("state_class","",32);r.symbol=text("symbol","",24);
    r.type=text("type","u16",6);r.order=text("order","abcd",4);r.formula=text("formula","",128);
    r.unit=integer("unit",1,1,200);r.fc=integer("fc",4,3,4);r.address=integer("address",0,0,65535);
    r.mask=integer("mask",65535,0,65535);r.shift=integer("shift",0,0,15);
    r.interval=integer("interval",10,2,86400);r.precision=integer("precision",1,0,6);
    r.alias=integer("alias",-1,-1,65534);
    r.scale=num("scale",1);r.offset=num("offset",0);r.min=num("min",-1e30);r.max=num("max",1e30);
    r.mqtt=flag("mqtt",false);r.enabled=flag("enabled",true);flag("dashboard",true);
    if(auto a=field(p,"invalid")){
      if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)>8)return false;
      for(auto x=a->child;x;x=x->next){
        if(!cJSON_IsNumber(x)||!detail::finite_value(x->valuedouble)||x->valuedouble<0||
           x->valuedouble>9007199254740991.0||x->valuedouble!=uint64_t(x->valuedouble))return false;
        r.invalid.push_back(uint64_t(x->valuedouble));
      }
    }
    auto exists=[&](const std::string&id){
      return std::any_of(s.rows.begin(),s.rows.end(),[&](const Row& x){return x.id==id;});
    };
    if(!ok||!slug(r.id)||exists(r.id)||(r.unit!=1&&r.unit!=200)||r.address+words(r)>65536||
       (!r.device_class.empty()&&!slug(r.device_class))||(!r.state_class.empty()&&r.state_class!="measurement"&&
       r.state_class!="total"&&r.state_class!="total_increasing")||!validate(r,exists)||
       (r.id.compare(0,4,"std_")==0&&!standard_valid(r)))return false;
    for(const auto &x:s.rows)
      if(r.alias>=0&&x.alias>=0&&r.fc==x.fc&&std::abs(r.alias-x.alias)<2)return false;
    s.rows.push_back(std::move(r));
  }
  return true;
}
struct Store {
  nvs_handle_t h{};
  int open_error=ESP_OK;
  explicit Store(bool write=false){
    open_error=nvs_open("sbh_profile",write?NVS_READWRITE:NVS_READONLY,&h);
    if(open_error!=ESP_OK)h=0;
  }
  ~Store(){if(h)nvs_close(h);}
  bool read(int index,Set& result){
    size_t size=0;
    if(!h||nvs_get_blob(h,key(index),nullptr,&size)!=ESP_OK||size>12000||!size)return false;
    std::string raw(size,' ');
    if(nvs_get_blob(h,key(index),raw.data(),&size)!=ESP_OK)return false;
    Set tmp;
    if(!read_set(parse(raw).get(),tmp))return false;
    result=std::move(tmp);return true;
  }
  bool load(){
    if(!h)return open_error==ESP_ERR_NVS_NOT_FOUND;
    uint64_t marker=0;
    int err=nvs_get_u64(h,"history",&marker);
    if(err==ESP_ERR_NVS_NOT_FOUND){
      // P997 had no commit evidence for the inactive slot. Only recover it
      // if the selected blob itself is damaged.
      uint8_t idx=0;
      err=nvs_get_u8(h,"active",&idx);
      if(err==ESP_ERR_NVS_NOT_FOUND)return true;
      if(err!=ESP_OK||idx>1)return false;
      if(!read(idx,live)){
        idx=1-idx;
        if(!read(idx,live))return false;
      }
      ring.append(idx,live.rows.size());
      return true;
    }
    if(err!=ESP_OK)return false;
    ring.newest=uint32_t(marker>>32);
    unsigned used=0;
    for(int i=0;i<depth;++i){
      int idx=int((marker>>(8*i))&255)-1;
      if(idx<0)continue;
      if(idx>depth||ring.newest<=uint32_t(i)||(used&(1u<<idx)))return false;
      used|=1u<<idx;
      Set tmp;
      if(!read(idx,tmp))continue; // keep gaps so version IDs never shift
      ring.slots[i]=idx;
      ring.counts[i]=tmp.rows.size();
      if(ring.current<0){
        ring.current=i;
        live=std::move(tmp);
      }
    }
    return ring.current>=0;
  }
  bool commit(const Set &s){
    if(!h||storage_fault||ring.newest==UINT32_MAX)return false;
    Ring next=ring;
    if(next.current<0){
      if(!write(0,live))return false;
      next.append(0,live.rows.size());
    }
    int target=next.spare();
    if(target<0||!write(target,s))return false;
    next.append(target,s.rows.size());
    uint64_t check=0;
    if(nvs_set_u64(h,"history",next.marker())!=ESP_OK)return false;
    // If commit verification is inconclusive, never reuse a possibly
    // selected spare until a reboot has re-read the authoritative marker.
    if(nvs_commit(h)!=ESP_OK||nvs_get_u64(h,"history",&check)!=ESP_OK||check!=next.marker()){
      storage_fault=true;
      return false;
    }
    ring=next;
    return true;
  }
  bool write(int idx,const Set &s){
    if(!h||nvs_set_blob(h,key(idx),s.raw.data(),s.raw.size())!=ESP_OK||nvs_commit(h)!=ESP_OK)return false;
    Set check;
    return read(idx,check)&&check.raw==s.raw;
  }
};
void init(){
  if(!loaded){
    loaded=true;
    gen=esp_random();
    if(!gen)gen=1;
    ring=Ring{};
    Store db;
    storage_fault=!db.load();
    if(storage_fault){ring=Ring{};live=Set{};}
  }
  if(testing&&now()-started>=60000){
    testing=false;draft=Set{};advance();
  }
}
void refresh(Set&s){
  const auto t=now();
  for(auto &r:s.rows){
    if(!r.enabled){r.valid=false;continue;}
    if(r.formula.empty()){
      if(t-r.received>uint32_t(r.interval)*3000u)r.valid=false;
    }else{
      r.valid=calculate(r,[&](const std::string&id,double&out){
        for(const auto &x:s.rows)if(x.id==id&&x.valid){out=x.value;return true;}
        return false;
      },r.value);
    }
  }
}
uint32_t pending=0,pending_rev=0;
size_t index_pending=0;
bool is_test=false;
bool schedule(Set&s,bool test,Request&q){
  auto t=now();
  for(size_t i=0;i<s.rows.size();++i){
    size_t n=s.cursor++%s.rows.size();
    auto&r=s.rows[n];
    if(!r.enabled||!r.formula.empty()||(r.requested&&t-r.last<uint32_t(r.interval)*1000u))continue;
    r.requested=true;r.last=t;
    is_test=test;pending_rev=gen;pending=++serial;index_pending=n;
    q={pending,uint8_t(r.unit),uint8_t(r.fc),uint16_t(r.address),uint16_t(words(r))};
    return true;
  }
  return false;
}
} // namespace
bool next(Request&q){
  init();
  static bool flip=false;
  flip=!flip;
  if(testing&&flip&&schedule(draft,true,q))return true;
  return schedule(live,false,q)||(testing&&schedule(draft,true,q));
}
void finish(uint32_t token,const uint16_t *data,int count){
  init();
  if(pending!=token||gen!=pending_rev)return;
  auto &s=is_test?draft:live;
  if(index_pending>=s.rows.size())return;
  auto &r=s.rows[index_pending];
  r.valid=data&&count==words(r)&&decode(r,data,r.value);
  r.received=now();pending_rev=0;
}
const Rows& active_rows(){init();refresh(live);return live.rows;}
uint32_t revision(){init();return change;}
int alias_read(uint8_t unit,uint8_t fc,uint16_t address,uint16_t count,uint16_t *out){
  if(unit!=1||!count||!out)return 0;
  int matched=0;
  for(const auto &r:active_rows()){
    if(!r.enabled||r.alias<0||fc!=r.fc||r.alias>=address+count||r.alias+2<=address)continue;
    if(!r.valid||r.alias<address||r.alias+2>address+count||r.value<-2147483648.0||r.value>2147483647.0)return -1;
    auto bits=uint32_t(int32_t(std::round(r.value)));
    out[r.alias-address]=uint16_t(bits);out[r.alias-address+1]=uint16_t(bits>>16);matched+=2;
  }
  return !matched?0:matched==count?1:-1;
}
const Row *standard(const std::string &id){
  if(id.compare(0,4,"std_")!=0)return nullptr;
  for(const auto &row:active_rows())if(row.id==id)return &row;
  return nullptr;
}
std::string history(){
  init();
  std::string j="{\"versions\":[";
  for(int i=0;i<depth;++i){
    if(ring.slots[i]<0)continue;
    if(j.back()!='[')j+=',';
    j+="{\"version\":"+std::to_string(ring.newest-i)+",\"count\":"+std::to_string(ring.counts[i])+
       ",\"active\":"+(i==ring.current?"true":"false")+"}";
  }
  return j+"]}";
}
std::string version(uint32_t n){
  init();
  // A new installation can preview before it has ever saved an NVS record.
  if(n==0 && ring.current<0)return "{\"profile\":"+live.raw+"}";
  for(int i=0;i<depth;++i){
    if(ring.slots[i]<0||ring.newest-i!=n)continue;
    Set s;
    if(Store{}.read(ring.slots[i],s))return "{\"profile\":"+s.raw+"}";
  }
  return R"({"ok":false,"message":"Version nicht verfügbar."})";
}
std::string snapshot(){
  init();
  auto &s=testing?draft:live;
  refresh(s);
  std::string j="{\"profile\":"+s.raw+",\"generation\":"+std::to_string(gen)+
    ",\"version\":"+std::to_string(ring.current<0?0:ring.newest-ring.current)+
    ",\"rollback\":"+(ring.previous()>=0?"true":"false")+",\"testing\":"+(testing?"true":"false")+",\"values\":[";
  for(const auto&r:s.rows){
    if(j.back()!='[')j+=',';
    char buf[40];
    std::snprintf(buf,sizeof(buf),"%.15g",r.value);
    j+=r.valid?buf:"null";
  }
  return j+"]}";
}
std::string update(const std::string&body){
  init();
  auto msg=[](const char *why){return std::string("{\"ok\":false,\"message\":\"")+why+"\"}";};
  auto root=parse(body);
  auto a=field(root.get(),"action"),v=field(root.get(),"generation");
  if(!fields(root.get()," action profile generation ")||!cJSON_IsString(a)||!cJSON_IsNumber(v)||v->valuedouble!=gen)
    return msg("Ungültige Anfrage oder veralteter Stand. Bitte neu laden.");
  std::string action=a->valuestring;
  Set s;
  if(action=="rollback"){
    int prior=ring.previous();
    Store db(true);
    if(prior<0||!db.read(ring.slots[prior],s)||!db.commit(s))return msg("Wiederherstellung fehlgeschlagen.");
  }else{
    if(!read_set(field(root.get(),"profile"),s))return msg("Profil prüfen: IDs, Bereich, Reihenfolge, Formel oder Alias ungültig.");
    if(action=="test"){
      draft=std::move(s);started=now();testing=true;advance();
      return R"({"ok":true,"message":"60 Sekunden Testbetrieb im RAM"})";
    }
    if(action!="save")return msg("Unbekannte Aktion.");
    if(live.raw!=s.raw){
      Store db(true);
      if(!db.commit(s))return msg("Speichern fehlgeschlagen. Bisheriges Profil bleibt aktiv.");
    }
  }
  live=std::move(s);draft=Set{};testing=false;advance();++change;
  return R"({"ok":true,"message":"Profil aktiviert"})";
}
} // namespace p997
