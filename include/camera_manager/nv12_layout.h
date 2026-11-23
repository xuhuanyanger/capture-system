#ifndef CAPTURE_CAMERA_NV12_LAYOUT_H
#define CAPTURE_CAMERA_NV12_LAYOUT_H

#include <cstddef>
#include <cstdint>

namespace capture
{
struct Nv12PlaneView
{
    const std::uint8_t *data =
        nullptr; // Starts after V4L2 data_offset, valid until QBUF.
    std::size_t size_bytes =
        0; // Actual bytesused, bounded by the MMAP allocation.
    std::size_t stride_bytes =
        0; // Driver padding is excluded from the packed output.
};
// Bounds-checks actual payload and destination, then packs rows without
// padding. Rejects truncated planes instead of copying stale bytes from a
// previous frame.
void copy_nv12_plane(const Nv12PlaneView &plane,
                     std::size_t width,
                     std::size_t rows,
                     std::uint8_t *destination,
                     std::size_t destination_bytes);
} // namespace capture
#endif
