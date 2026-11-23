#include "capture_manager/command_line.h"
#include <charconv>
#include <iostream>
#include <set>
#include <string_view>
#include <unordered_map>

namespace capture
{
namespace
{
std::uint64_t parse_positive_or_zero(const std::string &value)
{
    std::uint64_t number = 0;
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size())
    {
        throw std::invalid_argument(
            "option requires an unsigned decimal integer: " + value);
    }
    return number;
}

void apply_number(CaptureConfig &config,
                  const std::string &option,
                  const std::string &value)
{
    const auto number = parse_positive_or_zero(value);
    // Restrict before narrowing to size_t, uint32_t or signed duration types.
    if (number > MAX_FRAME_COUNT)
    {
        throw std::invalid_argument(
            "numeric option exceeds global simulation limit: " + option);
    }
    const std::unordered_map<std::string, std::function<void()>> setters{
        {"--streams",
         [&]
         {
             config.simulation.stream_count = number;
         }},
        {"--frames",
         [&]
         {
             config.simulation.frame_count = number;
         }},
        {"--fps",
         [&]
         {
             config.simulation.frame_rate = static_cast<std::uint32_t>(number);
         }},
        {"--queue-capacity",
         [&]
         {
             config.queue_capacity = number;
         }},
        {"--queue-timeout-ms",
         [&]
         {
             config.queue_timeout = std::chrono::milliseconds(number);
         }},
        {"--workers",
         [&]
         {
             config.worker_count = number;
         }},
        {"--executor-capacity",
         [&]
         {
             config.executor_capacity = number;
         }},
        {"--fail-after",
         [&]
         {
             config.simulation.fail_after = number;
         }},
        {"--write-delay-ms",
         [&]
         {
             config.write_delay = std::chrono::milliseconds(number);
         }}};
    const auto setter = setters.find(option);
    if (setter == setters.end())
    {
        throw std::invalid_argument("unknown option: " + option);
    }
    setter->second();
}
} // namespace

CommandLine parse_command_line(int argument_count, char *arguments[])
{
    CommandLine command;
    bool is_simulation = false;
    std::set<std::string> seen_options;
    for (int index = 1; index < argument_count; ++index)
    {
        const std::string option(arguments[index]);
        if (!seen_options.insert(option).second)
        {
            throw std::invalid_argument("duplicate option: " + option);
        }
        if (option == "--help")
        {
            command.is_help_requested = true;
            continue;
        }
        if (option == "--simulate")
        {
            is_simulation = true;
            continue;
        }
        if (index + 1 >= argument_count)
        {
            throw std::invalid_argument("missing option value: " + option);
        }
        const std::string value(arguments[++index]);
        if (option == "--output")
        {
            command.capture.output_root = value;
        }
        else if (option == "--task-id")
        {
            command.capture.task_id = value;
        }
        else
        {
            apply_number(command.capture, option, value);
        }
    }
    if (!command.is_help_requested && !is_simulation)
    {
        throw std::invalid_argument(
            "--simulate required; hardware capture is not implemented");
    }
    return command;
}

void print_help()
{
    std::cout
        << "Usage: capture-service --simulate --output ABSOLUTE_ROOT --task-id "
           "ID [options]\n"
        << "Simulation metadata only; no image capture, encoding or precision "
           "synchronization.\n"
        << "  --streams COUNT          default " << DEFAULT_STREAM_COUNT << '\n'
        << "  --frames COUNT           per stream, default "
        << DEFAULT_FRAME_COUNT << '\n'
        << "  --fps RATE               default " << DEFAULT_FRAME_RATE << '\n'
        << "  --queue-capacity COUNT   default " << DEFAULT_QUEUE_CAPACITY
        << '\n'
        << "  --queue-timeout-ms MS    default "
        << DEFAULT_QUEUE_TIMEOUT.count() << '\n'
        << "  --workers COUNT          default " << DEFAULT_WORKER_COUNT << '\n'
        << "  --executor-capacity N    default " << DEFAULT_EXECUTOR_CAPACITY
        << '\n'
        << "  --fail-after COUNT       source fault after total records; 0 "
           "disables\n"
        << "  --write-delay-ms MS      slow-storage injection; 0 disables\n";
}
} // namespace capture
