#ifndef CAPTURE_MANAGER_BOARD_CAPTURE_H
#define CAPTURE_MANAGER_BOARD_CAPTURE_H

#include "encoder/mpp_encoder.h"
#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace capture
{
struct BoardCaptureConfig
{
    std::vector<std::string>
        cameras; // One distinct, stable ISP output node per stream.
    std::filesystem::path output_root;
    std::string task_id;
    MppEncoderConfig encoder;
    std::uint64_t frame_count =
        0; // Exact number requested per camera; zero is invalid.
    bool is_frame_rate_preconfigured =
        false; // Explicitly trust externally configured sensor/trigger rate.
};

// Records actual H.264 elementary streams and original timestamps. This
// video-only bring-up path does not satisfy the final mandatory
// audio/IMU/synchronization gate and never publishes a production .complete
// marker. Returns false on partial data.
bool capture_board_video(const BoardCaptureConfig &config,
                         std::atomic<bool> &is_stopping);
} // namespace capture
#endif
