#include "session.hpp"

#include "world.hpp"

namespace asio = boost::asio;
using boost::system::error_code;

Session::Session(asio::ip::tcp::socket socket, World& world, uint32_t id)
    : socket_(std::move(socket)), world_(world), id_(id) {}

void Session::start() {
  error_code ec;
  socket_.set_option(asio::ip::tcp::no_delay(true), ec);  // small, latency-sensitive packets
  read_header();
}

void Session::read_header() {
  auto self = shared_from_this();
  asio::async_read(socket_, asio::buffer(header_), [this, self](error_code ec, std::size_t) {
    if (ec) return shutdown();
    const std::size_t size = proto::read_u16(header_.data());
    const auto type = static_cast<proto::Type>(proto::read_u16(header_.data() + 2));
    if (size > proto::kMaxClientBody) return shutdown();  // never trust a client-supplied length
    read_body(type, size);
  });
}

void Session::read_body(proto::Type type, std::size_t size) {
  body_.resize(size);
  auto self = shared_from_this();
  asio::async_read(socket_, asio::buffer(body_), [this, self, type](error_code ec, std::size_t) {
    if (ec) return shutdown();
    // Hand the packet to the game thread; networking never touches game state.
    world_.on_packet(self, type, std::move(body_));
    body_.clear();
    read_header();
  });
}

void Session::send(proto::Buffer packet) {
  asio::post(socket_.get_executor(), [this, self = shared_from_this(), packet = std::move(packet)]() mutable {
    if (closed_) return;
    if (write_queue_.size() >= kMaxQueuedPackets) return shutdown();  // client is not reading; drop it
    const bool idle = write_queue_.empty();
    write_queue_.push_back(std::move(packet));
    if (idle) write_next();  // otherwise the in-flight write will chain to it
  });
}

void Session::write_next() {
  auto self = shared_from_this();
  asio::async_write(socket_, asio::buffer(*write_queue_.front()), [this, self](error_code ec, std::size_t) {
    if (ec || closed_) return shutdown();
    write_queue_.pop_front();
    if (!write_queue_.empty()) write_next();
  });
}

void Session::close() {
  asio::post(socket_.get_executor(), [this, self = shared_from_this()] { shutdown(); });
}

void Session::shutdown() {
  if (closed_) return;
  closed_ = true;
  error_code ec;
  socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
  socket_.close(ec);  // cancels pending reads/writes; their handlers see an error
  write_queue_.clear();
  world_.on_disconnect(id_);
}
