#ifndef CAPTURE_COMMON_TIMESTAMP_H
#define CAPTURE_COMMON_TIMESTAMP_H

#include <stdint.h>

enum capture_clock_domain
{
    CAPTURE_CLOCK_UNKNOWN = 0,
    CAPTURE_CLOCK_HOST_MONOTONIC = 1,
    CAPTURE_CLOCK_SENSOR = 2,
    CAPTURE_CLOCK_AUDIO = 3,
    CAPTURE_CLOCK_TRIGGER = 4
};

enum capture_timestamp_flags
{
    CAPTURE_TIME_RAW_VALID = 1u << 0,
    CAPTURE_TIME_COMMON_VALID = 1u << 1,
    CAPTURE_TIME_ERROR_VALID = 1u << 2,
    CAPTURE_TIME_SEQUENCE_VALID = 1u << 3
};

/* In-memory metadata, never serialize by dumping this struct. */
struct capture_timestamp
{
    uint64_t raw_ticks; /* Unmodified clock counter; meaningful only with
                           RAW_VALID. */
    uint64_t tick_hz;   /* Counter ticks per second; zero means unknown, never
                           divide by zero. */
    uint64_t common_ns; /* Mapped task timeline in nanoseconds; requires
                           COMMON_VALID. */
    uint64_t error_bound_ns; /* Estimated mapping error in nanoseconds; requires
                                ERROR_VALID. */
    uint64_t
        sequence; /* Stream-local sample sequence; requires SEQUENCE_VALID. */
    uint32_t source_id; /* Physical clock registry identifier in the task
                           manifest. */
    uint32_t epoch;     /* Changes after clock reset or ambiguous wrap; do not
                           interpolate across epochs. */
    uint32_t mapping_version; /* Immutable mapping revision, not the data format
                                 version. */
    enum capture_clock_domain clock_domain; /* Semantic source class; source_id
                                               disambiguates separate clocks. */
    uint32_t flags; /* Validity bitmask; zero-valued numeric fields alone do not
                       imply validity. */
};

#endif
