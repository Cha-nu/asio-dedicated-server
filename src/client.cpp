// Bot client for testing the server.
//   usage: client [host=127.0.0.1] [port=7777] [bots=1] [seconds=10]
//
// Each bot logs in, changes direction at random twice a second, and reads
// snapshots. Bot 0 prints what it sees; the rest are silent load.
#include <array>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <boost/asio.hpp>

#include "protocol.hpp"

namespace asio = boost::asio;
using asio::ip::tcp;
using boost::system::error_code;
using proto::Type;

struct Stats {
  uint64_t snapshots = 0;
  uint64_t bytes = 0;
  int connected = 0;
  int failed = 0;
};

class Bot : public std::enable_shared_from_this<Bot> {
 public:
  Bot(asio::io_context& io, int index, Stats& stats)
      : socket_(io), timer_(io), index_(index), stats_(stats), rng_(std::random_device{}()) {}

  void start(const tcp::resolver::results_type& endpoints) {
    auto self = shared_from_this();
    asio::async_connect(socket_, endpoints, [this, self](error_code ec, const tcp::endpoint&) {
      if (ec) {
        ++stats_.failed;
        if (verbose()) std::cout << "connect failed: " << ec.message() << '\n';
        return;
      }
      ++stats_.connected;
      send(proto::Writer(Type::C_Login).str("bot" + std::to_string(index_)).finish());
      if (verbose()) send(proto::Writer(Type::C_Chat).str("hello from bot0").finish());
      read_header();
      steer();
    });
  }

  void stop() {
    error_code ec;
    stopped_ = true;  // a timer handler may already be queued; cancel() cannot recall it
    timer_.cancel();
    socket_.close(ec);
  }

 private:
  bool verbose() const { return index_ == 0; }

  void steer() {
    if (stopped_) return;
    std::uniform_real_distribution<float> dir(-1.0f, 1.0f);
    send(proto::Writer(Type::C_Move).f32(dir(rng_)).f32(dir(rng_)).finish());
    timer_.expires_after(std::chrono::milliseconds(500));
    timer_.async_wait([this, self = shared_from_this()](error_code ec) {
      if (!ec) steer();
    });
  }

  void send(proto::Buffer packet) {
    const bool idle = queue_.empty();
    queue_.push_back(std::move(packet));
    if (idle) write_next();
  }

  void write_next() {
    asio::async_write(socket_, asio::buffer(*queue_.front()), [this, self = shared_from_this()](error_code ec, std::size_t) {
      if (ec) return;
      queue_.pop_front();
      if (!queue_.empty()) write_next();
    });
  }

  void read_header() {
    asio::async_read(socket_, asio::buffer(header_), [this, self = shared_from_this()](error_code ec, std::size_t) {
      if (ec) return;
      body_.resize(proto::read_u16(header_.data()));
      const auto type = static_cast<Type>(proto::read_u16(header_.data() + 2));
      asio::async_read(socket_, asio::buffer(body_), [this, self, type](error_code ec, std::size_t n) {
        if (ec) return;
        stats_.bytes += proto::kHeaderSize + n;
        try {
          handle(type);
        } catch (const std::exception& e) {
          std::cout << "bad server packet: " << e.what() << '\n';
          return;
        }
        read_header();
      });
    });
  }

  void handle(Type type) {
    proto::Reader in(body_);
    switch (type) {
      case Type::S_Welcome:
        my_id_ = in.u32();
        if (verbose()) std::cout << "welcome: id " << my_id_ << ", map size " << in.f32() << '\n';
        break;
      case Type::S_Enter:
        if (verbose()) {
          const uint32_t id = in.u32();
          std::cout << "enter: " << in.str(proto::kMaxName) << " (" << id << ")\n";
        }
        break;
      case Type::S_Leave:
        if (verbose()) std::cout << "leave: " << in.u32() << '\n';
        break;
      case Type::S_Chat:
        if (verbose()) {
          const uint32_t id = in.u32();
          std::cout << "chat from " << id << ": " << in.str(proto::kMaxChat) << '\n';
        }
        break;
      case Type::S_Snapshot: {
        ++stats_.snapshots;
        const uint32_t tick = in.u32();
        const uint16_t count = in.u16();
        if (!verbose() || tick % 20 != 0) break;  // print about once a second
        for (uint16_t i = 0; i < count; ++i) {
          const uint32_t id = in.u32();
          const float x = in.f32(), y = in.f32();
          if (id == my_id_)
            std::cout << "tick " << tick << ": " << count << " players, me at (" << x << ", " << y << ")\n";
        }
        break;
      }
      default:
        break;
    }
  }

  tcp::socket socket_;
  asio::steady_timer timer_;
  const int index_;
  Stats& stats_;
  std::mt19937 rng_;
  uint32_t my_id_ = 0;
  bool stopped_ = false;
  std::array<uint8_t, proto::kHeaderSize> header_{};
  std::vector<uint8_t> body_;
  std::deque<proto::Buffer> queue_;
};

int main(int argc, char** argv) {
  try {
    // Started with no arguments (for example by double-clicking): ask for the
    // server address and keep the window open at the end.
    const bool interactive = argc == 1;
    std::string host = argc > 1 ? argv[1] : "127.0.0.1";
    if (interactive) {
      std::cout << "Server address [127.0.0.1]: " << std::flush;
      std::string line;
      if (std::getline(std::cin, line) && !line.empty()) host = line;
    }
    struct PauseAtExit {
      bool on;
      ~PauseAtExit() {
        if (!on) return;
        std::cout << "Press Enter to exit..." << std::flush;
        std::cin.clear();
        std::cin.get();
      }
    } pause{interactive};

    const std::string port = argc > 2 ? argv[2] : "7777";
    const int bots = argc > 3 ? std::atoi(argv[3]) : 1;
    const int seconds = argc > 4 ? std::atoi(argv[4]) : 10;

    asio::io_context io;  // single-threaded: no strands needed on the client
    const auto endpoints = tcp::resolver(io).resolve(host, port);

    Stats stats;
    std::vector<std::shared_ptr<Bot>> all;
    for (int i = 0; i < bots; ++i) {
      all.push_back(std::make_shared<Bot>(io, i, stats));
      all.back()->start(endpoints);
    }

    asio::steady_timer deadline(io, std::chrono::seconds(seconds));
    deadline.async_wait([&](error_code) {
      for (auto& b : all) b->stop();
    });

    io.run();
    std::cout << "done: " << stats.connected << "/" << bots << " bots connected, " << stats.failed
              << " failed, " << stats.snapshots << " snapshots, " << stats.bytes / 1024 << " KiB received\n";
    return stats.connected == bots ? 0 : 1;
  } catch (const std::exception& e) {
    std::cerr << "client: " << e.what() << '\n';
    return 1;
  }
}
