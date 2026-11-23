#include "encoder/mpp_capabilities.h"
#include "common/runtime_log.h"
#include <iostream>

int main()
{
    try
    {
        const auto result =
            capture::probe_mpp_h264(capture::MPP_PROBE_OPERATION_TIMEOUT);
        std::cout << "{\"task_id\":"
                  << capture::quote_json(capture::MPP_PROBE_TASK_ID)
                  << ",\"device_id\":"
                  << capture::quote_json(capture::MPP_PROBE_DEVICE_ID)
                  << ",\"backend\":\"rockchip_mpp\",\"is_h264_available\":"
                  << (result.is_h264_available ? "true" : "false")
                  << ",\"native_status\":" << result.native_status << "}\n";
        if (!result.is_h264_available)
        {
            capture::log_event(capture::MPP_PROBE_TASK_ID,
                               "mpp_encoder_unavailable",
                               "native_status="
                                   + std::to_string(result.native_status),
                               true,
                               capture::MPP_PROBE_DEVICE_ID);
        }
        return result.is_h264_available ? 0 : 1;
    }
    catch (const std::exception &error)
    {
        capture::log_event(capture::MPP_PROBE_TASK_ID,
                           "mpp_probe_failed",
                           error.what(),
                           true,
                           capture::MPP_PROBE_DEVICE_ID);
        return 1;
    }
}
