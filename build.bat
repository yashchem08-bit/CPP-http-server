@echo off
setlocal
if not exist build mkdir build
echo Compiling cpp-http-server with g++...
g++ -std=c++14 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0600 -Iinclude ^
    src\main.cpp src\thread_pool.cpp src\http.cpp src\server.cpp ^
    -o build\http_server.exe -lws2_32
if %ERRORLEVEL% neq 0 (
    echo Build failed!
    exit /b %ERRORLEVEL%
)
echo Build succeeded: build\http_server.exe
