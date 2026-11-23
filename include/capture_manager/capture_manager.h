#ifndef CAPTURE_MANAGER_CAPTURE_MANAGER_H
#define CAPTURE_MANAGER_CAPTURE_MANAGER_H

#include "camera_manager/simulated_frame_source.h"
#include "common/named_executor.h"
#include "storage_manager/task_storage.h"
#include <atomic>
#include <functional>

namespace capture
{
enum class TaskState
{
    Idle,
    Preparing,
    Ready,
    Recording,
    Stopping,
    Completed,
    Failed
};
const char *task_state_name(TaskState state);

struct CaptureConfig
{
    std::filesystem::path output_root;
    std::string task_id;
    SimulationConfig simulation;
    std::size_t queue_capacity = DEFAULT_QUEUE_CAPACITY;
    std::chrono::milliseconds queue_timeout = DEFAULT_QUEUE_TIMEOUT;
    std::size_t worker_count = DEFAULT_WORKER_COUNT;
    std::size_t executor_capacity = DEFAULT_EXECUTOR_CAPACITY;
    std::chrono::milliseconds write_delay{
        0}; // Fault injection, not production pacing.
};

// One synchronous simulation task per instance; run/state transitions have one
// owner. request_stop is thread-safe. Signal probes run on the owner, never
// signal handlers.
class CaptureManager
{
  public:
    explicit CaptureManager(CaptureConfig config);
    TaskSummary run(const std::function<bool()> &has_external_stop = {});
    void request_stop();
    TaskState state() const;

  private:
    void transition(TaskState destination);
    bool is_stop_requested(const std::function<bool()> &has_external_stop);
    void drain(BoundedQueue<FrameRecord> &queue,
               TaskStorage &storage,
               FrameSource &source,
               const std::function<bool()> &has_external_stop);
    void produce(FrameSource &source, BoundedQueue<FrameRecord> &queue);
    void pause_writer(const std::function<bool()> &has_external_stop);
    void record_failure(const std::string &reason);
    CaptureConfig config_;
    std::atomic<TaskState> state_{TaskState::Idle};
    std::atomic<bool> is_stopping_{false};
    TaskSummary summary_;
};
} // namespace capture

#endif
