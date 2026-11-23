#ifndef CAPTURE_CAMERA_SIMULATED_FRAME_SOURCE_H
#define CAPTURE_CAMERA_SIMULATED_FRAME_SOURCE_H

#include "camera_manager/frame_source.h"
#include "common/runtime_constants.h"
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace capture
{
struct SimulationConfig
{
    std::size_t stream_count = DEFAULT_STREAM_COUNT;
    std::uint64_t frame_count = DEFAULT_FRAME_COUNT;
    std::uint32_t frame_rate = DEFAULT_FRAME_RATE;
    std::uint64_t fail_after =
        0; // Total delivered records; zero disables injection.
};

// Emits host-clock metadata on a shared schedule; it makes no exposure-sync
// claim.
class SimulatedFrameSource final : public FrameSource
{
  public:
    explicit SimulatedFrameSource(SimulationConfig config);
    void produce(const FrameSink &sink) override;
    void request_stop() override;

  private:
    bool wait_until(std::chrono::steady_clock::time_point deadline);
    SimulationConfig config_;
    std::atomic<bool> is_stopping_{false};
    std::mutex wait_mutex_;
    std::condition_variable wake_up_;
};
} // namespace capture

#endif
