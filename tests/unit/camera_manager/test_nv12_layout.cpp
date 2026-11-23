#include "camera_manager/nv12_layout.h"
#include <array>
#include <iostream>
#include <stdexcept>

int main()
{
    constexpr std::size_t WIDTH = 2;
    constexpr std::size_t ROWS = 2;
    constexpr std::size_t STRIDE = 4;
    const std::array<std::uint8_t, 8> input{{1, 2, 99, 99, 3, 4, 99, 99}};
    std::array<std::uint8_t, 4> output{};
    try
    {
        capture::copy_nv12_plane({input.data(), input.size(), STRIDE},
                                 WIDTH,
                                 ROWS,
                                 output.data(),
                                 output.size());
        if (output != std::array<std::uint8_t, 4>{{1, 2, 3, 4}})
        {
            throw std::runtime_error(
                "driver padding was not removed correctly");
        }
        bool has_rejected_truncation = false;
        try
        {
            capture::copy_nv12_plane({input.data(), STRIDE, STRIDE},
                                     WIDTH,
                                     ROWS,
                                     output.data(),
                                     output.size());
        }
        catch (const std::invalid_argument &)
        {
            has_rejected_truncation = true;
        }
        if (!has_rejected_truncation)
        {
            throw std::runtime_error("truncated bytesused was accepted");
        }
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "NV12 layout test: " << error.what() << '\n';
        return 1;
    }
}
