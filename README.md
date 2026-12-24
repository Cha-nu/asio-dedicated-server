# asio-dedicated-server

A small multithreaded TCP game server example in C++17 using Boost.Asio, with a bot client for testing.

- **Proactor networking:** one `io_context` run by a worker thread pool. Asio uses epoll on Linux and IOCP on Windows, so the same source builds on both.
- **Lock-free by design:** each session has its own strand, and all game state lives on a single strand with a fixed 20 Hz tick.
- **Server-authoritative movement:** clients send only a direction; the server owns positions and clamps speed.
- **Binary protocol:** `[uint16 body_size][uint16 type][body]`, little-endian, with bounds-checked parsing.

## Build

Requires CMake 3.16+, a C++17 compiler and Boost 1.70+.

```bash
cmake -S . -B build
cmake --build build -j
```

## Run

```bash
./build/server 7777                    # port, optional thread count
./build/client 127.0.0.1 7777 50 10    # host, port, bots, seconds
```

## Layout

| File | Purpose |
|---|---|
| `src/main.cpp` | Accept loop, thread pool, signal handling |
| `src/session.cpp` | Per-connection async read/write chain and send queue |
| `src/world.cpp` | Game state, packet handling, tick loop, snapshots |
| `src/protocol.hpp` | Packet types, writer and reader |
| `src/client.cpp` | Bot client for functional and load testing |

## Limitations

This is a learning example: every player receives every position each tick (no interest management), and there is no idle timeout, authentication or encryption.
