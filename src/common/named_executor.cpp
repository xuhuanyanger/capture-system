#include "common/named_executor.h"
#include "common/runtime_constants.h"
#include "common/runtime_log.h"
#include <pthread.h>
#include <system_error>

namespace capture
{
NamedExecutor::NamedExecutor(const ExecutorConfig &config)
    : config_(config), jobs_(config.queue_capacity)
{
    if (config.name.empty() || config.name.size() > MAX_THREAD_NAME_LENGTH
        || config.worker_count == 0 || config.worker_count > MAX_WORKER_COUNT
        || config.queue_capacity > MAX_QUEUE_CAPACITY
        || config.submit_timeout.count() <= 0
        || config.submit_timeout > MAX_OPERATION_DELAY)
    {
        throw std::invalid_argument("invalid named executor configuration");
    }
    workers_.reserve(config.worker_count);
    try
    {
        for (std::size_t index = 0; index < config.worker_count; ++index)
        {
            workers_.emplace_back(
                [this]
                {
                    run_worker();
                });
        }
    }
    catch (...)
    {
        shutdown();
        throw; // Roll back partially created workers without hiding the
               // failure.
    }
}

NamedExecutor::~NamedExecutor()
{
    shutdown();
}

std::future<void> NamedExecutor::submit(std::function<void()> job)
{
    if (!job)
    {
        throw std::invalid_argument("executor requires a nonempty job");
    }
    auto task = std::make_shared<std::packaged_task<void()>>(
        [this, job = std::move(job)]
        {
            const int error_code =
                pthread_setname_np(pthread_self(), config_.name.c_str());
            if (error_code != 0)
            {
                log_event(config_.task_id,
                          "executor_name_error",
                          config_.name + ": " + std::to_string(error_code),
                          true,
                          config_.device_id);
            }
            job();
        });
    auto completion = task->get_future();
    const auto result = jobs_.push_for(
        [task]
        {
            (*task)();
        },
        config_.submit_timeout);
    if (result != QueueResult::Success)
    {
        throw std::runtime_error(
            "executor submission timed out or executor closed");
    }
    return completion;
}

void NamedExecutor::shutdown()
{
    jobs_.close();
    if (workers_.empty())
    {
        return;
    }
    for (auto &worker : workers_)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }
    workers_.clear();
}

void NamedExecutor::run_worker()
{
    std::function<void()> job;
    while (jobs_.pop_for(job, CONTROL_POLL_INTERVAL) != QueueResult::Closed)
    {
        if (job)
        {
            job(); // packaged_task captures callback exceptions for the
                   // submitting owner.
            job = {};
        }
    }
}
} // namespace capture
