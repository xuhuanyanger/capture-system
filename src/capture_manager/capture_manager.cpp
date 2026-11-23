#include "capture_manager/capture_manager.h"
#include "common/runtime_log.h"
#include <algorithm>
#include <condition_variable>

namespace capture
{
namespace
{
bool can_transition(TaskState source, TaskState destination)
{
    switch (source)
    {
        case TaskState::Idle:
            return destination == TaskState::Preparing;
        case TaskState::Preparing:
            return destination == TaskState::Ready
                   || destination == TaskState::Stopping;
        case TaskState::Ready:
            return destination == TaskState::Recording
                   || destination == TaskState::Stopping;
        case TaskState::Recording:
            return destination == TaskState::Stopping;
        case TaskState::Stopping:
            return destination == TaskState::Completed
                   || destination == TaskState::Failed;
        default:
            return false; // Terminal tasks require a fresh manager, preventing
                          // accidental reuse.
    }
}
} // namespace

const char *task_state_name(TaskState state)
{
    switch (state)
    {
        case TaskState::Idle:
            return "IDLE";
        case TaskState::Preparing:
            return "PREPARING";
        case TaskState::Ready:
            return "READY";
        case TaskState::Recording:
            return "RECORDING";
        case TaskState::Stopping:
            return "STOPPING";
        case TaskState::Completed:
            return "COMPLETED";
        case TaskState::Failed:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

CaptureManager::CaptureManager(CaptureConfig config)
    : config_(std::move(config))
{
    if (!config_.output_root.is_absolute()
        || !TaskStorage::is_valid_task_id(config_.task_id)
        || config_.queue_capacity == 0
        || config_.queue_capacity > MAX_QUEUE_CAPACITY
        || config_.queue_timeout.count() <= 0
        || config_.queue_timeout > MAX_OPERATION_DELAY
        || config_.write_delay.count() < 0
        || config_.write_delay > MAX_OPERATION_DELAY
        || config_.worker_count == 0 || config_.worker_count > MAX_WORKER_COUNT
        || config_.executor_capacity == 0
        || config_.executor_capacity > MAX_QUEUE_CAPACITY)
    {
        throw std::invalid_argument(
            "invalid capture limits, absolute output root or task identifier");
    }
    // Validate before creating files or threads.
    const SimulatedFrameSource validated_source(config_.simulation);
    summary_.task_id = config_.task_id;
    summary_.stream_counts.resize(config_.simulation.stream_count, 0);
    summary_.requested_frames = config_.simulation.frame_count;
    summary_.frame_rate = config_.simulation.frame_rate;
}

void CaptureManager::transition(TaskState destination)
{
    const auto previous = state_.load();
    if (!can_transition(previous, destination))
    {
        throw std::logic_error("invalid task state transition");
    }
    state_.store(destination);
    log_event(config_.task_id, "state_changed", task_state_name(destination));
}

void CaptureManager::request_stop()
{
    is_stopping_.store(true);
}
TaskState CaptureManager::state() const
{
    return state_.load();
}

bool CaptureManager::is_stop_requested(
    const std::function<bool()> &has_external_stop)
{
    if (has_external_stop && has_external_stop())
    {
        request_stop();
    }
    return is_stopping_.load();
}

void CaptureManager::pause_writer(
    const std::function<bool()> &has_external_stop)
{
    const auto deadline =
        std::chrono::steady_clock::now() + config_.write_delay;
    std::mutex timer_mutex;
    std::condition_variable timer;
    while (std::chrono::steady_clock::now() < deadline
           && !is_stop_requested(has_external_stop))
    {
        std::unique_lock<std::mutex> lock(timer_mutex);
        timer.wait_until(
            lock,
            std::min(deadline,
                     std::chrono::steady_clock::now() + CONTROL_POLL_INTERVAL));
    }
}

void CaptureManager::drain(BoundedQueue<FrameRecord> &queue,
                           TaskStorage &storage,
                           FrameSource &source,
                           const std::function<bool()> &has_external_stop)
{
    FrameRecord record;
    while (true)
    {
        if (is_stop_requested(has_external_stop))
        {
            source.request_stop();
        }
        const auto result = queue.pop_for(record, CONTROL_POLL_INTERVAL);
        if (result == QueueResult::Closed)
        {
            return;
        }
        if (result == QueueResult::Timeout)
        {
            continue;
        }
        if (state() == TaskState::Ready)
        {
            transition(TaskState::Recording);
        }
        if (record.stream_id >= summary_.stream_counts.size()
            || record.timestamp.sequence
                   != summary_.stream_counts[record.stream_id])
        {
            throw std::runtime_error(
                "source sequence or stream identity mismatch");
        }
        pause_writer(has_external_stop);
        storage.append(record);
        ++summary_.stream_counts[record.stream_id];
    }
}

void CaptureManager::produce(FrameSource &source,
                             BoundedQueue<FrameRecord> &queue)
{
    try
    {
        source.produce(
            [&](FrameRecord record)
            {
                if (queue.push_for(record, config_.queue_timeout)
                    != QueueResult::Success)
                {
                    throw std::runtime_error(
                        "frame queue timeout or closed: stream_id="
                        + std::to_string(record.stream_id) + " sequence="
                        + std::to_string(record.timestamp.sequence));
                }
            });
    }
    catch (...)
    {
        queue.close();
        throw; // The owner consumes the exception through the future.
    }
    queue.close();
}

void CaptureManager::record_failure(const std::string &reason)
{
    if (summary_.is_successful || summary_.reason.empty())
    {
        summary_.reason = reason;
    }
    summary_.is_successful = false;
    log_event(config_.task_id, "task_failure", reason, true);
}

TaskSummary CaptureManager::run(const std::function<bool()> &has_external_stop)
{
    transition(TaskState::Preparing);
    BoundedQueue<FrameRecord> queue(config_.queue_capacity);
    SimulatedFrameSource source(config_.simulation);
    std::unique_ptr<TaskStorage> storage;
    std::unique_ptr<NamedExecutor> executor;
    std::future<void> producer;
    try
    {
        storage =
            std::make_unique<TaskStorage>(config_.output_root, config_.task_id);
        executor = std::make_unique<NamedExecutor>(
            ExecutorConfig{"capture-source",
                           config_.worker_count,
                           config_.executor_capacity,
                           config_.queue_timeout,
                           config_.task_id});
        transition(TaskState::Ready);
        producer = executor->submit(
            [&]
            {
                produce(source, queue);
            });
        drain(queue, *storage, source, has_external_stop);
        producer.get();
        const bool has_all_frames =
            std::all_of(summary_.stream_counts.begin(),
                        summary_.stream_counts.end(),
                        [this](std::uint64_t count)
                        {
                            return count == config_.simulation.frame_count;
                        });
        if (!is_stopping_.load() && !has_all_frames)
        {
            throw std::runtime_error("source ended with missing frames");
        }
        summary_.is_successful = !is_stopping_.load();
        summary_.reason =
            summary_.is_successful ? "source_exhausted" : "stop_requested";
    }
    catch (const std::exception &error)
    {
        record_failure(error.what());
    }
    source.request_stop();
    queue.close();
    if (producer.valid())
    {
        try
        {
            producer.get();
        }
        catch (const std::exception &error)
        {
            record_failure(error.what());
        }
    }
    if (executor)
    {
        executor->shutdown();
    }
    transition(TaskState::Stopping);
    summary_.queue = queue.metrics();
    if (storage)
    {
        try
        {
            storage->finalize(summary_);
        }
        catch (const std::exception &error)
        {
            record_failure(error.what());
        }
    }
    transition(summary_.is_successful ? TaskState::Completed
                                      : TaskState::Failed);
    return summary_;
}
} // namespace capture
