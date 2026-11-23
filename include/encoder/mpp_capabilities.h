#ifndef CAPTURE_ENCODER_MPP_CAPABILITIES_H
#define CAPTURE_ENCODER_MPP_CAPABILITIES_H

#include <chrono>

namespace capture
{
inline constexpr const char *MPP_PROBE_TASK_ID = "mpp-probe";
inline constexpr const char *MPP_PROBE_DEVICE_ID = "local-board";
inline constexpr std::chrono::milliseconds MPP_PROBE_OPERATION_TIMEOUT{
    1000}; // MPP IO wait only.
struct MppProbeResult
{
    bool is_h264_available =
        false; // Runtime detection, not a throughput or encode-output test.
    int native_status =
        0; // Original MPP status for diagnosis on the target board.
};

// Creates an H.264 encoder context and checks finite input/output timeout
// controls. No frames are submitted. Errors preserve native MPP status; no
// simulated fallback.
MppProbeResult probe_mpp_h264(std::chrono::milliseconds operation_timeout);
} // namespace capture

#endif
