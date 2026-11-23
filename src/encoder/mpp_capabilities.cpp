#include "encoder/mpp_capabilities.h"
#include "common/runtime_log.h"
#include <rk_mpi.h>
#include <stdexcept>

namespace capture
{
namespace
{
class MppContextOwner
{
  public:
    MppContextOwner() = default;
    MppContextOwner(const MppContextOwner &) = delete;
    MppContextOwner &operator=(const MppContextOwner &) = delete;
    ~MppContextOwner()
    {
        if (context == nullptr)
        {
            return;
        }
        const auto status = mpp_destroy(context);
        if (status != MPP_OK)
        {
            log_event(MPP_PROBE_TASK_ID,
                      "mpp_context_cleanup_failed",
                      std::to_string(status),
                      true,
                      MPP_PROBE_DEVICE_ID);
        }
    }
    MppCtx context = nullptr;
};
} // namespace

MppProbeResult probe_mpp_h264(std::chrono::milliseconds operation_timeout)
{
    if (operation_timeout.count() <= 0
        || operation_timeout.count() > MPP_POLL_MAX)
    {
        throw std::invalid_argument("MPP timeout must be positive and within "
                                    "MPP_POLL_MAX milliseconds");
    }
    MppContextOwner owner;
    MppApi *interface = nullptr;
    auto status = mpp_check_support_format(MPP_CTX_ENC, MPP_VIDEO_CodingAVC);
    if (status != MPP_OK)
    {
        return {false, status};
    }
    status = mpp_create(&owner.context, &interface);
    if (status != MPP_OK)
    {
        return {false, status};
    }
    if (interface == nullptr)
    {
        throw std::runtime_error("MPP created a context without its interface");
    }
    RK_S64 timeout_ms = operation_timeout.count();
    status =
        interface->control(owner.context, MPP_SET_INPUT_TIMEOUT, &timeout_ms);
    if (status != MPP_OK)
    {
        return {false, status};
    }
    status =
        interface->control(owner.context, MPP_SET_OUTPUT_TIMEOUT, &timeout_ms);
    if (status != MPP_OK)
    {
        return {false, status};
    }
    status = mpp_init(owner.context, MPP_CTX_ENC, MPP_VIDEO_CodingAVC);
    return {status == MPP_OK, status};
}
} // namespace capture
