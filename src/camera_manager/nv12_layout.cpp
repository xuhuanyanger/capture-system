#include "camera_manager/nv12_layout.h"
#include <cstring>
#include <stdexcept>

namespace capture
{
void copy_nv12_plane(const Nv12PlaneView &plane,
                     std::size_t width,
                     std::size_t rows,
                     std::uint8_t *destination,
                     std::size_t destination_bytes)
{
    if (plane.data == nullptr || destination == nullptr || width == 0
        || rows == 0 || plane.stride_bytes < width || plane.size_bytes < width
        || width > destination_bytes / rows)
    {
        throw std::invalid_argument(
            "invalid NV12 plane pointers, dimensions or destination size");
    }
    if (rows - 1 > (plane.size_bytes - width) / plane.stride_bytes)
    {
        throw std::invalid_argument(
            "truncated NV12 payload; driver bytesused does not cover all rows");
    }
    for (std::size_t row = 0; row < rows; ++row)
    {
        std::memcpy(destination + row * width,
                    plane.data + row * plane.stride_bytes,
                    width);
    }
}
} // namespace capture
