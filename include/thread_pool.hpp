#pragma once

#include <windows.h>
#include <cstddef>
#include <functional>
#include <queue>
#include <vector>

namespace net {

/** RAII wrapper around a Win32 CRITICAL_SECTION. */
class Mutex {
public:
    Mutex() { InitializeCriticalSection(&cs_); }
    ~Mutex() { DeleteCriticalSection(&cs_); }

    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void lock() { EnterCriticalSection(&cs_); }
    void unlock() { LeaveCriticalSection(&cs_); }
    CRITICAL_SECTION* native() { return &cs_; }

private:
    CRITICAL_SECTION cs_;
};

/** Scoped RAII lock guard for Mutex. */
class LockGuard {
public:
    explicit LockGuard(Mutex& m) : mutex_(m) { mutex_.lock(); }
    ~LockGuard() { mutex_.unlock(); }

    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    Mutex& mutex_;
};

/** RAII wrapper around a Win32 CONDITION_VARIABLE. */
class ConditionVar {
public:
    ConditionVar() { InitializeConditionVariable(&cv_); }
    ~ConditionVar() = default;

    ConditionVar(const ConditionVar&) = delete;
    ConditionVar& operator=(const ConditionVar&) = delete;

    void wait(Mutex& m) { SleepConditionVariableCS(&cv_, m.native(), INFINITE); }
    void notify_one() { WakeConditionVariable(&cv_); }
    void notify_all() { WakeAllConditionVariable(&cv_); }

private:
    CONDITION_VARIABLE cv_;
};

/** Fixed-size worker thread pool for executing queued tasks. */
class ThreadPool {
public:
    explicit ThreadPool(std::size_t num_threads);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    /** Enqueue a task to be executed by a worker thread. */
    bool enqueue(std::function<void()> task);

    /** Signal all workers to drain remaining tasks and exit. */
    void shutdown();

    std::size_t worker_count() const { return workers_.size(); }

private:
    static DWORD WINAPI worker_entry(LPVOID param);
    void worker_loop();

    std::vector<HANDLE> workers_;
    std::queue<std::function<void()>> tasks_;
    Mutex mutex_;
    ConditionVar cv_;
    bool stopping_;
};

} // namespace net
