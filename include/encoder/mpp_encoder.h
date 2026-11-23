#ifndef CAPTURE_ENCODER_MPP_ENCODER_H
#define CAPTURE_ENCODER_MPP_ENCODER_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace capture
{
struct MppEncoderConfig
{
    std::string task_id; // Log correlation provided by the task owner.
    std::string
        device_id; // Stable camera identity for per-stream cleanup diagnostics.
    std::uint32_t width = 0;      // Visible NV12 width, even pixels.
    std::uint32_t height = 0;     // Visible NV12 height, even pixels.
    std::uint32_t frame_rate = 0; // Frames per second, explicitly configured.
    std::uint32_t bitrate = 0;    // H.264 CBR target bits per second.
    std::chrono::milliseconds timeout{0}; // Finite input/output wait per frame.
};

struct EncodedFrame
{
    std::vector<std::uint8_t>
        bytes; // Annex B H.264 access unit, including IDR headers.
    std::int64_t presentation_time =
        0; // Input time token, preserved by MPP without unit conversion.
    bool is_end_of_stream = false;
};

// Single-owner synchronous H.264 encoder. Input is tightly packed NV12, copied
// into MPP-owned aligned memory; caller may release its source buffer after
// encode returns. No hardware calls are simulated. After an encode error the
// instance cannot be reused.
class MppEncoder
{
  public:
    explicit MppEncoder(const MppEncoderConfig &config);
    ~MppEncoder();
    MppEncoder(const MppEncoder &) = delete;
    MppEncoder &operator=(const MppEncoder &) = delete;
    EncodedFrame encode(const std::vector<std::uint8_t> &nv12,
                        std::int64_t presentation_time,
                        bool is_last_frame);
    static void validate_config(const MppEncoderConfig &config);

  private:
    class Implementation;
    std::unique_ptr<Implementation> implementation_;
};
} // namespace capture
#endif
