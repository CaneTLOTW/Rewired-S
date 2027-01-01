#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace esphome::sungrow_modbus_tcp {

enum class DiagnosticKind : uint8_t {
  BOOT, CONNECTED, DISCONNECTED, REFUSED_IP, REFUSED_LIMIT, SOCKET_ERROR,
  BAD_HEADER, DROPPED, REPLY_OK, EXCEPTION, WRITE_REFUSED, REQUEST_TIMEOUT,
};

class DiagnosticHistory {
 public:
  static constexpr size_t CAPACITY = 64;

  void push(uint32_t uptime_ms, DiagnosticKind kind, uint32_t connection = 0,
            uint8_t unit = 0, uint8_t function = 0, uint8_t exception = 0,
            uint16_t address = 0, uint16_t count = 0) {
    std::lock_guard<std::mutex> l(this->mutex_);
    this->events_[this->next_++ % CAPACITY] = {uptime_ms, connection, kind, unit, function, exception, address, count};
  }

  std::string json() const {
    std::lock_guard<std::mutex> l(this->mutex_);
    // Keep the boot marker even after the rolling window has wrapped.
    std::string body = "{\"capacity\":64,\"overwritten\":" +
                       std::to_string(this->next_ > CAPACITY ? this->next_ - CAPACITY : 0) +
                       ",\"events\":[{\"seq\":0,\"ms\":0,\"event\":\"boot\",\"client\":0,\"unit\":0,\"fc\":0,\"exception\":0}";
    const uint64_t first = this->next_ > CAPACITY ? this->next_ - CAPACITY : 0;
    for (uint64_t seq = first; seq < this->next_; seq++) {
      const Event &e = this->events_[seq % CAPACITY];
      char row[200];
      int len = std::snprintf(row, sizeof(row),
          ",{\"seq\":%llu,\"ms\":%lu,\"event\":\"%s\",\"client\":%lu,\"unit\":%u,\"fc\":%u,\"exception\":%u,\"address\":%u,\"count\":%u}",
          static_cast<unsigned long long>(seq + 1), static_cast<unsigned long>(e.ms), event_name_(e.kind),
          static_cast<unsigned long>(e.connection), static_cast<unsigned>(e.unit),
          static_cast<unsigned>(e.function), static_cast<unsigned>(e.exception),
          static_cast<unsigned>(e.address), static_cast<unsigned>(e.count));
      if (len > 0 && static_cast<size_t>(len) < sizeof(row))
        body.append(row, static_cast<size_t>(len));
    }
    body += "]}";
    return body;
  }

 private:
  struct Event {
    uint32_t ms;
    uint32_t connection;
    DiagnosticKind kind;
    uint8_t unit;
    uint8_t function;
    uint8_t exception;
    uint16_t address;  ///< wire address and count of a refused request
    uint16_t count;
  };

  static const char *event_name_(DiagnosticKind kind) {
    switch (kind) {
      case DiagnosticKind::BOOT: return "boot";
      case DiagnosticKind::CONNECTED: return "connected";
      case DiagnosticKind::DISCONNECTED: return "disconnected";
      case DiagnosticKind::REFUSED_IP: return "refused_ip";
      case DiagnosticKind::REFUSED_LIMIT: return "refused_limit";
      case DiagnosticKind::SOCKET_ERROR: return "socket_error";
      case DiagnosticKind::BAD_HEADER: return "bad_header";
      case DiagnosticKind::DROPPED: return "dropped";
      case DiagnosticKind::REPLY_OK: return "reply_ok";
      case DiagnosticKind::EXCEPTION: return "exception";
      case DiagnosticKind::WRITE_REFUSED: return "write_refused";
      case DiagnosticKind::REQUEST_TIMEOUT: return "request_timeout";
    }
    return "unknown";
  }

  mutable std::mutex mutex_;
  std::array<Event, CAPACITY> events_{};
  uint64_t next_{0};
};

// Written on the main loop, read on the web server task.
inline DiagnosticHistory diagnostic_history;

}  // namespace esphome::sungrow_modbus_tcp
