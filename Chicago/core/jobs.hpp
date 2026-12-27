// a few threads kept waiting for work that splits: each player's movement on a server
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace chicago {

class Jobs {
public:
    static Jobs& shared() {
        static Jobs jobs;
        return jobs;
    }
    unsigned threads() const { return unsigned(workers_.size()) + 1; }

    // fn(0) to fn(count - 1), on whichever threads are free and this one
    void each(std::size_t count, const std::function<void(std::size_t)>& fn) {
        if (count < 2 || workers_.empty()) {
            for (std::size_t i = 0; i < count; ++i) fn(i);
            return;
        }
        auto task = std::make_shared<Task>();
        task->count = count, task->fn = &fn;
        {
            std::lock_guard lock(mutex_);
            task_ = task, ++generation_;
        }
        wake_.notify_all();
        work(*task);
        std::unique_lock lock(mutex_);
        done_.wait(lock, [&] { return task->done.load() == count; });
    }

    Jobs(const Jobs&) = delete;
    Jobs& operator=(const Jobs&) = delete;

private:
    struct Task {
        std::atomic<std::size_t> next{0}, done{0};
        std::size_t count = 0;
        const std::function<void(std::size_t)>* fn = nullptr;
    };

    Jobs() {
        // leave a core for the system
        const unsigned cores = std::thread::hardware_concurrency();
        for (unsigned i = 1; i < std::min(cores, 8u); ++i)
            workers_.emplace_back([this] {
                unsigned seen = 0;
                for (;;) {
                    std::shared_ptr<Task> task;
                    {
                        std::unique_lock lock(mutex_);
                        wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
                        if (stop_) return;
                        seen = generation_, task = task_;
                    }
                    work(*task);
                }
            });
    }
    ~Jobs() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : workers_) t.join();
    }

    void work(Task& task) {
        // fn is only touched for an index taken, while the caller still waits
        for (std::size_t i; (i = task.next.fetch_add(1)) < task.count;) {
            (*task.fn)(i);
            if (task.done.fetch_add(1) + 1 == task.count) {
                std::lock_guard lock(mutex_);
                done_.notify_all();
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_, done_;
    std::shared_ptr<Task> task_;
    unsigned generation_ = 0;
    bool stop_ = false;
    std::vector<std::thread> workers_;
};

}  // namespace chicago
