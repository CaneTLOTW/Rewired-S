#define PROFILE_TEST
#define REAL_CATALOG
#include "profiles.cpp"
#include "standard_catalog.cpp"
#include <cassert>
#include <set>
#include <iostream>

int main(){
  using namespace p997;
  auto list=Json(cJSON_Parse(catalog().c_str()),cJSON_Delete);
  auto rows=field(list.get(),"registers");
  assert(cJSON_GetArraySize(rows)==95);
  std::set<std::string> ids;
  init();
  assert(version(0).find("\"registers\":[]")!=std::string::npos);
  for(auto p=rows->child;p;p=p->next){
    const auto body="{\"generation\":"+std::to_string(gen)+
      ",\"action\":\"test\",\"profile\":{\"version\":1,\"registers\":["+compact(p)+"]}}";
    assert(update(body).find("\"ok\":true")!=std::string::npos);
    assert(draft.rows.size()==1 && live.rows.empty() && blobs.empty());
    Row r=draft.rows[0];
    assert(ids.insert(r.id).second && standard_valid(r));
    Request req{};
    assert(next(req)&&req.fc==4&&req.unit==r.unit&&req.count==words(r));
    if(r.id=="std_200_8221"){
      assert(req.address==10743&&req.unit==200);
      uint16_t data=155;
      finish(req.token,&data,1);
      assert(snapshot().find("[15.5]")!=std::string::npos);
    }
    r.fc=3;assert(!standard_valid(r));
    r.fc=4;r.symbol+="!";assert(!standard_valid(r));
    r=draft.rows[0];r.unit=r.unit==1?200:1;assert(!standard_valid(r));
    r=draft.rows[0];r.address=100;assert(standard_valid(r));
  }
  std::cout<<ids.size()<<" catalog profiles OK\n";
}
