#include "common/runtime_log.h"
#include <iomanip>
#include <iostream>
#include <sstream>

namespace capture
{
namespace
{
constexpr unsigned char JSON_CONTROL_LIMIT = 0x20;
constexpr int JSON_ESCAPE_WIDTH = 4;
} // namespace

std::string quote_json(const std::string &value)
{
    std::ostringstream output;
    output << '"';
    for (const unsigned char character : value)
    {
        switch (character)
        {
            case '"':
                output << "\\\"";
                break;
            case '\\':
                output << "\\\\";
                break;
            case '\n':
                output << "\\n";
                break;
            case '\r':
                output << "\\r";
                break;
            case '\t':
                output << "\\t";
                break;
            default:
                if (character < JSON_CONTROL_LIMIT)
                {
                    output << "\\u" << std::hex << std::setw(JSON_ESCAPE_WIDTH)
                           << std::setfill('0')
                           << static_cast<unsigned int>(character);
                }
                else
                {
                    output << character;
                }
        }
    }
    output << '"';
    return output.str();
}

void log_event(const std::string &task_id,
               const std::string &event,
               const std::string &detail,
               bool is_error,
               const std::string &device_id)
{
    std::ostringstream output;
    output << "{\"device_id\":" << quote_json(device_id)
           << ",\"task_id\":" << quote_json(task_id)
           << ",\"event\":" << quote_json(event)
           << ",\"detail\":" << quote_json(detail)
           << ",\"severity\":" << quote_json(is_error ? "error" : "info")
           << "}\n";
    std::cerr << output.str();
}
} // namespace capture
