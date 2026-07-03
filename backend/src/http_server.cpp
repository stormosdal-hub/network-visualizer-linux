#include "http_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

namespace {

double nowSeconds() {
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<double>(ts.tv_sec) + ts.tv_nsec / 1e9;
}

std::string mimeType(const std::string& path) {
    auto ends = [&](const char* s) {
        size_t n = std::strlen(s);
        return path.size() >= n && path.compare(path.size() - n, n, s) == 0;
    };
    if (ends(".html") || ends(".htm")) return "text/html; charset=utf-8";
    if (ends(".css"))  return "text/css; charset=utf-8";
    if (ends(".js"))   return "application/javascript; charset=utf-8";
    if (ends(".json")) return "application/json; charset=utf-8";
    if (ends(".svg"))  return "image/svg+xml";
    if (ends(".png"))  return "image/png";
    if (ends(".ico"))  return "image/x-icon";
    if (ends(".woff2")) return "font/woff2";
    return "application/octet-stream";
}

std::string urlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int hi = std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            out += static_cast<char>(hi);
            i += 2;
        } else if (s[i] == '+') {
            out += ' ';
        } else {
            out += s[i];
        }
    }
    return out;
}

bool writeAll(int fd, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

void sendResponse(int fd, const std::string& status, const std::string& contentType,
                  const std::string& body) {
    std::ostringstream h;
    h << "HTTP/1.1 " << status << "\r\n"
      << "Content-Type: " << contentType << "\r\n"
      << "Content-Length: " << body.size() << "\r\n"
      << "Access-Control-Allow-Origin: *\r\n"
      << "Cache-Control: no-store\r\n"
      << "Connection: close\r\n\r\n";
    std::string head = h.str();
    if (!writeAll(fd, head.data(), head.size())) {
        std::fprintf(stderr, "[http] failed to write response headers: %s\n",
                     std::strerror(errno));
        return;
    }
    if (!body.empty() && !writeAll(fd, body.data(), body.size())) {
        std::fprintf(stderr, "[http] failed to write response body: %s\n",
                     std::strerror(errno));
    }
}

}  // namespace

HttpServer::HttpServer(DeviceTable& table, std::string webRoot, double startTime)
    : table_(table), webRoot_(std::move(webRoot)), startTime_(startTime) {}

bool HttpServer::listen(const std::string& host, uint16_t port) {
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) { error_ = std::string("socket: ") + std::strerror(errno); return false; }

    int yes = 1;
    setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        error_ = "invalid bind host: " + host;
        return false;
    }
    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        error_ = std::string("bind: ") + std::strerror(errno);
        return false;
    }
    if (::listen(listenFd_, 16) < 0) {
        error_ = std::string("listen: ") + std::strerror(errno);
        return false;
    }
    running_ = true;
    return true;
}

void HttpServer::stop() {
    running_ = false;
    if (listenFd_ >= 0) {
        ::shutdown(listenFd_, SHUT_RDWR);
        ::close(listenFd_);
        listenFd_ = -1;
    }
}

void HttpServer::serveForever() {
    while (running_) {
        int fd = ::accept(listenFd_, nullptr, nullptr);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;  // listen socket closed by stop()
        }
        std::thread(&HttpServer::handleClient, this, fd).detach();
    }
}

void HttpServer::handleClient(int fd) {
    // Read the request headers (we ignore any body).
    std::string req;
    char buf[4096];
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < 65536) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
    }

    // Parse the request line: "METHOD PATH HTTP/x.y".
    std::istringstream rs(req);
    std::string method, target, version;
    rs >> method >> target >> version;

    if (method != "GET" && method != "HEAD") {
        sendResponse(fd, "405 Method Not Allowed", "text/plain", "Method Not Allowed\n");
        ::close(fd);
        return;
    }

    // Strip query string / fragment.
    std::string path = target.substr(0, target.find_first_of("?#"));
    path = urlDecode(path);

    if (path == "/api/snapshot" || path == "/api/devices") {
        sendResponse(fd, "200 OK", "application/json; charset=utf-8",
                     table_.toJson(nowSeconds()));
        ::close(fd);
        return;
    }

    // Static files.
    if (path == "/") path = "/index.html";
    if (path.find("..") != std::string::npos) {  // crude traversal guard
        sendResponse(fd, "403 Forbidden", "text/plain", "Forbidden\n");
        ::close(fd);
        return;
    }

    std::string full = webRoot_ + path;
    std::ifstream file(full, std::ios::binary);
    if (!file) {
        sendResponse(fd, "404 Not Found", "text/plain", "Not Found: " + path + "\n");
        ::close(fd);
        return;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    std::string body = ss.str();

    if (method == "HEAD") body.clear();
    sendResponse(fd, "200 OK", mimeType(full), body);
    ::close(fd);
}
