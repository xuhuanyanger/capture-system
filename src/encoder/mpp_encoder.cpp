#define MODULE_TAG "capture_mpp_encoder"
#include "encoder/mpp_encoder.h"
#include "common/runtime_log.h"
#include <mpp_buffer.h>
#include <mpp_frame.h>
#include <mpp_meta.h>
#include <mpp_packet.h>
#include <rk_mpi.h>
#include <rk_venc_cfg.h>
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace capture
{
namespace
{
constexpr std::uint32_t PIXEL_ALIGNMENT = 16;
constexpr std::uint32_t CHROMA_SUBSAMPLING = 2;
constexpr std::uint32_t NV12_PLANE_FACTOR = 3;
constexpr std::uint32_t MAX_DIMENSION =
    4096; // Bound allocation in this initial copy backend.
constexpr std::uint32_t MAX_RATE =
    240; // Frames/second, not a hardware capability claim.
constexpr std::uint32_t MAX_BITRATE =
    200000000; // Bits/second; prevents signed MPP overflow.
constexpr std::uint32_t H264_HIGH_PROFILE = 100;
constexpr std::uint32_t H264_LEVEL_51 =
    51; // 1920x1200 exceeds the per-frame macroblock limit of level 4.2.
constexpr std::uint64_t H264_MAX_MACROBLOCKS = 36864;
constexpr std::uint64_t H264_MAX_MACROBLOCKS_PER_SECOND = 983040;
constexpr std::uint8_t BLACK_LUMA = 16;
constexpr std::uint8_t NEUTRAL_CHROMA = 128;
constexpr int CBR_BOUND_DENOMINATOR = 16;
constexpr int CBR_UPPER_NUMERATOR = 17;
constexpr int CBR_LOWER_NUMERATOR = 15;

void require_mpp(MPP_RET status, const char *operation)
{
    if (status != MPP_OK)
    {
        throw std::runtime_error(std::string(operation)
                                 + ": mpp_status=" + std::to_string(status));
    }
}

std::size_t align_pixels(std::uint32_t pixels)
{
    return (pixels + PIXEL_ALIGNMENT - 1) / PIXEL_ALIGNMENT * PIXEL_ALIGNMENT;
}

struct FrameHandles
{
    MppFrame frame = nullptr;
    MppPacket packet = nullptr;
    ~FrameHandles()
    {
        if (frame != nullptr)
        {
            mpp_frame_deinit(&frame);
        }
        if (packet != nullptr)
        {
            mpp_packet_deinit(&packet);
        }
    }
};
} // namespace

void MppEncoder::validate_config(const MppEncoderConfig &config)
{
    const auto macroblocks =
        ((static_cast<std::uint64_t>(config.width) + PIXEL_ALIGNMENT - 1)
         / PIXEL_ALIGNMENT)
        * ((static_cast<std::uint64_t>(config.height) + PIXEL_ALIGNMENT - 1)
           / PIXEL_ALIGNMENT);
    if (macroblocks > H264_MAX_MACROBLOCKS
        || macroblocks * config.frame_rate > H264_MAX_MACROBLOCKS_PER_SECOND
        || config.width == 0 || config.width > MAX_DIMENSION
        || config.height == 0 || config.height > MAX_DIMENSION
        || config.width % CHROMA_SUBSAMPLING != 0
        || config.height % CHROMA_SUBSAMPLING != 0 || config.frame_rate == 0
        || config.frame_rate > MAX_RATE || config.bitrate == 0
        || config.bitrate > MAX_BITRATE || config.timeout.count() <= 0
        || config.timeout.count() > MPP_POLL_MAX)
    {
        throw std::invalid_argument(
            "invalid NV12 dimensions, rate, bitrate or MPP timeout");
    }
}

class MppEncoder::Implementation
{
  public:
    explicit Implementation(const MppEncoderConfig &config)
        : config_(config), horizontal_stride_(align_pixels(config.width)),
          vertical_stride_(align_pixels(config.height))
    {
    }

    ~Implementation()
    {
        // Destroy the context before releasing buffers referenced by in-flight
        // hardware.
        if (context_ != nullptr)
        {
            report_cleanup(mpp_destroy(context_));
        }
        if (input_buffer_ != nullptr)
        {
            report_cleanup(mpp_buffer_put(input_buffer_));
        }
        if (output_buffer_ != nullptr)
        {
            report_cleanup(mpp_buffer_put(output_buffer_));
        }
        if (group_ != nullptr)
        {
            report_cleanup(mpp_buffer_group_put(group_));
        }
        if (configuration_ != nullptr)
        {
            report_cleanup(mpp_enc_cfg_deinit(configuration_));
        }
    }

    void initialize()
    {
        require_mpp(mpp_create(&context_, &interface_), "create encoder");
        if (interface_ == nullptr)
        {
            throw std::runtime_error("MPP did not return an encoder interface");
        }
        RK_S64 timeout_ms = config_.timeout.count();
        require_mpp(
            interface_->control(context_, MPP_SET_INPUT_TIMEOUT, &timeout_ms),
            "set input timeout");
        require_mpp(
            interface_->control(context_, MPP_SET_OUTPUT_TIMEOUT, &timeout_ms),
            "set output timeout");
        require_mpp(mpp_init(context_, MPP_CTX_ENC, MPP_VIDEO_CodingAVC),
                    "initialize H264 encoder");
        require_mpp(mpp_enc_cfg_init(&configuration_),
                    "allocate encoder config");
        require_mpp(
            interface_->control(context_, MPP_ENC_GET_CFG, configuration_),
            "get encoder config");
        configure();
        const auto size = horizontal_stride_ * vertical_stride_
                          * NV12_PLANE_FACTOR / CHROMA_SUBSAMPLING;
        require_mpp(mpp_buffer_group_get_internal(&group_, MPP_BUFFER_TYPE_DRM),
                    "create DRM buffer group");
        require_mpp(mpp_buffer_get(group_, &input_buffer_, size),
                    "allocate encoder input");
        require_mpp(mpp_buffer_get(group_, &output_buffer_, size),
                    "allocate encoder output");
    }

    EncodedFrame encode(const std::vector<std::uint8_t> &nv12,
                        std::int64_t presentation_time,
                        bool is_last_frame)
    {
        if (is_finished_ || has_failed_)
        {
            throw std::logic_error("encoder already finished or failed");
        }
        const auto expected = static_cast<std::size_t>(config_.width)
                              * config_.height * NV12_PLANE_FACTOR
                              / CHROMA_SUBSAMPLING;
        if (nv12.size() != expected || nv12.empty())
        {
            throw std::invalid_argument(
                "NV12 input size does not match configured visible dimensions");
        }
        try
        {
            copy_input(nv12);
            FrameHandles handles;
            submit(handles, presentation_time, is_last_frame);
            auto encoded = receive(handles);
            if (encoded.presentation_time != presentation_time
                || encoded.bytes.empty()
                || (is_last_frame && !encoded.is_end_of_stream))
            {
                throw std::runtime_error(
                    "MPP output timestamp mismatch or empty access unit");
            }
            is_finished_ = is_last_frame;
            return encoded;
        }
        catch (...)
        {
            has_failed_ = true;
            throw;
        }
    }

  private:
    void report_cleanup(MPP_RET status) const
    {
        if (status != MPP_OK)
        {
            log_event(config_.task_id,
                      "mpp_cleanup_failed",
                      std::to_string(status),
                      true,
                      config_.device_id);
        }
    }

    void set(const char *key, RK_S32 value)
    {
        require_mpp(mpp_enc_cfg_set_s32(configuration_, key, value), key);
    }

    void configure()
    {
        set("prep:width", config_.width);
        set("prep:height", config_.height);
        set("prep:hor_stride", horizontal_stride_);
        set("prep:ver_stride", vertical_stride_);
        set("prep:format", MPP_FMT_YUV420SP);
        set("codec:type", MPP_VIDEO_CodingAVC);
        set("rc:mode", MPP_ENC_RC_MODE_CBR);
        set("rc:drop_mode", MPP_ENC_RC_DROP_FRM_DISABLED);
        set("rc:fps_in_flex", 0);
        set("rc:fps_in_num", config_.frame_rate);
        set("rc:fps_in_denom", 1);
        set("rc:fps_out_flex", 0);
        set("rc:fps_out_num", config_.frame_rate);
        set("rc:fps_out_denom", 1);
        set("rc:gop", config_.frame_rate);
        set("rc:bps_target", config_.bitrate);
        set("rc:bps_max",
            static_cast<std::uint64_t>(config_.bitrate) * CBR_UPPER_NUMERATOR
                / CBR_BOUND_DENOMINATOR);
        set("rc:bps_min",
            static_cast<std::uint64_t>(config_.bitrate) * CBR_LOWER_NUMERATOR
                / CBR_BOUND_DENOMINATOR);
        set("h264:profile", H264_HIGH_PROFILE);
        set("h264:level", H264_LEVEL_51);
        set("h264:cabac_en", 1);
        require_mpp(
            interface_->control(context_, MPP_ENC_SET_CFG, configuration_),
            "apply encoder config");
        MppEncHeaderMode mode = MPP_ENC_HEADER_MODE_EACH_IDR;
        require_mpp(
            interface_->control(context_, MPP_ENC_SET_HEADER_MODE, &mode),
            "repeat IDR headers");
    }

    void copy_rows(std::uint8_t *destination,
                   const std::uint8_t *source,
                   std::size_t rows)
    {
        for (std::size_t row = 0; row < rows; ++row)
        {
            std::memcpy(destination + row * horizontal_stride_,
                        source + row * config_.width,
                        config_.width);
        }
    }

    void copy_input(const std::vector<std::uint8_t> &nv12)
    {
        auto *pixels =
            static_cast<std::uint8_t *>(mpp_buffer_get_ptr(input_buffer_));
        if (pixels == nullptr)
        {
            throw std::runtime_error("MPP input buffer cannot be mapped");
        }
        const auto luma_size = horizontal_stride_ * vertical_stride_;
        require_mpp(mpp_buffer_sync_begin(input_buffer_),
                    "begin encoder buffer CPU access");
        std::memset(pixels, BLACK_LUMA, luma_size);
        std::memset(
            pixels + luma_size, NEUTRAL_CHROMA, luma_size / CHROMA_SUBSAMPLING);
        copy_rows(pixels, nv12.data(), config_.height);
        copy_rows(pixels + luma_size,
                  nv12.data()
                      + static_cast<std::size_t>(config_.width)
                            * config_.height,
                  config_.height / CHROMA_SUBSAMPLING);
        require_mpp(mpp_buffer_sync_end(input_buffer_),
                    "end encoder buffer CPU access");
    }

    void submit(FrameHandles &handles,
                std::int64_t presentation_time,
                bool is_last_frame)
    {
        require_mpp(mpp_frame_init(&handles.frame), "create input frame");
        mpp_frame_set_width(handles.frame, config_.width);
        mpp_frame_set_height(handles.frame, config_.height);
        mpp_frame_set_hor_stride(handles.frame, horizontal_stride_);
        mpp_frame_set_ver_stride(handles.frame, vertical_stride_);
        mpp_frame_set_fmt(handles.frame, MPP_FMT_YUV420SP);
        mpp_frame_set_pts(handles.frame, presentation_time);
        mpp_frame_set_eos(handles.frame, is_last_frame ? 1 : 0);
        mpp_frame_set_buffer(handles.frame, input_buffer_);
        require_mpp(
            mpp_packet_init_with_buffer(&handles.packet, output_buffer_),
            "create output packet");
        mpp_packet_set_length(handles.packet, 0);
        require_mpp(mpp_meta_set_packet(mpp_frame_get_meta(handles.frame),
                                        KEY_OUTPUT_PACKET,
                                        handles.packet),
                    "attach output buffer");
        require_mpp(interface_->encode_put_frame(context_, handles.frame),
                    "submit encoder frame");
        require_mpp(mpp_frame_deinit(&handles.frame),
                    "release submitted frame");
    }

    EncodedFrame receive(FrameHandles &handles)
    {
        EncodedFrame result;
        const auto deadline =
            std::chrono::steady_clock::now() + config_.timeout;
        bool is_complete = false;
        while (!is_complete)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                throw std::runtime_error("MPP access-unit assembly timed out");
            }
            require_mpp(
                interface_->encode_get_packet(context_, &handles.packet),
                "receive encoder output");
            if (handles.packet == nullptr)
            {
                throw std::runtime_error("MPP returned no output packet");
            }
            const auto length = mpp_packet_get_length(handles.packet);
            const auto *bytes = static_cast<const std::uint8_t *>(
                mpp_packet_get_pos(handles.packet));
            if (bytes == nullptr
                || length > mpp_buffer_get_size(output_buffer_))
            {
                throw std::runtime_error("invalid MPP output extent");
            }
            if (result.bytes.size()
                > mpp_buffer_get_size(output_buffer_) - length)
            {
                throw std::runtime_error(
                    "MPP access unit exceeds configured output memory bound");
            }
            result.bytes.insert(result.bytes.end(), bytes, bytes + length);
            result.presentation_time = mpp_packet_get_pts(handles.packet);
            result.is_end_of_stream = mpp_packet_get_eos(handles.packet) != 0;
            is_complete = mpp_packet_is_partition(handles.packet) == 0
                          || mpp_packet_is_eoi(handles.packet) != 0;
            require_mpp(mpp_packet_deinit(&handles.packet),
                        "release output packet");
        }
        return result;
    }

    MppEncoderConfig config_;
    std::size_t horizontal_stride_;
    std::size_t vertical_stride_;
    MppCtx context_ = nullptr;
    MppApi *interface_ = nullptr;
    MppEncCfg configuration_ = nullptr;
    MppBufferGroup group_ = nullptr;
    MppBuffer input_buffer_ = nullptr;
    MppBuffer output_buffer_ = nullptr;
    bool is_finished_ = false;
    bool has_failed_ = false;
};

MppEncoder::MppEncoder(const MppEncoderConfig &config)
{
    validate_config(config);
    implementation_ = std::make_unique<Implementation>(config);
    implementation_->initialize();
}
MppEncoder::~MppEncoder() = default;
EncodedFrame MppEncoder::encode(const std::vector<std::uint8_t> &nv12,
                                std::int64_t presentation_time,
                                bool is_last_frame)
{
    return implementation_->encode(nv12, presentation_time, is_last_frame);
}
} // namespace capture
