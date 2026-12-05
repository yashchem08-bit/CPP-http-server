#include "server.hpp"

#include <ws2tcpip.h>
#include <iostream>
#include <sstream>
#include <string>

namespace net {

namespace {

bool send_all(SOCKET sock, const char* data, std::size_t len) {
    std::size_t sent = 0;
    while (sent < len) {
        int n = send(sock, data + sent, static_cast<int>(len - sent), 0);
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

std::string format_client_ip(const sockaddr_in& addr) {
    unsigned long ip = ntohl(addr.sin_addr.s_addr);
    std::ostringstream oss;
    oss << ((ip >> 24) & 0xFF) << "."
        << ((ip >> 16) & 0xFF) << "."
        << ((ip >> 8) & 0xFF) << "."
        << (ip & 0xFF);
    return oss.str();
}

} // namespace

HttpServer::HttpServer(std::uint16_t port, std::size_t num_threads, http::Router& router)
    : port_(port),
      router_(router),
      pool_(num_threads),
      listen_socket_(INVALID_SOCKET),
      running_(false),
      wsa_initialized_(false),
      total_requests_(0) {}

HttpServer::~HttpServer() {
    stop();
}

bool HttpServer::start() {
    WSADATA wsa_data{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        std::cerr << "[error] WSAStartup failed\n";
        return false;
    }
    wsa_initialized_ = true;

    listen_socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_socket_ == INVALID_SOCKET) {
        std::cerr << "[error] socket() failed: " << WSAGetLastError() << "\n";
        stop();
        return false;
    }

    int opt = 1;
    setsockopt(listen_socket_, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);

    if (bind(listen_socket_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "[error] bind() on port " << port_ << " failed: " << WSAGetLastError() << "\n";
        stop();
        return false;
    }

    if (listen(listen_socket_, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "[error] listen() failed: " << WSAGetLastError() << "\n";
        stop();
        return false;
    }

    running_ = true;
    std::cout << "[server] Listening on http://127.0.0.1:" << port_
              << " (" << pool_.worker_count() << " worker threads)\n";

    while (running_) {
        sockaddr_in client_addr{};
        int client_len = sizeof(client_addr);
        SOCKET client = accept(listen_socket_, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (client == INVALID_SOCKET) {
            if (!running_) {
                break;
            }
            continue;
        }

        std::string client_ip = format_client_ip(client_addr);
        if (!pool_.enqueue([this, client, client_ip]() {
                handle_client(client, client_ip);
            })) {
            closesocket(client);
        }
    }

    return true;
}

void HttpServer::stop() {
    running_ = false;
    if (listen_socket_ != INVALID_SOCKET) {
        closesocket(listen_socket_);
        listen_socket_ = INVALID_SOCKET;
    }
    pool_.shutdown();
    if (wsa_initialized_) {
        WSACleanup();
        wsa_initialized_ = false;
    }
}

std::uint64_t HttpServer::total_requests() const {
    LockGuard lock(stats_mutex_);
    return total_requests_;
}

void HttpServer::handle_client(SOCKET client_socket, const std::string& client_ip) {
    // Prevent slow-loris stalls with a 5-second receive timeout.
    DWORD timeout_ms = 5000;
    setsockopt(client_socket, SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    std::string raw;
    char buf[4096];
    std::size_t header_end = std::string::npos;

    // 1. Read until the end of HTTP headers (\r\n\r\n).
    while (header_end == std::string::npos) {
        int n = recv(client_socket, buf, sizeof(buf), 0);
        if (n <= 0) {
            closesocket(client_socket);
            return;
        }
        raw.append(buf, static_cast<std::size_t>(n));
        header_end = raw.find("\r\n\r\n");
        if (raw.size() > 65536 && header_end == std::string::npos) {
            http::Response err = http::Response::text(431, "Request Header Fields Too Large");
            std::string wire = err.serialize();
            send_all(client_socket, wire.data(), wire.size());
            closesocket(client_socket);
            return;
        }
    }

    http::Request req;
    if (!http::parse_request_headers(raw.substr(0, header_end), req)) {
        http::Response err = http::Response::text(400, "Bad Request");
        std::string wire = err.serialize();
        send_all(client_socket, wire.data(), wire.size());
        closesocket(client_socket);
        return;
    }

    // 2. Read remaining body bytes if Content-Length is specified.
    std::size_t content_length = req.content_length();
    std::size_t body_start = header_end + 4;
    if (content_length > 1048576) { // 1 MiB cap
        http::Response err = http::Response::text(413, "Payload Too Large");
        std::string wire = err.serialize();
        send_all(client_socket, wire.data(), wire.size());
        closesocket(client_socket);
        return;
    }

    while (raw.size() - body_start < content_length) {
        int n = recv(client_socket, buf, sizeof(buf), 0);
        if (n <= 0) {
            closesocket(client_socket);
            return;
        }
        raw.append(buf, static_cast<std::size_t>(n));
    }

    if (content_length > 0) {
        req.body = raw.substr(body_start, content_length);
    }

    {
        LockGuard lock(stats_mutex_);
        ++total_requests_;
    }

    http::Response res = router_.dispatch(req);
    std::string wire = res.serialize();
    send_all(client_socket, wire.data(), wire.size());
    closesocket(client_socket);

    std::cout << "[" << client_ip << "] " << req.method << " " << req.path
              << " -> " << res.status << "\n";
}

} // namespace net
