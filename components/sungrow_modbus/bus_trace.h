#pragma once
// Listener for the serial line to the inverter ("Interface" page of the web UI). It keeps copies of
// what the hub sends and receives, and of the bytes the hub throws away because nobody asked for
// them. It never sends anything. Off by default; it ends by itself when no page fetches it any
// more. The ring lives in RAM (PSRAM) only while it runs. No ESPHome headers: host-tested.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace esphome {
namespace sungrow_modbus {

class BusTrace {
 public:
  enum Kind : uint8_t { SENT = 0, RECEIVED = 1, UNASKED = 2 };
  struct Record {
    uint32_t seq;
    uint32_t ms;
    uint16_t len;
    uint8_t kind;
    uint8_t data[261];
  };
  static constexpr size_t RECORDS = 512;
  static constexpr uint32_t IDLE_END_MS = 30000;  ///< ends when nobody fetched for this long
  static constexpr uint32_t JOIN_MS = 40;         ///< received pieces closer than this are one entry
  static constexpr size_t MAX_JSON = 16000;

  bool active() const { return this->active_.load(std::memory_order_relaxed); }

  /// Takes over `ring` (RECORDS entries) until release() hands it back. False when already running.
  bool start(Record *ring, uint32_t now) {
    std::lock_guard<std::mutex> l(this->mutex_);
    if (this->ring_ != nullptr || ring == nullptr)
      return false;
    this->ring_ = ring;
    this->run_++;
    this->first_ = this->next_ = this->open_from_ = 1;
    this->fetched_ = now;
    this->active_ = true;
    return true;
  }
  void stop() { this->active_ = false; }
  /// The ring to free once the listener is off, else nullptr.
  Record *release() {
    std::lock_guard<std::mutex> l(this->mutex_);
    if (this->active())
      return nullptr;
    Record *r = this->ring_;
    this->ring_ = nullptr;
    return r;
  }
  bool idle(uint32_t now) {
    std::lock_guard<std::mutex> l(this->mutex_);
    // Signed: a fetch on the web server task may be newer than the caller's `now`.
    return static_cast<int32_t>(now - this->fetched_) >= static_cast<int32_t>(IDLE_END_MS);
  }

  void add(Kind kind, const uint8_t *data, size_t len, uint32_t now) {
    if (!this->active() || data == nullptr || len == 0)
      return;
    std::lock_guard<std::mutex> l(this->mutex_);
    if (this->ring_ == nullptr)
      return;
    if (kind != SENT && this->next_ > this->first_) {
      Record &last = this->ring_[(this->next_ - 1) % RECORDS];
      // A piece already handed out must not grow afterwards.
      if (last.kind == kind && now - this->last_ms_ <= JOIN_MS && last.seq >= this->open_from_ &&
          last.len + len <= sizeof(last.data)) {
        std::memcpy(last.data + last.len, data, len);
        last.len = static_cast<uint16_t>(last.len + len);
        this->last_ms_ = now;
        return;
      }
    }
    while (len > 0) {
      const size_t n = len < sizeof(Record::data) ? len : sizeof(Record::data);
      Record &r = this->ring_[this->next_ % RECORDS];
      r.seq = this->next_++;
      r.ms = now;
      r.kind = kind;
      r.len = static_cast<uint16_t>(n);
      std::memcpy(r.data, data, n);
      data += n;
      len -= n;
      if (this->next_ - this->first_ > RECORDS)
        this->first_ = this->next_ - RECORDS;
    }
    this->last_ms_ = now;
  }

  /// {"on":true,"run":n,"now":ms,"first":n,"next":n,"more":false,"log":[[seq,ms,kind,"hex"],...]} from
  /// `from` on. The newest entry waits until it cannot grow any more.
  std::string json(uint32_t from, uint32_t now) {
    static const char HEX[] = "0123456789ABCDEF";
    std::lock_guard<std::mutex> l(this->mutex_);
    this->fetched_ = now;
    std::string body;
    uint32_t seq = from < this->first_ ? this->first_ : from;
    bool more = false;
    if (this->ring_ != nullptr) {
      uint32_t end = this->next_;
      if (end > this->first_ && this->ring_[(end - 1) % RECORDS].kind != SENT &&
          static_cast<int32_t>(now - this->last_ms_) <= static_cast<int32_t>(JOIN_MS))
        end--;
      if (seq > this->next_)
        seq = this->first_;
      for (; seq < end; seq++) {
        const Record &r = this->ring_[seq % RECORDS];
        if (body.size() + 2u * r.len + 48u > MAX_JSON) {
          more = true;
          break;
        }
        char head[48];
        std::snprintf(head, sizeof(head), "%s[%lu,%lu,%u,\"", body.empty() ? "" : ",",
                      static_cast<unsigned long>(r.seq), static_cast<unsigned long>(r.ms), r.kind);
        body += head;
        for (uint16_t i = 0; i < r.len; i++) {
          body += HEX[r.data[i] >> 4];
          body += HEX[r.data[i] & 15];
        }
        body += "\"]";
      }
      if (seq > this->open_from_)
        this->open_from_ = seq;
    }
    char head[128];
    std::snprintf(head, sizeof(head), "{\"on\":%s,\"run\":%lu,\"now\":%lu,\"first\":%lu,\"next\":%lu,\"more\":%s,\"log\":[",
                  this->active() ? "true" : "false", static_cast<unsigned long>(this->run_),
                  static_cast<unsigned long>(now),
                  static_cast<unsigned long>(this->first_), static_cast<unsigned long>(seq), more ? "true" : "false");
    return head + body + "]}";
  }

 protected:
  std::mutex mutex_;
  std::atomic<bool> active_{false};
  Record *ring_{nullptr};
  uint32_t run_{0};  ///< counts the starts; entry numbers begin anew with each
  uint32_t first_{1}, next_{1};
  uint32_t open_from_{1};  ///< entries below were handed out
  uint32_t last_ms_{0};
  uint32_t fetched_{0};
};

inline BusTrace bus_trace;

}  // namespace sungrow_modbus
}  // namespace esphome
