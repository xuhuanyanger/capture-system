#include "capture_manager/command_line.h"
#include "common/runtime_log.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <system_error>

namespace
{
constexpr int EXIT_SUCCESSFUL_TASK = 0;
constexpr int EXIT_FAILED_TASK = 1;
constexpr int EXIT_INVALID_CONFIGURATION = 2;
std::atomic<bool> is_signal_stop_requested{false};
static_assert(std::atomic<bool>::is_always_lock_free,
              "signal stop flag must be lock-free");

extern "C" void handle_stop_signal(int)
{
    // No logging, allocation or locks inside async signal context.
    is_signal_stop_requested.store(true, std::memory_order_relaxed);
}

void install_signal_handlers()
{
    struct sigaction action{};
    action.sa_handler = handle_stop_signal;
    if (sigemptyset(&action.sa_mask) != 0
        || sigaction(SIGINT, &action, nullptr) != 0
        || sigaction(SIGTERM, &action, nullptr) != 0)
    {
        throw std::system_error(
            errno, std::generic_category(), "install stop signal handlers");
    }
}
} // namespace

int main(int argument_count, char *arguments[])
{
    std::string task_id;
    try
    {
        const auto command =
            capture::parse_command_line(argument_count, arguments);
        if (command.is_help_requested)
        {
            capture::print_help();
            return EXIT_SUCCESSFUL_TASK;
        }
        task_id = command.capture.task_id;
        install_signal_handlers();
        capture::CaptureManager manager(command.capture);
        const auto summary = manager.run(
            []
            {
                return is_signal_stop_requested.load(std::memory_order_relaxed);
            });
        std::cout << "{\"task_id\":" << capture::quote_json(task_id)
                  << ",\"state\":"
                  << capture::quote_json(
                         capture::task_state_name(manager.state()))
                  << ",\"reason\":" << capture::quote_json(summary.reason)
                  << "}\n";
        return summary.is_successful ? EXIT_SUCCESSFUL_TASK : EXIT_FAILED_TASK;
    }
    catch (const std::exception &error)
    {
        capture::log_event(
            task_id, "configuration_or_runtime_error", error.what(), true);
        return EXIT_INVALID_CONFIGURATION;
    }
}
