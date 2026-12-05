#include "http.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace http {

namespace {

std::string to_lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r')) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string url_decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size() &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            char hex[3] = {s[i + 1], s[i + 2], '\0'};
            out.push_back(static_cast<char>(std::strtol(hex, nullptr, 16)));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

void parse_query_params(const std::string& qs, std::map<std::string, std::string>& out) {
    std::istringstream iss(qs);
    std::string pair;
    while (std::getline(iss, pair, '&')) {
        if (pair.empty()) {
            continue;
        }
        std::size_t eq = pair.find('=');
        if (eq == std::string::npos) {
            out[url_decode(pair)] = "";
        } else {
            out[url_decode(pair.substr(0, eq))] = url_decode(pair.substr(eq + 1));
        }
    }
}

std::string status_reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        default: return "Unknown";
    }
}

std::string mime_type_for_path(const std::string& path) {
    std::size_t dot = path.rfind('.');
    if (dot == std::string::npos) {
        return "application/octet-stream";
    }
    std::string ext = to_lower(path.substr(dot));
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js") return "application/javascript; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".txt") return "text/plain; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

bool is_safe_relative_path(const std::string& path) {
    if (path.empty() || path[0] != '/') {
        return false;
    }
    if (path.find("..") != std::string::npos || path.find('\\') != std::string::npos) {
        return false;
    }
    return true;
}

} // namespace

std::string Request::header(const std::string& name) const {
    auto it = headers.find(to_lower(name));
    return it == headers.end() ? "" : it->second;
}

std::size_t Request::content_length() const {
    std::string val = header("content-length");
    if (val.empty()) {
        return 0;
    }
    char* end = nullptr;
    unsigned long parsed = std::strtoul(val.c_str(), &end, 10);
    if (end == val.c_str()) {
        return 0;
    }
    return static_cast<std::size_t>(parsed);
}

Response Response::text(int status_code, const std::string& content) {
    return bytes(status_code, "text/plain; charset=utf-8", content);
}

Response Response::json(int status_code, const std::string& json_body) {
    return bytes(status_code, "application/json; charset=utf-8", json_body);
}

Response Response::bytes(int status_code, const std::string& content_type, const std::string& data) {
    Response res;
    res.status = status_code;
    res.headers["Content-Type"] = content_type;
    res.body = data;
    return res;
}

std::string Response::serialize() const {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << status << " " << status_reason(status) << "\r\n";
    oss << "Server: cpp-http-server/1.0\r\n";
    oss << "Connection: close\r\n";
    oss << "Content-Length: " << body.size() << "\r\n";
    for (const auto& kv : headers) {
        oss << kv.first << ": " << kv.second << "\r\n";
    }
    oss << "\r\n";
    oss << body;
    return oss.str();
}

void Router::add_route(const std::string& method, const std::string& path, Handler handler) {
    routes_.push_back(std::make_pair(std::make_pair(method, path), std::move(handler)));
}

void Router::set_static_dir(const std::string& dir) {
    static_dir_ = dir;
}

Response Router::dispatch(const Request& req) const {
    bool path_matched = false;
    for (const auto& entry : routes_) {
        if (entry.first.second == req.path) {
            path_matched = true;
            if (entry.first.first == req.method) {
                return entry.second(req);
            }
        }
    }

    if (path_matched) {
        return Response::json(405, "{\"error\":\"Method Not Allowed\"}");
    }

    if (req.method == "GET" && !static_dir_.empty()) {
        return serve_static(req.path);
    }

    return Response::json(404, "{\"error\":\"Not Found\"}");
}

Response Router::serve_static(const std::string& req_path) const {
    if (!is_safe_relative_path(req_path)) {
        return Response::text(403, "Forbidden");
    }

    std::string rel = (req_path == "/") ? "/index.html" : req_path;
    std::string full_path = static_dir_ + rel;

    std::ifstream ifs(full_path.c_str(), std::ios::binary);
    if (!ifs.is_open()) {
        return Response::json(404, "{\"error\":\"Not Found\"}");
    }

    std::ostringstream ss;
    ss << ifs.rdbuf();
    return Response::bytes(200, mime_type_for_path(rel), ss.str());
}

bool parse_request_headers(const std::string& raw_headers, Request& out) {
    std::istringstream stream(raw_headers);
    std::string request_line;
    if (!std::getline(stream, request_line)) {
        return false;
    }
    request_line = trim(request_line);

    std::istringstream rl(request_line);
    std::string target;
    if (!(rl >> out.method >> target >> out.version)) {
        return false;
    }

    std::size_t qpos = target.find('?');
    if (qpos == std::string::npos) {
        out.path = url_decode(target);
    } else {
        out.path = url_decode(target.substr(0, qpos));
        out.query_string = target.substr(qpos + 1);
        parse_query_params(out.query_string, out.query_params);
    }

    std::string line;
    while (std::getline(stream, line)) {
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        std::size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        std::string key = to_lower(trim(line.substr(0, colon)));
        std::string val = trim(line.substr(colon + 1));
        out.headers[key] = val;
    }

    return !out.method.empty() && !out.path.empty();
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

} // namespace http
