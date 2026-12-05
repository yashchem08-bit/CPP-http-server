#pragma once

#include <winsock2.h>
#include <cstddef>
#include <cstdint>

#include "http.hpp"
#include "thread_pool.hpp"

namespace net {

/** Multi-threaded HTTP/1.1 server backed by Winsock2 and a ThreadPool. */
class HttpServer {
public:
    HttpServer(std::uint16_t port, std::size_t num_threads, http::Router& router);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    /** Bind, listen, and block in the accept loop until stop() is called. */
    bool start();

    /** Signal the server to stop accepting connections and drain workers. */
    void stop();

    std::uint16_t port() const { return port_; }
    std::uint64_t total_requests() const;

private:
    void handle_client(SOCKET client_socket, const std::string& client_ip);

    std::uint16_t port_;
    http::Router& router_;
    ThreadPool pool_;
    SOCKET listen_socket_;
    bool running_;
    bool wsa_initialized_;
    mutable Mutex stats_mutex_;
    std::uint64_t total_requests_;
};

} // namespace net
