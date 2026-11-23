#include "camera_manager/v4l2_camera.h"
#include "camera_manager/nv12_layout.h"
#include "common/runtime_constants.h"
#include "common/runtime_log.h"
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <filesystem>
#include <poll.h>
#include <array>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <system_error>

namespace capture
{
namespace
{
constexpr std::uint32_t CAMERA_BUFFER_COUNT = 4; // MMAP buffers, per camera.
constexpr std::uint32_t MIN_CAMERA_BUFFERS = 2;
constexpr std::uint32_t MAX_CAMERA_BUFFERS = 32;
constexpr std::uint32_t MAX_DIMENSION = 4096;
constexpr std::size_t MAX_PLANE_BYTES = 64 * 1024 * 1024;
constexpr std::uint32_t CHROMA_DIVISOR = 2;
constexpr std::uint64_t NANOSECONDS_PER_MICROSECOND = 1000;
constexpr std::uint64_t MICROSECONDS_PER_SECOND = 1000000;

int device_ioctl(int descriptor, unsigned long request, void *argument)
{
    int status;
    do
    {
        status = ::ioctl(descriptor, request, argument);
    } while (status < 0 && errno == EINTR);
    return status;
}

void require_device(int status, const char *operation)
{
    if (status < 0)
    {
        throw std::system_error(errno, std::generic_category(), operation);
    }
}

struct PlaneMapping
{
    void *address = MAP_FAILED;
    std::size_t length = 0;
};
struct CameraMapping
{
    std::vector<PlaneMapping> planes;
};

Nv12PlaneView payload_plane(const PlaneMapping &mapping,
                            std::size_t bytes_used,
                            std::size_t offset,
                            std::size_t stride)
{
    if (mapping.address == MAP_FAILED || bytes_used > mapping.length
        || offset > bytes_used)
    {
        throw std::runtime_error("invalid V4L2 payload extent");
    }
    return {static_cast<const std::uint8_t *>(mapping.address) + offset,
            bytes_used - offset,
            stride};
}
} // namespace

class V4l2Camera::Implementation
{
  public:
    explicit Implementation(CameraConfig config) : config_(std::move(config))
    {
    }
    ~Implementation()
    {
        if (is_streaming_)
        {
            const auto status =
                device_ioctl(descriptor_, VIDIOC_STREAMOFF, &buffer_type_);
            report_cleanup(status, "streamoff");
        }
        for (const auto &mapping : mappings_)
        {
            for (const auto &plane : mapping.planes)
            {
                if (plane.address != MAP_FAILED)
                {
                    report_cleanup(::munmap(plane.address, plane.length),
                                   "munmap");
                }
            }
        }
        if (descriptor_ >= 0)
        {
            report_cleanup(::close(descriptor_), "close");
        }
    }

    void initialize()
    {
        validate();
        const auto resolved_device = std::filesystem::canonical(config_.device);
        descriptor_ = ::open(resolved_device.c_str(),
                             O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        require_device(descriptor_, "open V4L2 camera");
        v4l2_capability capability{};
        require_device(device_ioctl(descriptor_, VIDIOC_QUERYCAP, &capability),
                       "query V4L2 capability");
        const auto flags = (capability.capabilities & V4L2_CAP_DEVICE_CAPS) != 0
                               ? capability.device_caps
                               : capability.capabilities;
        if ((flags & V4L2_CAP_STREAMING) == 0)
        {
            throw std::runtime_error("camera does not support streaming IO");
        }
        is_multiplanar_ = (flags & V4L2_CAP_VIDEO_CAPTURE_MPLANE) != 0;
        if (!is_multiplanar_ && (flags & V4L2_CAP_VIDEO_CAPTURE) == 0)
        {
            throw std::runtime_error("device is not a video capture node");
        }
        buffer_type_ = is_multiplanar_ ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE
                                       : V4L2_BUF_TYPE_VIDEO_CAPTURE;
        configure_format();
        configure_rate();
        allocate_buffers();
        require_device(
            device_ioctl(descriptor_, VIDIOC_STREAMON, &buffer_type_),
            "start V4L2 stream");
        is_streaming_ = true;
    }

    bool read(CapturedNv12Frame &frame, const std::atomic<bool> &is_stopping)
    {
        const auto deadline =
            std::chrono::steady_clock::now() + config_.timeout;
        while (!is_stopping.load())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                throw std::runtime_error("V4L2 frame wait timed out: "
                                         + config_.device);
            }
            pollfd descriptor{descriptor_, POLLIN, 0};
            const auto status =
                ::poll(&descriptor,
                       1,
                       static_cast<int>(CONTROL_POLL_INTERVAL.count()));
            if ((status < 0 && errno == EINTR) || status == 0)
            {
                continue;
            }
            require_device(status, "poll V4L2 camera");
            if ((descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
            {
                throw std::runtime_error(
                    "V4L2 device disconnected or stream error: "
                    + config_.device);
            }
            if (dequeue(frame))
            {
                return true;
            }
        }
        return false;
    }

  private:
    void validate() const
    {
        if (config_.device.empty() || config_.width == 0 || config_.height == 0
            || config_.width > MAX_DIMENSION || config_.height > MAX_DIMENSION
            || config_.width % CHROMA_DIVISOR != 0
            || config_.height % CHROMA_DIVISOR != 0 || config_.frame_rate == 0
            || config_.frame_rate > MAX_FRAME_RATE
            || config_.timeout.count() <= 0
            || config_.timeout > MAX_OPERATION_DELAY)
        {
            throw std::invalid_argument("invalid V4L2 camera configuration");
        }
    }

    void report_cleanup(int status, const char *operation) const
    {
        if (status < 0)
        {
            log_event("board-capture",
                      "v4l2_cleanup_failed",
                      operation,
                      true,
                      config_.device);
        }
    }

    void configure_format()
    {
        v4l2_format format{};
        format.type = buffer_type_;
        if (is_multiplanar_)
        {
            format.fmt.pix_mp.width = config_.width;
            format.fmt.pix_mp.height = config_.height;
            format.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
            if (device_ioctl(descriptor_, VIDIOC_S_FMT, &format) < 0
                || format.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12)
            {
                format.fmt.pix_mp.width = config_.width;
                format.fmt.pix_mp.height = config_.height;
                format.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12M;
                require_device(device_ioctl(descriptor_, VIDIOC_S_FMT, &format),
                               "request NV12M ISP output");
            }
            parse_multiplanar_format(format.fmt.pix_mp);
        }
        else
        {
            format.fmt.pix.width = config_.width;
            format.fmt.pix.height = config_.height;
            format.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
            require_device(device_ioctl(descriptor_, VIDIOC_S_FMT, &format),
                           "request NV12 ISP output");
            if (format.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12
                || format.fmt.pix.width != config_.width
                || format.fmt.pix.height != config_.height)
            {
                throw std::runtime_error(
                    "driver did not accept requested NV12 dimensions");
            }
            plane_count_ = 1;
            strides_[0] = format.fmt.pix.bytesperline;
            strides_[1] = strides_[0];
        }
    }

    void parse_multiplanar_format(const v4l2_pix_format_mplane &format)
    {
        const bool is_nv12 = format.pixelformat == V4L2_PIX_FMT_NV12;
        const bool is_nv12m = format.pixelformat == V4L2_PIX_FMT_NV12M;
        if ((!is_nv12 && !is_nv12m) || format.width != config_.width
            || format.height != config_.height
            || (is_nv12 && format.num_planes != 1)
            || (is_nv12m && format.num_planes != CHROMA_DIVISOR))
        {
            throw std::runtime_error(
                "driver did not accept supported NV12/NV12M layout");
        }
        plane_count_ = format.num_planes;
        strides_[0] = format.plane_fmt[0].bytesperline;
        strides_[1] = is_nv12m ? format.plane_fmt[1].bytesperline : strides_[0];
    }

    void configure_rate()
    {
        if (config_.is_frame_rate_preconfigured)
        {
            return; // External-trigger or sensor-subdevice rate is explicitly
                    // owned by board setup.
        }
        v4l2_streamparm parameters{};
        parameters.type = buffer_type_;
        require_device(device_ioctl(descriptor_, VIDIOC_G_PARM, &parameters),
                       "query camera frame interval");
        if ((parameters.parm.capture.capability & V4L2_CAP_TIMEPERFRAME) == 0)
        {
            throw std::runtime_error(
                "driver cannot configure frame rate through this video node");
        }
        parameters.parm.capture.timeperframe.numerator = 1;
        parameters.parm.capture.timeperframe.denominator = config_.frame_rate;
        require_device(device_ioctl(descriptor_, VIDIOC_S_PARM, &parameters),
                       "configure camera frame interval");
        const auto interval = parameters.parm.capture.timeperframe;
        if (interval.numerator == 0
            || static_cast<std::uint64_t>(interval.numerator)
                       * config_.frame_rate
                   != interval.denominator)
        {
            throw std::runtime_error(
                "driver changed the requested frame interval");
        }
    }

    void prepare_buffer(v4l2_buffer &buffer,
                        std::array<v4l2_plane, VIDEO_MAX_PLANES> &planes,
                        std::uint32_t index) const
    {
        buffer = {};
        buffer.type = buffer_type_;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.index = index;
        if (is_multiplanar_)
        {
            buffer.m.planes = planes.data();
            buffer.length = plane_count_;
        }
    }

    void map_buffer(std::uint32_t index)
    {
        std::array<v4l2_plane, VIDEO_MAX_PLANES> planes{};
        v4l2_buffer buffer{};
        prepare_buffer(buffer, planes, index);
        require_device(device_ioctl(descriptor_, VIDIOC_QUERYBUF, &buffer),
                       "query camera buffer");
        auto &mapping = mappings_[index];
        mapping.planes.resize(plane_count_);
        for (std::size_t plane_index = 0; plane_index < plane_count_;
             ++plane_index)
        {
            const auto length =
                is_multiplanar_ ? planes[plane_index].length : buffer.length;
            const auto offset = is_multiplanar_
                                    ? planes[plane_index].m.mem_offset
                                    : buffer.m.offset;
            if (length == 0 || length > MAX_PLANE_BYTES)
            {
                throw std::runtime_error("invalid V4L2 MMAP plane length");
            }
            auto &plane = mapping.planes[plane_index];
            plane.length = length;
            plane.address = ::mmap(nullptr,
                                   length,
                                   PROT_READ | PROT_WRITE,
                                   MAP_SHARED,
                                   descriptor_,
                                   offset);
            if (plane.address == MAP_FAILED)
            {
                require_device(-1, "map V4L2 buffer");
            }
        }
        require_device(device_ioctl(descriptor_, VIDIOC_QBUF, &buffer),
                       "queue camera buffer");
    }

    void allocate_buffers()
    {
        v4l2_requestbuffers request{};
        request.type = buffer_type_;
        request.memory = V4L2_MEMORY_MMAP;
        request.count = CAMERA_BUFFER_COUNT;
        require_device(device_ioctl(descriptor_, VIDIOC_REQBUFS, &request),
                       "request camera buffers");
        if (request.count < MIN_CAMERA_BUFFERS
            || request.count > MAX_CAMERA_BUFFERS)
        {
            throw std::runtime_error(
                "driver returned unsupported camera buffer count");
        }
        mappings_.resize(request.count);
        for (std::uint32_t index = 0; index < request.count; ++index)
        {
            map_buffer(index);
        }
    }

    void copy_frame(const v4l2_buffer &buffer,
                    const std::array<v4l2_plane, VIDEO_MAX_PLANES> &planes,
                    CapturedNv12Frame &frame)
    {
        if (buffer.index >= mappings_.size()
            || (buffer.flags & V4L2_BUF_FLAG_ERROR) != 0
            || buffer.timestamp.tv_sec < 0 || buffer.timestamp.tv_usec < 0
            || static_cast<std::uint64_t>(buffer.timestamp.tv_usec)
                   >= MICROSECONDS_PER_SECOND)
        {
            throw std::runtime_error("invalid or errored V4L2 capture buffer");
        }
        const auto &mapping = mappings_[buffer.index];
        const auto luma_bytes =
            static_cast<std::size_t>(config_.width) * config_.height;
        frame.pixels.resize(luma_bytes + luma_bytes / CHROMA_DIVISOR);
        if (is_multiplanar_ && buffer.length != plane_count_)
        {
            throw std::runtime_error("V4L2 changed the negotiated plane count");
        }
        const auto luma_offset = is_multiplanar_ ? planes[0].data_offset : 0;
        const auto chroma_plane = plane_count_ == CHROMA_DIVISOR ? 1u : 0u;
        const auto chroma_offset =
            plane_count_ == CHROMA_DIVISOR
                ? planes[1].data_offset
                : luma_offset + strides_[0] * config_.height;
        const auto luma_used =
            is_multiplanar_ ? planes[0].bytesused : buffer.bytesused;
        const auto chroma_used =
            is_multiplanar_ ? planes[chroma_plane].bytesused : buffer.bytesused;
        const auto luma = payload_plane(
            mapping.planes[0], luma_used, luma_offset, strides_[0]);
        const auto chroma = payload_plane(mapping.planes[chroma_plane],
                                          chroma_used,
                                          chroma_offset,
                                          strides_[1]);
        copy_nv12_plane(luma,
                        config_.width,
                        config_.height,
                        frame.pixels.data(),
                        luma_bytes);
        copy_nv12_plane(chroma,
                        config_.width,
                        config_.height / CHROMA_DIVISOR,
                        frame.pixels.data() + luma_bytes,
                        luma_bytes / CHROMA_DIVISOR);
        frame.sequence = buffer.sequence;
        frame.timestamp_ns =
            static_cast<std::uint64_t>(buffer.timestamp.tv_sec)
                * NANOSECONDS_PER_SECOND
            + buffer.timestamp.tv_usec * NANOSECONDS_PER_MICROSECOND;
        frame.timestamp_flags = buffer.flags;
        frame.dequeue_monotonic_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count();
    }

    bool dequeue(CapturedNv12Frame &frame)
    {
        std::array<v4l2_plane, VIDEO_MAX_PLANES> planes{};
        v4l2_buffer buffer{};
        prepare_buffer(buffer, planes, 0);
        const auto status = device_ioctl(descriptor_, VIDIOC_DQBUF, &buffer);
        if (status < 0 && errno == EAGAIN)
        {
            return false;
        }
        require_device(status, "dequeue camera buffer");
        try
        {
            copy_frame(buffer, planes, frame);
        }
        catch (...)
        {
            report_cleanup(device_ioctl(descriptor_, VIDIOC_QBUF, &buffer),
                           "requeue after copy failure");
            throw;
        }
        require_device(device_ioctl(descriptor_, VIDIOC_QBUF, &buffer),
                       "requeue camera buffer");
        return true;
    }

    CameraConfig config_;
    int descriptor_ = -1;
    v4l2_buf_type buffer_type_ = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    bool is_multiplanar_ = false;
    bool is_streaming_ = false;
    std::size_t plane_count_ = 0;
    std::array<std::size_t, CHROMA_DIVISOR> strides_{};
    std::vector<CameraMapping> mappings_;
};

V4l2Camera::V4l2Camera(const CameraConfig &config)
    : implementation_(std::make_unique<Implementation>(config))
{
    implementation_->initialize();
}
V4l2Camera::~V4l2Camera() = default;
bool V4l2Camera::read(CapturedNv12Frame &frame,
                      const std::atomic<bool> &is_stopping)
{
    return implementation_->read(frame, is_stopping);
}
} // namespace capture
