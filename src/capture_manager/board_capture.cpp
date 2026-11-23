#include "capture_manager/board_capture.h"
#include "camera_manager/v4l2_camera.h"
#include "common/named_executor.h"
#include "common/runtime_constants.h"
#include "common/runtime_log.h"
#include "storage_manager/task_storage.h"
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <limits>
#include <set>
#include <sstream>
#include <system_error>

namespace capture
{
namespace
{
constexpr mode_t OUTPUT_FILE_MODE = 0600;
constexpr const char *BOARD_DEVICE_ID = "rk3576";
constexpr const char *VIDEO_MANIFEST = "video-manifest.json";
constexpr const char *VIDEO_FORMAT = "capture-video-bringup/v1";

class ExclusiveOutput
{
  public:
    ExclusiveOutput(const std::filesystem::path &path,
                    std::string task_id,
                    std::string device_id)
        : task_id_(std::move(task_id)), device_id_(std::move(device_id))
    {
        descriptor_ =
            ::open(path.c_str(),
                   O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                   OUTPUT_FILE_MODE);
        if (descriptor_ < 0)
        {
            throw std::system_error(errno,
                                    std::generic_category(),
                                    "create exclusive video output");
        }
    }
    ~ExclusiveOutput()
    {
        if (descriptor_ >= 0 && ::close(descriptor_) != 0)
        {
            log_event(task_id_,
                      "output_close_failed",
                      std::to_string(errno),
                      true,
                      device_id_);
        }
    }
    ExclusiveOutput(const ExclusiveOutput &) = delete;
    ExclusiveOutput &operator=(const ExclusiveOutput &) = delete;
    void write(const void *data, std::size_t size)
    {
        const auto *bytes = static_cast<const char *>(data);
        std::size_t offset = 0;
        while (offset < size)
        {
            const auto written =
                ::write(descriptor_, bytes + offset, size - offset);
            if (written < 0 && errno == EINTR)
            {
                continue;
            }
            if (written <= 0)
            {
                throw std::system_error(written == 0 ? EIO : errno,
                                        std::generic_category(),
                                        "write video output");
            }
            offset += static_cast<std::size_t>(written);
        }
    }
    void write(const std::string &bytes)
    {
        write(bytes.data(), bytes.size());
    }
    void synchronize()
    {
        if (::fsync(descriptor_) != 0)
        {
            throw std::system_error(
                errno, std::generic_category(), "sync video output");
        }
        const auto descriptor = descriptor_;
        descriptor_ = -1;
        if (::close(descriptor) != 0)
        {
            throw std::system_error(errno,
                                    std::generic_category(),
                                    "close synchronized video output");
        }
    }

  private:
    int descriptor_ = -1;
    std::string task_id_;
    std::string device_id_;
};

struct StreamResult
{
    std::uint64_t frame_count = 0;
    std::uint64_t byte_count = 0;
};
struct StopOnExit
{
    std::atomic<bool> &is_stopping;
    ~StopOnExit()
    {
        is_stopping.store(true);
    }
};

void validate(const BoardCaptureConfig &config)
{
    MppEncoder::validate_config(config.encoder);
    if (!config.output_root.is_absolute()
        || !TaskStorage::is_valid_task_id(config.task_id)
        || config.cameras.empty() || config.cameras.size() > MAX_STREAM_COUNT
        || config.frame_count == 0 || config.frame_count > MAX_FRAME_COUNT)
    {
        throw std::invalid_argument(
            "invalid video task root, id, cameras or frame count");
    }
    std::set<std::string> devices;
    for (const auto &camera : config.cameras)
    {
        if (!std::filesystem::path(camera).is_absolute()
            || !devices.insert(std::filesystem::canonical(camera).string())
                    .second
            || !std::filesystem::is_character_file(camera))
        {
            throw std::invalid_argument(
                "camera nodes must be absolute and distinct");
        }
    }
}

std::string index_record(const CapturedNv12Frame &frame,
                         std::uint64_t offset,
                         std::size_t length)
{
    std::ostringstream output;
    output << "{\"sequence\":" << frame.sequence
           << ",\"v4l2_timestamp_ns\":" << frame.timestamp_ns
           << ",\"v4l2_flags\":" << frame.timestamp_flags
           << ",\"dequeue_monotonic_ns\":" << frame.dequeue_monotonic_ns
           << ",\"byte_offset\":" << offset << ",\"byte_length\":" << length
           << "}\n";
    return output.str();
}

void record_stream(const BoardCaptureConfig &config,
                   std::size_t stream_index,
                   const std::filesystem::path &task_path,
                   std::atomic<bool> &is_stopping,
                   StreamResult &result)
{
    const auto &device = config.cameras[stream_index];
    const auto stem = "camera" + std::to_string(stream_index + 1);
    ExclusiveOutput video(task_path / (stem + ".h264"), config.task_id, device);
    ExclusiveOutput index(
        task_path / (stem + ".jsonl"), config.task_id, device);
    auto encoder_config = config.encoder;
    encoder_config.task_id = config.task_id;
    encoder_config.device_id = device;
    MppEncoder encoder(encoder_config);
    V4l2Camera camera({device,
                       config.encoder.width,
                       config.encoder.height,
                       config.encoder.frame_rate,
                       config.encoder.timeout,
                       config.is_frame_rate_preconfigured});
    CapturedNv12Frame frame;
    std::uint32_t expected_sequence = 0;
    while (result.frame_count < config.frame_count
           && camera.read(frame, is_stopping))
    {
        if (result.frame_count != 0 && frame.sequence != expected_sequence)
        {
            throw std::runtime_error("camera sequence discontinuity: expected="
                                     + std::to_string(expected_sequence)
                                     + " actual="
                                     + std::to_string(frame.sequence));
        }
        if (frame.timestamp_ns > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()))
        {
            throw std::runtime_error(
                "camera timestamp exceeds MPP signed PTS range");
        }
        const bool is_last_frame = result.frame_count + 1 == config.frame_count;
        const auto packet =
            encoder.encode(frame.pixels,
                           static_cast<std::int64_t>(frame.timestamp_ns),
                           is_last_frame);
        video.write(packet.bytes.data(), packet.bytes.size());
        index.write(
            index_record(frame, result.byte_count, packet.bytes.size()));
        result.byte_count += packet.bytes.size();
        ++result.frame_count;
        expected_sequence =
            frame.sequence
            + 1; // Intentional uint32 wrap follows the kernel counter.
    }
    video.synchronize();
    index.synchronize();
    log_event(config.task_id,
              "video_stream_stopped",
              "frames=" + std::to_string(result.frame_count),
              false,
              device);
}

std::string manifest(const BoardCaptureConfig &config,
                     const std::vector<StreamResult> &results,
                     const std::vector<std::string> &failures,
                     bool is_successful)
{
    std::ostringstream output;
    output << "{\"format\":" << quote_json(VIDEO_FORMAT)
           << ",\"task_id\":" << quote_json(config.task_id)
           << ",\"is_simulated\":false,\"is_production_complete\":false,\"is_"
              "sync_verified\":false"
           << ",\"has_audio\":false,\"has_imu\":false,\"is_video_successful\":"
           << (is_successful ? "true" : "false")
           << ",\"width\":" << config.encoder.width
           << ",\"height\":" << config.encoder.height
           << ",\"frame_rate\":" << config.encoder.frame_rate
           << ",\"bitrate\":" << config.encoder.bitrate << ",\"streams\":[";
    for (std::size_t stream_index = 0; stream_index < config.cameras.size();
         ++stream_index)
    {
        if (stream_index != 0)
        {
            output << ',';
        }
        output << "{\"device\":" << quote_json(config.cameras[stream_index])
               << ",\"frames\":" << results[stream_index].frame_count
               << ",\"size_bytes\":" << results[stream_index].byte_count << '}';
    }
    output << "],\"errors\":[";
    bool is_first = true;
    for (const auto &failure : failures)
    {
        if (!is_first)
        {
            output << ',';
        }
        output << quote_json(failure);
        is_first = false;
    }
    output << "]}\n";
    return output.str();
}
} // namespace

bool capture_board_video(const BoardCaptureConfig &config,
                         std::atomic<bool> &is_stopping)
{
    validate(config);
    const auto task_path = config.output_root / config.task_id;
    std::filesystem::create_directories(config.output_root);
    if (!std::filesystem::create_directory(task_path))
    {
        throw std::runtime_error("video task directory already exists");
    }
    std::filesystem::permissions(task_path, std::filesystem::perms::owner_all);
    NamedExecutor executor({"board-video",
                            config.cameras.size(),
                            config.cameras.size(),
                            DEFAULT_QUEUE_TIMEOUT,
                            config.task_id,
                            BOARD_DEVICE_ID});
    StopOnExit stop_guard{is_stopping}; // Stops workers before executor joins
                                        // during stack unwinding.
    std::vector<StreamResult> results(config.cameras.size());
    std::vector<std::future<void>> completions;
    completions.reserve(config.cameras.size());
    for (std::size_t stream_index = 0; stream_index < config.cameras.size();
         ++stream_index)
    {
        completions.push_back(executor.submit(
            [&, stream_index]
            {
                try
                {
                    record_stream(config,
                                  stream_index,
                                  task_path,
                                  is_stopping,
                                  results[stream_index]);
                }
                catch (const std::exception &error)
                {
                    is_stopping.store(true);
                    log_event(config.task_id,
                              "camera_stream_failed",
                              error.what(),
                              true,
                              config.cameras[stream_index]);
                    throw;
                }
            }));
    }
    std::vector<std::string> failures;
    for (auto &completion : completions)
    {
        try
        {
            completion.get();
        }
        catch (const std::exception &error)
        {
            failures.emplace_back(error.what());
            log_event(config.task_id,
                      "video_capture_failed",
                      error.what(),
                      true,
                      BOARD_DEVICE_ID);
        }
    }
    executor.shutdown();
    bool is_successful = failures.empty() && !is_stopping.load();
    for (const auto &result : results)
    {
        is_successful =
            is_successful && result.frame_count == config.frame_count;
    }
    ExclusiveOutput report(
        task_path / VIDEO_MANIFEST, config.task_id, BOARD_DEVICE_ID);
    report.write(manifest(config, results, failures, is_successful));
    report.synchronize();
    return is_successful;
}
} // namespace capture
