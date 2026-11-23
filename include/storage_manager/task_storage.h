#ifndef CAPTURE_STORAGE_TASK_STORAGE_H
#define CAPTURE_STORAGE_TASK_STORAGE_H

#include "camera_manager/frame_source.h"
#include "common/bounded_queue.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace capture
{
struct TaskSummary
{
    std::string task_id;
    bool is_successful =
        false; // True only for an untruncated, error-free simulation.
    std::string
        reason; // Stable completion reason or contextual failure description.
    std::vector<std::uint64_t>
        stream_counts; // Successfully appended records per stream.
    QueueMetrics queue;
    std::uint64_t requested_frames = 0; // Requested records per stream.
    std::uint32_t frame_rate = 0; // Requested simulation frames per second.
};

// Single-writer, exclusive task directory. Writes simulation metadata only.
// Finalize fsyncs data/manifest then publishes a simulation-only digest marker.
// A failed or interrupted task never receives an upload-compatible .complete.
class TaskStorage
{
  public:
    TaskStorage(const std::filesystem::path &root, const std::string &task_id);
    ~TaskStorage();
    TaskStorage(const TaskStorage &) = delete;
    TaskStorage &operator=(const TaskStorage &) = delete;
    void append(const FrameRecord &record);
    void finalize(const TaskSummary &summary);
    static bool is_valid_task_id(const std::string &task_id);

  private:
    class Implementation;
    std::unique_ptr<Implementation> implementation_;
};
} // namespace capture

#endif
