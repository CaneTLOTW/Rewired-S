#pragma once
// Read-only access with its own key, for tools in the home network that fetch the interface log and
// the Modbus history without the web login. GET only, two fixed paths, nothing that writes. Off
// until the switch "Read access" is turned on. The firmware holds only the SHA-256 of the key.
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace esphome {
namespace sungrow_web {

inline std::atomic<bool> read_access{false};

/// Private IPv4 addresses only (host byte order).
inline bool home_address(uint32_t ip) {
  return (ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8;
}

/// Same time whatever the first difference is.
inline bool same_digest(const uint8_t *a, const uint8_t *b, size_t n) {
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++)
    d = static_cast<uint8_t>(d | (a[i] ^ b[i]));
  return d == 0;
}

}  // namespace sungrow_web
}  // namespace esphome
