#define PROFILE_TEST
#include "profiles.cpp"
#include <cassert>
#include <iostream>
using namespace p997;
bool post(const std::string &rows, std::string action="save"){
  auto r=update("{\"generation\":"+std::to_string(gen)+",\"action\":\""+action+
    "\",\"profile\":{\"version\":1,\"registers\":["+rows+"]}}");
  return r.find("\"ok\":true")!=r.npos;
}
int main(){
  Request q;
  assert(!next(q));
  assert(!post(R"({"id":"raw","fc":6})"));
  assert(!post(R"({"id":"raw","address":65535,"type":"u32"})"));
  assert(!post(R"({"id":"a","alias":3},{"id":"b","alias":4})"));
  assert(!post(R"({"id":"a","formula":"a + 2"})"));
  assert(!post(R"({"id":"a","id":"b"})"));
  assert(!post(R"({"id":"a","write":true})"));
  assert(!post(R"({"id":"a","scale":1e999})"));
  assert(!post(R"({"id":"a","interval":-1})"));
  assert(!post(R"({"id":"a","unit":2})"));
  assert(!post(R"({"id":"a","unit":null})"));
  assert(!post(R"({"id":"a","invalid":[-1]})"));
  assert(!post(R"({"id":"a","alias":2.5})"));
  assert(post(R"({"id":"soc","unit":200,"address":10743,"scale":0.1,"invalid":[65535]},{"id":"twice","formula":"soc*2","alias":60000})"));
  assert(next(q)&&q.unit==200&&q.address==10743&&q.count==1);
  uint16_t data=155,out[3]={};
  finish(q.token,&data,1);
  assert(alias_read(1,4,60000,2,out)==1&&out[0]==31&&out[1]==0);
  assert(alias_read(1,4,60001,1,out)==-1);
  assert(alias_read(1,4,59999,3,out)==-1);
  assert(alias_read(2,4,60000,2,out)==0);
  assert(!next(q));
  auto saved=blobs;
  assert(post(R"({"id":"test"})","test")&&blobs==saved);
  assert(next(q)&&q.unit==1);
  assert(alias_read(1,4,60000,2,out)==1);
  esphome::clock_ms=60001;
  finish(q.token,&data,1);
  assert(!testing&&alias_read(1,4,60000,2,out)==-1);
  assert(next(q)); data=65535;finish(q.token,&data,1);
  assert(snapshot().find("[null,null]")!=std::string::npos);
  fail_write=true;assert(!post("")&&blobs==saved&&active_rows().size()==2);
  fail_write=false;assert(post("")&&active_rows().empty());
  assert(post("","rollback")&&active_rows().size()==2);
  auto reboot=[](){loaded=false;live=Set{};draft=Set{};testing=false;init();};
  auto oldgen=gen;
  auto saved_history=history();
  assert(ring.newest==4&&version(3).find("\"registers\":[]")!=std::string::npos);
  reboot();
  assert(gen&&gen!=oldgen&&history()==saved_history&&active_rows().size()==2);
  assert(update("{\"generation\":"+std::to_string(oldgen)+",\"action\":\"rollback\"}").find("false")!=std::string::npos);
  for(auto fault:{&damage,&fail_select,&fail_commit}){
    *fault=true;
    assert(!post(R"({"id":"orphan"})")&&history()==saved_history&&active_rows().size()==2);
    *fault=false;
    reboot();
    assert(history()==saved_history&&version(5).find("false")!=std::string::npos);
  }
  assert(!post(R"({"id":"std_bad"})"));
  assert(post(R"({"id":"std_ok"})")&&standard("std_ok"));
  assert(post(R"({"id":"preview"})","test")&&standard("std_ok")&&!standard("preview"));
  assert(snapshot().find("\"version\":5")!=std::string::npos);
  gen=UINT32_MAX;
  assert(post(R"({"id":"next"})")&&gen==1);
  assert(!standard("std_ok")&&blobs.size()==5);
  assert(history()==R"({"versions":[{"version":6,"count":1,"active":true},{"version":5,"count":1,"active":false},{"version":4,"count":2,"active":false},{"version":3,"count":0,"active":false}]})");
  assert(version(2).find("false")!=std::string::npos);
  blobs[key(ring.slots[0])]="broken";
  reboot();
  assert(standard("std_ok")&&ring.current==1&&version(6).find("false")!=std::string::npos);
  assert(post("","rollback")&&active_rows().size()==2&&ring.newest==7);
  reboot();
  assert(active_rows().size()==2&&ring.newest==7);
  marker=0;active=1;blobs.clear();
  blobs[key(1)]=R"({"version":1,"registers":[{"id":"legacy"}]})";
  blobs[key(0)]=R"({"version":1,"registers":[{"id":"unknown"}]})";
  reboot();
  assert(active_rows()[0].id=="legacy"&&ring.previous()<0&&!marker);
  assert(post(R"({"id":"modern"})")&&marker);
  reboot();
  assert(post("","rollback")&&active_rows()[0].id=="legacy");
  std::cout<<"bounded history OK\n";
  std::cout<<"profile store OK\n";
}
