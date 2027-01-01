#include "../components/sungrow_modbus/profile_engine.h"
#include <cassert>
#include <limits>

using namespace p997;

int main() {
  Reg r;
  double out = 42;
  uint16_t data[] = {0x1234, 0x5678, 0x9abc, 0xdef0};
  assert(!words(r) && !validate(r, {}) && !decode(r, data, out));
  r.type = "u32";
  assert(words(r) == 2 && !decode(r, nullptr, out));
  r.order = "abcd";
  assert(decode(r, data, out) && out == 0x12345678);
  r.order = "cdab";
  assert(decode(r, data, out) && out == 0x56781234);
  r.order = "badc";
  assert(decode(r, data, out) && out == 0x34127856);
  r.order = "dcba";
  assert(decode(r, data, out) && out == 0x78563412);
  r.invalid = {0, 0x78563412};
  assert(!decode(r, data, out));
  r.invalid.clear();
  r.order = "typo";
  assert(!validate(r, {}) && !decode(r, data, out));
  r.order = "cdab";
  r.type = "u64";
  assert(words(r) == 4 && decode(r, data, out) && out == double(0xdef09abc56781234ULL));
  r.order.clear();
  uint16_t neg[] = {0xffff, 0xffff, 0xffff, 0xffff};
  for (auto type : {"i16", "i32", "i64"}) {
    r.type = type;
    assert(decode(r, neg, out) && out == -1);
  }
  uint16_t sign[] = {0x8000, 0, 0, 0};
  assert(decode(r, sign, out) && out == -0x1p63);
  r.type = "f64";
  uint16_t one[] = {0x3ff0, 0, 0, 0};
  assert(decode(r, one, out) && out == 1 && !decode(r, neg, out));
  r.type = "f32";
  uint16_t half[] = {0xbf00, 0};
  uint16_t inf[] = {0x7f80, 0};
  assert(decode(r, half, out) && out == -0.5 && !decode(r, inf, out));
  r.mask = 0xf0;
  assert(!validate(r, {}));
  r.type = "u16";
  r.shift = 4;
  r.scale = 0.5;
  r.offset = -2;
  r.min = r.max = -0.5;
  assert(words(r) == 1 && decode(r, data, out) && out == -0.5);
  assert(!decode(r, neg, out) && out == -0.5);
  r.invalid = {0x1234};
  assert(!decode(r, data, out));
  r.invalid = {65536};
  assert(!validate(r, {}));
  r.invalid.clear();
  r.shift = -1;
  assert(!validate(r, {}));
  r.shift = 16;
  assert(!validate(r, {}));

  r = Reg{};
  auto exists = [](const std::string &key) { return key == "pv_1"; };
  auto lookup = [&](const std::string &key, double &v) {
    v = 6;
    return exists(key);
  };
  r.formula = " max(-pv_1, min(5, (pv_1 + .5) * 2)) - 6 / 3 / 2 + 2 * -3 ";
  assert(validate(r, exists) && calculate(r, lookup, out) && out == -2);
  assert(!calculate(r, {}, out));
  r.formula = "1 / (pv_1 - 6)";
  assert(validate(r, exists) && !calculate(r, lookup, out) && out == -2);
  for (auto bad : {"x", "1 +", "max(1)", "min(1,2,3)", "eval(1,2)", "2(3)", "1 2",
                   "(", "1)", ".", "1.2.3", "(((((((((((1)))))))))))", "   "}) {
    r.formula = bad;
    assert(!validate(r, exists) && !calculate(r, lookup, out));
  }
  r.formula = std::string(256, ' ') + "1";
  assert(!validate(r, exists));
  r.formula = "min(1, pv_1)";
  assert(!calculate(r, [](const std::string &, double &v) {
    v = std::numeric_limits<double>::quiet_NaN();
    return true;
  }, out));
  r.scale = 10;
  r.max = 9;
  assert(!calculate(r, lookup, out));
}
