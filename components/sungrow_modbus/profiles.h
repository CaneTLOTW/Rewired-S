#pragma once
#include "profile_engine.h"
namespace p997 {
struct Row : Reg {
  std::string name,device,device_class,state_class,symbol;
  bool mqtt=false,enabled=true,valid=false;
  double value=0;
  int interval=10,precision=1,unit=1,fc=4,address=0,alias=-1;
  uint32_t last=0,received=0;
  bool requested=false;
};
struct Request {uint32_t token; uint8_t unit,fc; uint16_t address,count;};
bool next(Request &out);
void finish(uint32_t token,const uint16_t *hostwords,int count);
int alias_read(uint8_t unit,uint8_t fc,uint16_t address,uint16_t count,uint16_t *hostwords);
const std::vector<Row>& active_rows();
uint32_t revision();
std::string catalog();
bool standard_valid(const Row &r);
const Row *standard(const std::string &id);
std::string history();
std::string version(uint32_t n);
std::string snapshot();
std::string update(const std::string &body);
}
