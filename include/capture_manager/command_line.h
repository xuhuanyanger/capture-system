#ifndef CAPTURE_COMMAND_LINE_H
#define CAPTURE_COMMAND_LINE_H

#include "capture_manager/capture_manager.h"

namespace capture
{
struct CommandLine
{
    CaptureConfig capture;
    bool is_help_requested = false;
};
// Parses explicit simulation options only; unknown/duplicate options are
// errors.
CommandLine parse_command_line(int argument_count, char *arguments[]);
void print_help();
} // namespace capture

#endif
