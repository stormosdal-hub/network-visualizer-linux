// A tiny, dependency-free HTTP/1.1 server. It does exactly two things:
//   1. serves the static frontend from a web root directory, and
//   2. answers GET /api/snapshot with the live DeviceTable JSON.
// Each connection is handled on a short-lived detached thread. This is
// deliberately minimal — it is a localhost dashboard server, not a
// hardened public web server.
#pragma once

#include <atomic>
#include <string>
#include <thread>

#include "device.hpp"

class HttpServer {
public:
    HttpServer(DeviceTable& table, std::string webRoot, double startTime);

    // Bind + listen on host:port. Returns false (and sets lastError) on
    // failure. `host` is typically "127.0.0.1" or "0.0.0.0".
    bool listen(const std::string& host, uint16_t port);

    // Accept loop. Blocks until stop() is called from another thread.
    void serveForever();
    void stop();

    const std::string& lastError() const { return error_; }

private:
    void handleClient(int fd);

    DeviceTable&      table_;
    std::string       webRoot_;
    double            startTime_;
    int               listenFd_ = -1;
    std::string       error_;
    std::atomic<bool> running_{false};
};
