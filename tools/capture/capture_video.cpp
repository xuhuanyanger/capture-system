#include "capture_manager/board_capture.h"
#include "common/runtime_log.h"
#include <atomic>
#include <charconv>
#include <csignal>
#include <iostream>
#include <limits>
#include <map>
#include <set>

namespace
{
std::atomic<bool> is_stopping{false};
static_assert(std::atomic<bool>::is_always_lock_free,
              "signal stop flag must be lock-free");

extern "C" void handle_stop(int)
{
    is_stopping.store(true, std::memory_order_relaxed);
}

std::uint32_t positive_number(const std::string &value)
{
    std::uint32_t number = 0;
    const auto parsed =
        std::from_chars(value.data(), value.data() + value.size(), number);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
        || number == 0)
    {
        throw std::invalid_argument("expected positive integer: " + value);
    }
    return number;
}

void print_help()
{
    std::cout << "Usage: capture-video --camera /dev/videoN [--camera "
                 "/dev/videoM ...]\n"
              << "  --output ABSOLUTE_ROOT --task-id ID --width PIXELS "
                 "--height PIXELS\n"
              << "  --fps RATE --bitrate BITS_PER_SECOND --frames COUNT "
                 "--timeout-ms MS\n"
              << "  [--preconfigured-rate]\n"
              << "Real NV12 V4L2 -> MPP H264 bring-up only; mandatory "
                 "audio/IMU/sync are not yet integrated.\n"
              << "No production completion marker is generated. Camera nodes "
                 "must already output NV12.\n";
}

capture::BoardCaptureConfig parse(int argument_count, char *arguments[])
{
    capture::BoardCaptureConfig config;
    std::set<std::string> seen;
    const std::map<std::string, std::uint32_t *> numeric_fields{
        {"--width", &config.encoder.width},
        {"--height", &config.encoder.height},
        {"--fps", &config.encoder.frame_rate},
        {"--bitrate", &config.encoder.bitrate}};
    for (int index = 1; index < argument_count; ++index)
    {
        const std::string option(arguments[index]);
        if (option != "--camera" && !seen.insert(option).second)
        {
            throw std::invalid_argument("duplicate video option: " + option);
        }
        if (option == "--preconfigured-rate")
        {
            config.is_frame_rate_preconfigured = true;
            continue;
        }
        if (index + 1 >= argument_count)
        {
            throw std::invalid_argument("missing video option value: "
                                        + option);
        }
        const std::string value(arguments[++index]);
        const auto numeric = numeric_fields.find(option);
        if (numeric != numeric_fields.end())
        {
            *numeric->second = positive_number(value);
        }
        else if (option == "--camera")
        {
            config.cameras.push_back(value);
        }
        else if (option == "--output")
        {
            config.output_root = value;
        }
        else if (option == "--task-id")
        {
            config.task_id = value;
        }
        else if (option == "--frames")
        {
            config.frame_count = positive_number(value);
        }
        else if (option == "--timeout-ms")
        {
            config.encoder.timeout =
                std::chrono::milliseconds(positive_number(value));
        }
        else
        {
            throw std::invalid_argument("unknown video option: " + option);
        }
    }
    return config;
}
} // namespace

int main(int argument_count, char *arguments[])
{
    if (argument_count == 2 && std::string(arguments[1]) == "--help")
    {
        print_help();
        return 0;
    }
    std::string task_id;
    try
    {
        auto config = parse(argument_count, arguments);
        task_id = config.task_id;
        struct sigaction action{};
        action.sa_handler = handle_stop;
        if (sigemptyset(&action.sa_mask) != 0
            || sigaction(SIGTERM, &action, nullptr) != 0
            || sigaction(SIGINT, &action, nullptr) != 0)
        {
            throw std::runtime_error(
                "cannot install board capture stop handlers");
        }
        return capture::capture_board_video(config, is_stopping) ? 0 : 1;
    }
    catch (const std::exception &error)
    {
        capture::log_event(
            task_id, "board_video_failed", error.what(), true, "rk3576");
        return 1;
    }
}
