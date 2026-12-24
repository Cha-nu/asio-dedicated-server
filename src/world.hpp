// The game simulation. All state lives on one strand, so game logic is
// effectively single-threaded: no locks, deterministic ordering. Network
// threads only post packets in; the fixed-rate tick sends snapshots out.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <boost/asio.hpp>

#include "protocol.hpp"

class Session;

class World {
 public:
  static constexpr int kTickRate = 20;         // simulation steps per second
  static constexpr float kMapSize = 100.0f;    // world is [0, kMapSize] on both axes
  static constexpr float kMoveSpeed = 5.0f;    // units per second

  explicit World(boost::asio::io_context& io);

  void start();

  // Both are safe to call from any thread.
  void on_packet(std::shared_ptr<Session> session, proto::Type type, std::vector<uint8_t> body);
  void on_disconnect(uint32_t id);

 private:
  struct Player {
    std::shared_ptr<Session> session;
    std::string name;
    float x = 0, y = 0;    // authoritative position
    float dx = 0, dy = 0;  // latest input direction, length <= 1
  };

  void handle(const std::shared_ptr<Session>& session, proto::Type type, const std::vector<uint8_t>& body);
  void schedule_tick();
  void tick();
  void broadcast(const proto::Buffer& packet);

  boost::asio::strand<boost::asio::io_context::executor_type> strand_;
  boost::asio::steady_timer timer_;
  std::unordered_map<uint32_t, Player> players_;
  uint32_t tick_ = 0;
};
