// One connected client. Owns the socket, frames incoming bytes into packets,
// and serialises outgoing packets through a write queue.
//
// Threading: every handler runs on the socket's strand, so the members need no
// mutex even though the io_context is driven by several threads. This is the
// Asio equivalent of an IOCP session object that only one worker touches at a
// time.
#pragma once

#include <array>
#include <deque>
#include <memory>
#include <vector>

#include <boost/asio.hpp>

#include "protocol.hpp"

class World;

class Session : public std::enable_shared_from_this<Session> {
 public:
  Session(boost::asio::ip::tcp::socket socket, World& world, uint32_t id);

  uint32_t id() const { return id_; }

  void start();
  void send(proto::Buffer packet);  // safe to call from any thread
  void close();                     // safe to call from any thread

 private:
  void read_header();
  void read_body(proto::Type type, std::size_t size);
  void write_next();
  void shutdown();  // strand only

  static constexpr std::size_t kMaxQueuedPackets = 1024;

  boost::asio::ip::tcp::socket socket_;
  World& world_;
  const uint32_t id_;
  bool closed_ = false;

  std::array<uint8_t, proto::kHeaderSize> header_{};
  std::vector<uint8_t> body_;
  std::deque<proto::Buffer> write_queue_;
};
