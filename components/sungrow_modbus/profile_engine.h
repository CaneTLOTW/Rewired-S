#pragma once
// Portable profile decoder. The caller supplies words(r) host-order words,
// and resolves calculated inputs only from earlier rows in the current sample.
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace p997 {
struct Reg {
  std::string id, type, order, formula;
  double scale = 1, offset = 0, min = -1e30, max = 1e30;
  uint16_t mask = 65535;
  int shift = 0;
  std::vector<uint64_t> invalid;  // ordered bits before sign conversion or masking
};

inline int words(const Reg &r) {
  if (!r.formula.empty()) return 0;
  if (r.type == "u16" || r.type == "i16") return 1;
  if (r.type == "u32" || r.type == "i32" || r.type == "f32") return 2;
  if (r.type == "u64" || r.type == "i64" || r.type == "f64") return 4;
  return 0;
}

namespace detail {
// Inspect IEEE bits so firmware builds with finite-math optimizations still
// reject NaNs and infinities, including intermediate expression results.
inline bool finite_value(double value) {
  uint64_t bits;
  static_assert(sizeof(bits) == sizeof(value));
  std::memcpy(&bits, &value, sizeof(bits));
  return ((bits >> 52) & 2047) != 2047;
}

inline bool valid_options(const Reg &r) {
  if (!finite_value(r.scale) || !finite_value(r.offset) || !finite_value(r.min) ||
      !finite_value(r.max) || r.min > r.max) return false;
  if (!r.order.empty() && r.order != "abcd" && r.order != "cdab" &&
      r.order != "badc" && r.order != "dcba") return false;
  if (r.mask != 65535 || r.shift != 0) {
    if (!r.formula.empty() || r.type != "u16" || r.shift < 0 || r.shift >= 16 ||
        !(r.mask >> r.shift)) return false;
  }
  if (!r.formula.empty()) return r.invalid.empty();
  const int width = words(r) * 16;
  if (!width) return false;
  for (auto v : r.invalid)
    if (width < 64 && (v >> width)) return false;
  return true;
}

inline bool finish(const Reg &r, double raw, double &out) {
  const double scaled = raw * r.scale + r.offset;
  if (!finite_value(scaled) || scaled < r.min || scaled > r.max) return false;
  out = scaled;
  return true;
}

using Lookup = std::function<bool(const std::string &, double &)>;

// Precedence climbing. Validation visits every operand but skips arithmetic:
// a denominator depending on a sample cannot be checked until evaluation.
class Expression {
 public:
  Expression(const std::string &text, const Lookup &lookup, bool evaluate)
      : text_(text), lookup_(lookup), evaluate_(evaluate) {}

  bool run(double &value) {
    return text_.size() <= 256 && parse(1, 0, value) && pos_ == text_.size();
  }

 private:
  const std::string &text_;
  const Lookup &lookup_;
  bool evaluate_;
  size_t pos_ = 0;

  char peek() {
    while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t' ||
           text_[pos_] == '\r' || text_[pos_] == '\n')) ++pos_;
    return text_[pos_];
  }

  bool take(char c) {
    if (peek() != c) return false;
    ++pos_;
    return true;
  }

  static bool digit(char c) { return c >= '0' && c <= '9'; }
  static bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
  }

  bool atom(int depth, double &value) {
    const char c = peek();
    if (take('(')) return parse(1, depth + 1, value) && take(')');
    if (digit(c) || c == '.') {
      value = 0;
      while (digit(text_[pos_])) value = value * 10 + (text_[pos_++] - '0');
      if (text_[pos_] == '.') {
        ++pos_;
        if (!digit(text_[pos_])) return false;
        double place = 0.1;
        while (digit(text_[pos_])) {
          value += place * (text_[pos_++] - '0');
          place *= 0.1;
        }
      }
      return true;
    }
    if (!letter(c)) return false;
    const size_t start = pos_++;
    while (letter(text_[pos_]) || digit(text_[pos_])) ++pos_;
    const std::string name = text_.substr(start, pos_ - start);
    if (!take('(')) return lookup_ && lookup_(name, value);
    double rhs;
    if ((name != "min" && name != "max") || !parse(1, depth + 1, value) ||
        !take(',') || !parse(1, depth + 1, rhs) || !take(')')) return false;
    if (name == "min" ? rhs < value : rhs > value) value = rhs;
    return true;
  }

  bool parse(int precedence, int depth, double &value) {
    if (depth > 10) return false;
    const bool negative = take('-');
    if (!negative) take('+');
    if (!atom(depth, value) || !finite_value(value)) return false;
    if (negative) value = -value;
    for (;;) {
      const char op = peek();
      const int rank = (op == '+' || op == '-') ? 1 : (op == '*' || op == '/') ? 2 : 0;
      if (rank < precedence) return true;
      ++pos_;
      double rhs;
      if (!parse(rank + 1, depth + 1, rhs)) return false;
      if (!evaluate_) continue;
      switch (op) {
        case '+': value += rhs; break;
        case '-': value -= rhs; break;
        case '*': value *= rhs; break;
        case '/':
          if (rhs == 0) return false;
          value /= rhs;
          break;
      }
      if (!finite_value(value)) return false;
    }
  }
};
}  // namespace detail

inline bool validate(const Reg &r, const std::function<bool(const std::string &)> &exists) {
  if (!detail::valid_options(r)) return false;
  if (r.formula.empty()) return true;
  detail::Lookup check = [&](const std::string &id, double &value) {
    value = 0;
    return exists && exists(id);
  };
  double ignored;
  return detail::Expression(r.formula, check, false).run(ignored);
}

inline bool decode(const Reg &r, const uint16_t *hostwords, double &out) {
  const int n = words(r);
  if (!hostwords || !n || !detail::valid_options(r)) return false;
  // For 64 bits, cdab reverses all four words. badc swaps bytes per word.
  const bool reverse = r.order == "cdab" || r.order == "dcba";
  const bool swap = r.order == "badc" || r.order == "dcba";
  uint64_t bits = 0;
  for (int i = 0; i < n; ++i) {
    uint16_t w = hostwords[reverse ? n - 1 - i : i];
    if (swap) w = static_cast<uint16_t>((w << 8) | (w >> 8));
    bits = (bits << 16) | w;
  }
  for (auto invalid : r.invalid)
    if (invalid == bits) return false;

  double value;
  if (r.type == "f32") {
    const uint32_t raw = static_cast<uint32_t>(bits);
    if (((raw >> 23) & 255) == 255) return false;
    float f;
    static_assert(sizeof(raw) == sizeof(f));
    std::memcpy(&f, &raw, sizeof(f));
    value = f;
  } else if (r.type == "f64") {
    std::memcpy(&value, &bits, sizeof(value));
    if (!detail::finite_value(value)) return false;
  } else if (r.type == "u16") {
    value = (bits & r.mask) >> r.shift;
  } else if (r.type[0] == 'i' && (bits >> (16 * n - 1))) {
    // Compute the magnitude before converting to double (notably for i64 -1).
    const uint64_t mask = UINT64_MAX >> (64 - 16 * n);
    value = -static_cast<double>((~bits & mask) + 1);
  } else {
    value = static_cast<double>(bits);
  }
  return detail::finish(r, value, out);
}

inline bool calculate(const Reg &r, const detail::Lookup &lookup, double &out) {
  double value;
  return !r.formula.empty() && detail::valid_options(r) &&
         detail::Expression(r.formula, lookup, true).run(value) && detail::finish(r, value, out);
}
}  // namespace p997
