#ifndef CAPTURE_COMMON_RUNTIME_CONSTANTS_H
#define CAPTURE_COMMON_RUNTIME_CONSTANTS_H

#include "common/runtime_protocol.h"
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace capture
{
inline constexpr std::size_t DEFAULT_STREAM_COUNT = 5;
inline constexpr std::size_t MAX_STREAM_COUNT = 5;
inline constexpr std::uint64_t DEFAULT_FRAME_COUNT = 30;  // Per stream.
inline constexpr std::uint64_t MAX_FRAME_COUNT = 1000000; // Per simulation run.
inline constexpr std::uint32_t DEFAULT_FRAME_RATE = 30;   // Frames per second.
inline constexpr std::uint32_t MAX_FRAME_RATE = 240;
inline constexpr std::size_t DEFAULT_QUEUE_CAPACITY = 64; // Frame records.
inline constexpr std::size_t MAX_QUEUE_CAPACITY = 65536;
inline constexpr std::size_t DEFAULT_WORKER_COUNT = 1;
inline constexpr std::size_t MAX_WORKER_COUNT = 8;
inline constexpr std::size_t DEFAULT_EXECUTOR_CAPACITY = 2; // Pending jobs.
inline constexpr std::chrono::milliseconds DEFAULT_QUEUE_TIMEOUT{1000};
inline constexpr std::chrono::milliseconds CONTROL_POLL_INTERVAL{20};
inline constexpr std::chrono::milliseconds MAX_OPERATION_DELAY{60000};
inline constexpr std::uint32_t HOST_MONOTONIC_SOURCE_ID =
    1; // One physical host clock.
inline constexpr std::uint64_t NANOSECONDS_PER_SECOND = 1000000000;
inline constexpr std::size_t MAX_TASK_IDENTIFIER_LENGTH = 64;
inline constexpr std::size_t MAX_THREAD_NAME_LENGTH =
    15; // Linux excludes trailing NUL.
inline constexpr int SHA256_HEX_WIDTH = 2;
} // namespace capture

#endif
