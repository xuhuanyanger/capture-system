#include "encoder/mpp_encoder.h"
#include "encoder/mpp_capabilities.h"
#include <iostream>
#include <stdexcept>

int main()
{
    try
    {
        capture::MppEncoderConfig config;
        config.width = 1920;
        config.height = 1200;
        config.frame_rate = 30;
        config.bitrate =
            8000000; // Test fixture, not a production bitrate recommendation.
        config.timeout = capture::MPP_PROBE_OPERATION_TIMEOUT;
        capture::MppEncoder::validate_config(
            config); // Validation must not initialize hardware.
        ++config.width;
        bool has_rejected_odd_width = false;
        try
        {
            capture::MppEncoder::validate_config(config);
        }
        catch (const std::invalid_argument &)
        {
            has_rejected_odd_width = true;
        }
        bool has_rejected_infinite_wait = false;
        try
        {
            capture::probe_mpp_h264(std::chrono::milliseconds(0));
        }
        catch (const std::invalid_argument &)
        {
            has_rejected_infinite_wait = true;
        }
        if (!has_rejected_odd_width || !has_rejected_infinite_wait)
        {
            throw std::runtime_error(
                "MPP accepted invalid frame layout or wait policy");
        }
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "MPP validation test: " << error.what() << '\n';
        return 1;
    }
}
