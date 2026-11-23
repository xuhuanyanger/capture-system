#ifndef CAPTURE_CAMERA_V4L2_CAMERA_H
#define CAPTURE_CAMERA_V4L2_CAMERA_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace capture
{
struct CameraConfig
{
    std::string
        device; // Stable ISP/V4L2 output node, not the raw sensor subdevice.
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t frame_rate = 0;
    std::chrono::milliseconds timeout{0}; // Maximum wait for a frame.
    bool is_frame_rate_preconfigured =
        false; // Explicit sensor/trigger configuration outside this node.
};
struct CapturedNv12Frame
{
    std::vector<std::uint8_t>
        pixels;                 // Tight NV12 after removing driver row padding.
    std::uint32_t sequence = 0; // Original kernel stream counter, may wrap.
    std::uint64_t timestamp_ns =
        0; // Original timeval converted to nanoseconds.
    std::uint64_t dequeue_monotonic_ns =
        0; // Separate delivery time; never substitutes exposure time.
    std::uint32_t timestamp_flags =
        0; // Original V4L2 flags; clock/source validity remains explicit.
};

// Single-owner MMAP capture supporting NV12 and NV12M. Device/media links and
// hardware triggering must already be configured; no guessed register writes.
class V4l2Camera
{
  public:
    explicit V4l2Camera(const CameraConfig &config);
    ~V4l2Camera();
    V4l2Camera(const V4l2Camera &) = delete;
    V4l2Camera &operator=(const V4l2Camera &) = delete;
    bool read(CapturedNv12Frame &frame, const std::atomic<bool> &is_stopping);

  private:
    class Implementation;
    std::unique_ptr<Implementation> implementation_;
};
} // namespace capture
#endif
