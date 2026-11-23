#ifndef CAPTURE_COMMON_RUNTIME_LOG_H
#define CAPTURE_COMMON_RUNTIME_LOG_H

#include <string>

namespace capture
{
// Quotes arbitrary text for JSON logs and task metadata; never pass
// secrets/payloads.
std::string quote_json(const std::string &value);
// Writes one structured event; hardware adapters supply explicit device
// identity.
void log_event(const std::string &task_id,
               const std::string &event,
               const std::string &detail,
               bool is_error = false,
               const std::string &device_id = "host-simulator");
} // namespace capture

#endif
