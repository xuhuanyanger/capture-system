#ifndef CAPTURE_COMMON_NAMED_EXECUTOR_H
#define CAPTURE_COMMON_NAMED_EXECUTOR_H

#include "common/bounded_queue.h"
#include <functional>
#include <future>
#include <string>
#include <thread>
#include <vector>

namespace capture
{
struct ExecutorConfig
{
    std::string name;
    std::size_t worker_count;
    std::size_t queue_capacity;
    std::chrono::milliseconds
        submit_timeout; // Maximum enqueue wait, not job execution time.
    std::string
        task_id; // Log correlation; empty only for task-independent workers.
    std::string device_id =
        "host-simulator"; // Hardware owners override the simulation identity.
};

// Owns all background threads; submitted jobs must provide cooperative
// stopping. Exceptions are delivered through futures. shutdown drains accepted
// jobs and joins. submit may be concurrent; shutdown is owner-thread-only and
// never a worker call.
class NamedExecutor
{
  public:
    explicit NamedExecutor(const ExecutorConfig &config);
    ~NamedExecutor();
    NamedExecutor(const NamedExecutor &) = delete;
    NamedExecutor &operator=(const NamedExecutor &) = delete;
    std::future<void> submit(std::function<void()> job);
    void shutdown();

  private:
    void run_worker();
    ExecutorConfig config_;
    BoundedQueue<std::function<void()>> jobs_;
    std::vector<std::thread> workers_;
};
} // namespace capture

#endif
