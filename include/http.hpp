#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace http {

/** Parsed HTTP/1.1 request. */
struct Request {
    std::string method;
    std::string path;
    std::string query_string;
    std::string version;
    std::map<std::string, std::string> headers;
    std::map<std::string, std::string> query_params;
    std::string body;

    std::string header(const std::string& name) const;
    std::size_t content_length() const;
};

/** HTTP/1.1 response builder and serializer. */
struct Response {
    int status = 200;
    std::map<std::string, std::string> headers;
    std::string body;

    static Response text(int status_code, const std::string& content);
    static Response json(int status_code, const std::string& json_body);
    static Response bytes(int status_code, const std::string& content_type, const std::string& data);

    std::string serialize() const;
};

using Handler = std::function<Response(const Request&)>;

/** Route table with optional static-file fallback. */
class Router {
public:
    void add_route(const std::string& method, const std::string& path, Handler handler);
    void set_static_dir(const std::string& dir);

    Response dispatch(const Request& req) const;

private:
    Response serve_static(const std::string& req_path) const;

    std::vector<std::pair<std::pair<std::string, std::string>, Handler>> routes_;
    std::string static_dir_;
};

/** Parse raw HTTP request headers (without trailing \r\n\r\n). */
bool parse_request_headers(const std::string& raw_headers, Request& out);

/** Escape a string for safe embedding inside a JSON string literal. */
std::string json_escape(const std::string& s);

} // namespace http
