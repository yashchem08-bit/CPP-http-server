# C++14 Multi-Threaded HTTP/1.1 Server (Winsock2)

A lightweight, multi-threaded HTTP/1.1 server written from scratch in C++14 using Windows Sockets (`Winsock2`) and a custom Win32 RAII thread pool.

## Features
- **Custom Thread Pool**: Fixed-size worker pool using Win32 `CRITICAL_SECTION` and `CONDITION_VARIABLE` wrapped in RAII classes.
- **HTTP/1.1 Parser & Router**: Supports `GET`, `POST`, query parameters, headers, `Content-Length` bodies, and clean route registration.
- **Static File Serving**: Serves files from `public/` with MIME-type detection and path-traversal protection.
- **Thread-Safe JSON API**: Built-in `/api/health`, `/api/items` (`GET`/`POST`), and `/api/echo` endpoints.

## Build & Run
```bat
build.bat
build\http_server.exe 8080
```
Then open `http://127.0.0.1:8080` in your browser.
