#include "thread_pool.hpp"

#include <utility>

namespace net {

ThreadPool::ThreadPool(std::size_t num_threads) : stopping_(false) {
    if (num_threads == 0) {
        num_threads = 1;
    }
    workers_.reserve(num_threads);
    for (std::size_t i = 0; i < num_threads; ++i) {
        HANDLE h = CreateThread(nullptr, 0, &ThreadPool::worker_entry, this, 0, nullptr);
        if (h != nullptr) {
            workers_.push_back(h);
        }
    }
}

ThreadPool::~ThreadPool() {
    shutdown();
}

bool ThreadPool::enqueue(std::function<void()> task) {
    {
        LockGuard lock(mutex_);
        if (stopping_) {
            return false;
        }
        tasks_.push(std::move(task));
    }
    cv_.notify_one();
    return true;
}

void ThreadPool::shutdown() {
    std::vector<HANDLE> handles_to_join;
    {
        LockGuard lock(mutex_);
        if (stopping_) {
            return;
        }
        stopping_ = true;
        handles_to_join.swap(workers_);
    }
    cv_.notify_all();

    for (HANDLE h : handles_to_join) {
        WaitForSingleObject(h, INFINITE);
        CloseHandle(h);
    }
}

DWORD WINAPI ThreadPool::worker_entry(LPVOID param) {
    auto* pool = static_cast<ThreadPool*>(param);
    pool->worker_loop();
    return 0;
}

void ThreadPool::worker_loop() {
    while (true) {
        std::function<void()> task;
        {
            LockGuard lock(mutex_);
            while (!stopping_ && tasks_.empty()) {
                cv_.wait(mutex_);
            }
            if (stopping_ && tasks_.empty()) {
                return;
            }
            task = std::move(tasks_.front());
            tasks_.pop();
        }
        if (task) {
            task();
        }
    }
}

} // namespace net
