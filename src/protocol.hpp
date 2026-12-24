// Wire protocol shared by server and client.
//
// Every packet is:  [uint16 body_size][uint16 type][body ...]
// All integers are little-endian; floats are IEEE-754 sent as uint32.
#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace proto {

constexpr std::size_t kHeaderSize = 4;
constexpr std::size_t kMaxClientBody = 1024;  // largest body the server accepts
constexpr std::size_t kMaxName = 16;
constexpr std::size_t kMaxChat = 200;

enum class Type : uint16_t {
  C_Login = 1,     // string name
  S_Welcome = 2,   // u32 your_id, f32 map_size
  S_Enter = 3,     // u32 id, string name
  S_Leave = 4,     // u32 id
  C_Move = 5,      // f32 dir_x, f32 dir_y   (input only; server owns position)
  S_Snapshot = 6,  // u32 tick, u16 count, count * { u32 id, f32 x, f32 y }
  C_Chat = 7,      // string text
  S_Chat = 8,      // u32 id, string text
};

// An immutable packet that can be shared between many sessions' send queues.
using Buffer = std::shared_ptr<const std::vector<uint8_t>>;

inline uint16_t read_u16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

class Writer {
 public:
  explicit Writer(Type type) : buf_(kHeaderSize) {
    const auto t = static_cast<uint16_t>(type);
    buf_[2] = static_cast<uint8_t>(t);
    buf_[3] = static_cast<uint8_t>(t >> 8);
  }

  Writer& u16(uint16_t v) {
    buf_.push_back(static_cast<uint8_t>(v));
    buf_.push_back(static_cast<uint8_t>(v >> 8));
    return *this;
  }
  Writer& u32(uint32_t v) {
    for (int i = 0; i < 4; ++i) buf_.push_back(static_cast<uint8_t>(v >> (8 * i)));
    return *this;
  }
  Writer& f32(float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof bits);
    return u32(bits);
  }
  Writer& str(const std::string& s) {
    u16(static_cast<uint16_t>(s.size()));
    buf_.insert(buf_.end(), s.begin(), s.end());
    return *this;
  }

  // Fills in the body size and returns the finished packet.
  Buffer finish() {
    const std::size_t body = buf_.size() - kHeaderSize;
    if (body > 0xFFFF) throw std::length_error("packet body too large");
    buf_[0] = static_cast<uint8_t>(body);
    buf_[1] = static_cast<uint8_t>(body >> 8);
    return std::make_shared<const std::vector<uint8_t>>(std::move(buf_));
  }

 private:
  std::vector<uint8_t> buf_;
};

// Bounds-checked reader. Throws on malformed input; callers treat that as a
// protocol violation and drop the connection.
class Reader {
 public:
  explicit Reader(const std::vector<uint8_t>& body) : p_(body.data()), end_(p_ + body.size()) {}

  uint16_t u16() {
    need(2);
    const uint16_t v = read_u16(p_);
    p_ += 2;
    return v;
  }
  uint32_t u32() {
    need(4);
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p_[i]) << (8 * i);
    p_ += 4;
    return v;
  }
  float f32() {
    const uint32_t bits = u32();
    float v;
    std::memcpy(&v, &bits, sizeof v);
    return v;
  }
  std::string str(std::size_t max_len) {
    const std::size_t n = u16();
    if (n > max_len) throw std::runtime_error("string too long");
    need(n);
    std::string s(reinterpret_cast<const char*>(p_), n);
    p_ += n;
    return s;
  }

 private:
  void need(std::size_t n) const {
    if (static_cast<std::size_t>(end_ - p_) < n) throw std::runtime_error("truncated packet");
  }
  const uint8_t* p_;
  const uint8_t* end_;
};

}  // namespace proto
