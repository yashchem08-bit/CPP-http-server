#include "http.hpp"
#include "server.hpp"
#include "thread_pool.hpp"

#include <windows.h>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

net::HttpServer* g_server = nullptr;

BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT || ctrl_type == CTRL_CLOSE_EVENT) {
        if (g_server != nullptr) {
            std::cout << "\n[server] Shutting down...\n";
            g_server->stop();
        }
        return TRUE;
    }
    return FALSE;
}

struct Item {
    int id;
    std::string name;
};

/** Extract a simple JSON string field like {"name":"value"}, or fall back to raw body. */
std::string extract_item_name(const std::string& body) {
    std::size_t key_pos = body.find("\"name\"");
    if (key_pos != std::string::npos) {
        std::size_t colon = body.find(':', key_pos + 6);
        if (colon != std::string::npos) {
            std::size_t q1 = body.find('"', colon + 1);
            if (q1 != std::string::npos) {
                std::size_t q2 = body.find('"', q1 + 1);
                if (q2 != std::string::npos) {
                    return body.substr(q1 + 1, q2 - q1 - 1);
                }
            }
        }
    }
    return body;
}

bool file_exists(const std::string& path) {
    std::ifstream ifs(path.c_str(), std::ios::binary);
    return ifs.is_open();
}

std::string resolve_static_dir() {
    if (file_exists("public\\index.html")) {
        return "public";
    }
    char exe_path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, exe_path, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::string dir(exe_path, len);
        std::size_t slash = dir.find_last_of("\\/");
        if (slash != std::string::npos) {
            dir = dir.substr(0, slash);
            if (file_exists(dir + "\\public\\index.html")) {
                return dir + "\\public";
            }
            if (file_exists(dir + "\\..\\public\\index.html")) {
                return dir + "\\..\\public";
            }
        }
    }
    return "public";
}

} // namespace

int main(int argc, char* argv[]) {
    std::uint16_t port = 8080;
    if (argc >= 2) {
        int parsed = std::atoi(argv[1]);
        if (parsed > 0 && parsed <= 65535) {
            port = static_cast<std::uint16_t>(parsed);
        }
    }

    const DWORD start_tick = GetTickCount();

    net::Mutex items_mutex;
    std::vector<Item> items;
    items.push_back({1, "Winsock2 TCP Listener"});
    items.push_back({2, "Win32 RAII Thread Pool"});
    int next_id = 3;

    http::Router router;
    router.set_static_dir(resolve_static_dir());

    net::HttpServer server(port, 8, router);
    g_server = &server;
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);

    router.add_route("GET", "/api/health", [&server, start_tick](const http::Request&) {
        DWORD uptime_ms = GetTickCount() - start_tick;
        std::ostringstream oss;
        oss << "{\"status\":\"ok\",\"uptime_ms\":" << uptime_ms
            << ",\"total_requests\":" << server.total_requests() << "}";
        return http::Response::json(200, oss.str());
    });

    router.add_route("GET", "/api/items", [&items_mutex, &items](const http::Request&) {
        net::LockGuard lock(items_mutex);
        std::ostringstream oss;
        oss << "{\"items\":[";
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i > 0) oss << ",";
            oss << "{\"id\":" << items[i].id
                << ",\"name\":\"" << http::json_escape(items[i].name) << "\"}";
        }
        oss << "]}";
        return http::Response::json(200, oss.str());
    });

    router.add_route("POST", "/api/items", [&items_mutex, &items, &next_id](const http::Request& req) {
        std::string name = extract_item_name(req.body);
        if (name.empty()) {
            return http::Response::json(400, "{\"error\":\"Missing item name\"}");
        }
        Item created{};
        {
            net::LockGuard lock(items_mutex);
            created.id = next_id++;
            created.name = name;
            items.push_back(created);
        }
        std::ostringstream oss;
        oss << "{\"id\":" << created.id
            << ",\"name\":\"" << http::json_escape(created.name) << "\"}";
        return http::Response::json(201, oss.str());
    });

    router.add_route("GET", "/api/echo", [](const http::Request& req) {
        std::ostringstream oss;
        oss << "{\"method\":\"" << http::json_escape(req.method)
            << "\",\"path\":\"" << http::json_escape(req.path)
            << "\",\"query\":{";
        bool first = true;
        for (const auto& kv : req.query_params) {
            if (!first) oss << ",";
            first = false;
            oss << "\"" << http::json_escape(kv.first) << "\":\""
                << http::json_escape(kv.second) << "\"";
        }
        oss << "}}";
        return http::Response::json(200, oss.str());
    });

    if (!server.start()) {
        return 1;
    }
    return 0;
}
