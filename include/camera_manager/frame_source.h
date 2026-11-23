#ifndef CAPTURE_CAMERA_FRAME_SOURCE_H
#define CAPTURE_CAMERA_FRAME_SOURCE_H

#include <cstdint>
#include <functional>
#include "common/timestamp.h"

namespace capture
{
// Simulation-only metadata; not image pixels or an encoded video packet.
struct FrameRecord
{
    std::uint32_t stream_id =
        0; // Zero-based stream identity, separate from clock identity.
    capture_timestamp
        timestamp{}; // Original host timing; no exposure-sync assertion.
};

class FrameSource
{
  public:
    using FrameSink = std::function<void(FrameRecord)>;
    virtual ~FrameSource() = default;
    // Blocking producer, executed by a named executor; sink may reject by
    // throwing.
    virtual void produce(const FrameSink &sink) = 0;
    // Must wake timer/device waits without performing IO or waiting for
    // completion.
    virtual void request_stop() = 0;
};
} // namespace capture

#endif
