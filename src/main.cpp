// Dedicated game server.
//   usage: server [port=7777] [threads=hardware_concurrency]
//
// One io_context is run by a pool of worker threads (the proactor pattern,
// same shape as an IOCP worker pool). On Linux Asio drives it with epoll; the
// same source built on Windows uses IOCP.
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include <boost/asio.hpp>

#include "session.hpp"
#include "world.hpp"

namespace asio = boost::asio;
using asio::ip::tcp;

class Server {
 public:
  Server(asio::io_context& io, uint16_t port)
      : io_(io), acceptor_(io, tcp::endpoint(tcp::v4(), port)), world_(io) {
    world_.start();
    accept();
  }

 private:
  // The acceptor has no strand: it is only ever touched by this one handler
  // chain, so nothing else may call into it (see the shutdown note in main).
  void accept() {
    // Each socket gets its own strand; all of that session's handlers run on it.
    acceptor_.async_accept(asio::make_strand(io_), [this](boost::system::error_code ec, tcp::socket socket) {
      if (ec == asio::error::operation_aborted) return;
      if (!ec) std::make_shared<Session>(std::move(socket), world_, next_id_++)->start();
      accept();
    });
  }

  asio::io_context& io_;
  tcp::acceptor acceptor_;
  World world_;
  uint32_t next_id_ = 1;
};

int main(int argc, char** argv) {
  std::cout << std::unitbuf;  // flush every write so logs show up immediately when redirected to a file
  try {
    const auto port = static_cast<uint16_t>(argc > 1 ? std::atoi(argv[1]) : 7777);
    unsigned threads = argc > 2 ? static_cast<unsigned>(std::atoi(argv[2])) : std::thread::hardware_concurrency();
    if (threads == 0) threads = 1;

    asio::io_context io;
    Server server(io, port);

    asio::signal_set signals(io, SIGINT, SIGTERM);
    signals.async_wait([&](boost::system::error_code, int) {
      std::cout << "\n[server] shutting down\n";
      // This handler runs on an arbitrary worker thread. io.stop() is
      // thread-safe; closing the acceptor from here would race with accept().
      io.stop();
    });

    std::cout << "[server] listening on port " << port << " with " << threads << " threads, "
              << World::kTickRate << " Hz tick\n";

    std::vector<std::thread> pool;
    for (unsigned i = 1; i < threads; ++i) pool.emplace_back([&io] { io.run(); });
    io.run();
    for (auto& t : pool) t.join();
  } catch (const std::exception& e) {
    std::cerr << "[server] fatal: " << e.what() << '\n';
    return 1;
  }
  return 0;
}
