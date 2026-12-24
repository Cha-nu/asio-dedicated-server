#include "world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

#include "session.hpp"

namespace asio = boost::asio;
using proto::Type;

World::World(asio::io_context& io) : strand_(asio::make_strand(io)), timer_(strand_) {}

void World::start() {
  timer_.expires_after(std::chrono::milliseconds(1000 / kTickRate));
  schedule_tick();
}

void World::on_packet(std::shared_ptr<Session> session, Type type, std::vector<uint8_t> body) {
  asio::post(strand_, [this, session = std::move(session), type, body = std::move(body)] {
    try {
      handle(session, type, body);
    } catch (const std::exception& e) {
      std::cout << "[world] bad packet from " << session->id() << ": " << e.what() << '\n';
      session->close();
    }
  });
}

void World::on_disconnect(uint32_t id) {
  asio::post(strand_, [this, id] {
    const auto it = players_.find(id);
    if (it == players_.end()) return;  // never logged in
    std::cout << "[world] " << it->second.name << " (" << id << ") left, " << players_.size() - 1 << " online\n";
    players_.erase(it);
    broadcast(proto::Writer(Type::S_Leave).u32(id).finish());
  });
}

void World::handle(const std::shared_ptr<Session>& session, Type type, const std::vector<uint8_t>& body) {
  proto::Reader in(body);
  const uint32_t id = session->id();
  const auto it = players_.find(id);

  if (type == Type::C_Login) {
    if (it != players_.end()) return;  // already logged in
    std::string name = in.str(proto::kMaxName);
    if (name.empty()) name = "player" + std::to_string(id);

    session->send(proto::Writer(Type::S_Welcome).u32(id).f32(kMapSize).finish());
    for (const auto& [other_id, other] : players_)  // tell the newcomer who is already here
      session->send(proto::Writer(Type::S_Enter).u32(other_id).str(other.name).finish());

    Player p;
    p.session = session;
    p.name = name;
    p.x = p.y = kMapSize / 2;
    players_.emplace(id, std::move(p));
    broadcast(proto::Writer(Type::S_Enter).u32(id).str(name).finish());
    std::cout << "[world] " << name << " (" << id << ") joined, " << players_.size() << " online\n";
    return;
  }

  if (it == players_.end()) throw std::runtime_error("packet before login");
  Player& player = it->second;

  switch (type) {
    case Type::C_Move: {
      float dx = in.f32(), dy = in.f32();
      if (!std::isfinite(dx) || !std::isfinite(dy)) throw std::runtime_error("non-finite move");
      // The client sends intent only. Normalising here means a hacked client
      // cannot move faster than kMoveSpeed.
      const float len = std::sqrt(dx * dx + dy * dy);
      if (len > 1.0f) {
        dx /= len;
        dy /= len;
      }
      player.dx = dx;
      player.dy = dy;
      break;
    }
    case Type::C_Chat: {
      const std::string text = in.str(proto::kMaxChat);
      broadcast(proto::Writer(Type::S_Chat).u32(id).str(text).finish());
      break;
    }
    default:
      throw std::runtime_error("unknown packet type");
  }
}

void World::schedule_tick() {
  timer_.async_wait([this](boost::system::error_code ec) {
    if (ec) return;  // timer cancelled: server is shutting down
    tick();
    // Advance from the previous deadline, not from "now", so the tick rate
    // does not drift when a tick runs long.
    timer_.expires_at(timer_.expiry() + std::chrono::milliseconds(1000 / kTickRate));
    schedule_tick();
  });
}

void World::tick() {
  ++tick_;
  if (players_.empty()) return;

  const float dt = 1.0f / kTickRate;
  proto::Writer snapshot(Type::S_Snapshot);
  snapshot.u32(tick_).u16(static_cast<uint16_t>(players_.size()));
  for (auto& [id, p] : players_) {
    p.x = std::clamp(p.x + p.dx * kMoveSpeed * dt, 0.0f, kMapSize);
    p.y = std::clamp(p.y + p.dy * kMoveSpeed * dt, 0.0f, kMapSize);
    snapshot.u32(id).f32(p.x).f32(p.y);
  }
  // One serialised buffer shared by every session's send queue.
  broadcast(snapshot.finish());
}

void World::broadcast(const proto::Buffer& packet) {
  for (auto& [id, p] : players_) p.session->send(packet);
}
