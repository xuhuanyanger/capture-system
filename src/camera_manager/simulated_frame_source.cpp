#include "camera_manager/simulated_frame_source.h"
#include <stdexcept>

namespace capture
{
SimulatedFrameSource::SimulatedFrameSource(SimulationConfig config)
    : config_(config)
{
    if (config.stream_count == 0 || config.stream_count > MAX_STREAM_COUNT
        || config.frame_count == 0 || config.frame_count > MAX_FRAME_COUNT
        || config.frame_rate == 0 || config.frame_rate > MAX_FRAME_RATE
        || (config.fail_after != 0
            && config.fail_after >= config.frame_count * config.stream_count))
    {
        throw std::invalid_argument(
            "simulation stream/frame/rate exceeds supported limits");
    }
}

bool SimulatedFrameSource::wait_until(
    std::chrono::steady_clock::time_point deadline)
{
    std::unique_lock<std::mutex> lock(wait_mutex_);
    wake_up_.wait_until(lock,
                        deadline,
                        [this]
                        {
                            return is_stopping_.load();
                        });
    return !is_stopping_.load();
}

void SimulatedFrameSource::request_stop()
{
    // Pair with the wait mutex to avoid losing a notification before wait
    // begins.
    std::lock_guard<std::mutex> lock(wait_mutex_);
    is_stopping_.store(true);
    wake_up_.notify_all();
}

void SimulatedFrameSource::produce(const FrameSink &sink)
{
    const auto start_time = std::chrono::steady_clock::now();
    const auto interval =
        std::chrono::nanoseconds(NANOSECONDS_PER_SECOND / config_.frame_rate);
    std::uint64_t delivered_count = 0;
    for (std::uint64_t sequence = 0; sequence < config_.frame_count; ++sequence)
    {
        if (!wait_until(start_time + interval * sequence))
        {
            return;
        }
        for (std::size_t stream = 0; stream < config_.stream_count; ++stream)
        {
            if (is_stopping_.load())
            {
                return;
            }
            if (config_.fail_after != 0
                && delivered_count == config_.fail_after)
            {
                throw std::runtime_error(
                    "injected simulation source failure: stream_id="
                    + std::to_string(stream)
                    + " sequence=" + std::to_string(sequence));
            }
            FrameRecord record;
            record.stream_id = static_cast<std::uint32_t>(stream);
            record.timestamp.raw_ticks = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
            record.timestamp.tick_hz = NANOSECONDS_PER_SECOND;
            record.timestamp.sequence = sequence;
            record.timestamp.source_id = HOST_MONOTONIC_SOURCE_ID;
            record.timestamp.clock_domain = CAPTURE_CLOCK_HOST_MONOTONIC;
            record.timestamp.flags =
                CAPTURE_TIME_RAW_VALID | CAPTURE_TIME_SEQUENCE_VALID;
            sink(record);
            ++delivered_count;
        }
    }
}
} // namespace capture
