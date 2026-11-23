#include "storage_manager/task_storage.h"
#include "common/runtime_constants.h"
#include "common/runtime_log.h"
#include <cerrno>
#include <fcntl.h>
#include <iomanip>
#include <openssl/evp.h>
#include <sstream>
#include <system_error>
#include <unistd.h>
#include <sys/stat.h>

namespace capture
{
namespace
{
constexpr mode_t TASK_DIRECTORY_MODE = 0700;
constexpr mode_t TASK_FILE_MODE = 0600;
constexpr int INVALID_DESCRIPTOR = -1;
constexpr int SYSTEM_CALL_FAILURE = -1;
constexpr int CRYPTO_SUCCESS = 1;
constexpr const char *TEMP_METADATA_SUFFIX = ".tmp";

void require_system_call(int result, const char *operation)
{
    if (result == SYSTEM_CALL_FAILURE)
    {
        throw std::system_error(errno, std::generic_category(), operation);
    }
}

class FileDescriptor
{
  public:
    explicit FileDescriptor(std::string task_id) : task_id_(std::move(task_id))
    {
    }
    ~FileDescriptor()
    {
        if (descriptor_ != INVALID_DESCRIPTOR && ::close(descriptor_) != 0)
        {
            log_event(task_id_,
                      "descriptor_close_failed",
                      std::to_string(errno),
                      true);
        }
    }
    FileDescriptor(const FileDescriptor &) = delete;
    FileDescriptor &operator=(const FileDescriptor &) = delete;
    int get() const
    {
        return descriptor_;
    }
    void reset(int descriptor)
    {
        if (descriptor_ != INVALID_DESCRIPTOR)
        {
            throw std::logic_error("descriptor already assigned");
        }
        require_system_call(descriptor, "open task file");
        descriptor_ = descriptor;
    }
    void sync_and_close()
    {
        require_system_call(::fsync(descriptor_), "fsync task file");
        const int descriptor = descriptor_;
        descriptor_ = INVALID_DESCRIPTOR;
        require_system_call(::close(descriptor), "close task file");
    }

  private:
    int descriptor_ = INVALID_DESCRIPTOR;
    std::string task_id_;
};

class Sha256
{
  public:
    Sha256() : context_(EVP_MD_CTX_new(), EVP_MD_CTX_free)
    {
        if (!context_
            || EVP_DigestInit_ex(context_.get(), EVP_sha256(), nullptr)
                   != CRYPTO_SUCCESS)
        {
            throw std::runtime_error("initialize SHA-256 failed");
        }
    }
    void update(const std::string &bytes)
    {
        if (EVP_DigestUpdate(context_.get(), bytes.data(), bytes.size())
            != CRYPTO_SUCCESS)
        {
            throw std::runtime_error("update SHA-256 failed");
        }
    }
    std::string finish()
    {
        unsigned char digest[EVP_MAX_MD_SIZE]{};
        unsigned int digest_length = 0;
        if (EVP_DigestFinal_ex(context_.get(), digest, &digest_length)
            != CRYPTO_SUCCESS)
        {
            throw std::runtime_error("finalize SHA-256 failed");
        }
        std::ostringstream output;
        for (unsigned int index = 0; index < digest_length; ++index)
        {
            output << std::hex << std::setw(SHA256_HEX_WIDTH)
                   << std::setfill('0')
                   << static_cast<unsigned int>(digest[index]);
        }
        return output.str();
    }

  private:
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context_;
};

void write_all(int descriptor, const std::string &bytes)
{
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const auto written =
            ::write(descriptor, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR)
        {
            continue;
        }
        if (written <= 0)
        {
            const int error_code = written == 0 ? EIO : errno;
            throw std::system_error(
                error_code, std::generic_category(), "write task data");
        }
        offset += static_cast<std::size_t>(written);
    }
}

std::string serialize_record(const FrameRecord &record)
{
    const auto &timestamp = record.timestamp;
    std::ostringstream output;
    output << "{\"stream_id\":" << record.stream_id
           << ",\"sequence\":" << timestamp.sequence
           << ",\"raw_ticks\":" << timestamp.raw_ticks
           << ",\"tick_hz\":" << timestamp.tick_hz
           << ",\"source_id\":" << timestamp.source_id
           << ",\"epoch\":" << timestamp.epoch
           << ",\"clock_domain\":\"host_monotonic\",\"flags\":"
           << timestamp.flags
           << ",\"exposure_semantics\":\"not_applicable\"}\n";
    return output.str();
}
} // namespace

class TaskStorage::Implementation
{
  public:
    Implementation(const std::filesystem::path &root,
                   const std::string &task_id)
        : task_id_(task_id), directory_(task_id), records_(task_id)
    {
        if (!root.is_absolute() || !TaskStorage::is_valid_task_id(task_id))
        {
            throw std::invalid_argument(
                "absolute root and safe task_id required");
        }
        std::filesystem::create_directories(root);
        FileDescriptor root_directory(task_id_);
        root_directory.reset(::open(
            root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        require_system_call(::mkdirat(root_directory.get(),
                                      task_id.c_str(),
                                      TASK_DIRECTORY_MODE),
                            "create exclusive task directory");
        directory_.reset(
            ::openat(root_directory.get(),
                     task_id.c_str(),
                     O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        require_system_call(::fsync(root_directory.get()), "sync task root");
        records_.reset(open_new(FRAME_RECORD_FILE));
    }

    int open_new(const char *name) const
    {
        return ::openat(directory_.get(),
                        name,
                        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                        TASK_FILE_MODE);
    }

    void append(const FrameRecord &record)
    {
        if (is_finalized_)
        {
            throw std::logic_error("cannot append to a finalized task");
        }
        const auto bytes = serialize_record(record);
        write_all(records_.get(), bytes);
        digest_.update(bytes);
        byte_count_ += bytes.size();
    }

    void publish(const char *destination, const std::string &bytes)
    {
        const std::string temporary =
            std::string(destination) + TEMP_METADATA_SUFFIX;
        FileDescriptor output(task_id_);
        output.reset(open_new(temporary.c_str()));
        write_all(output.get(), bytes);
        output.sync_and_close();
        require_system_call(::renameat(directory_.get(),
                                       temporary.c_str(),
                                       directory_.get(),
                                       destination),
                            "publish task metadata");
        require_system_call(::fsync(directory_.get()), "sync task directory");
    }

    std::string manifest(const TaskSummary &summary,
                         const std::string &digest) const
    {
        std::ostringstream output;
        output << "{\"format\":" << quote_json(SIMULATION_FORMAT)
               << ",\"task_id\":" << quote_json(summary.task_id)
               << ",\"device_id\":\"host-simulator\",\"is_simulated\":true"
               << ",\"outcome\":"
               << quote_json(summary.is_successful ? "completed" : "failed")
               << ",\"reason\":" << quote_json(summary.reason)
               << ",\"requested_frames_per_stream\":"
               << summary.requested_frames
               << ",\"frame_rate\":" << summary.frame_rate
               << ",\"clocks\":[{\"source_id\":" << HOST_MONOTONIC_SOURCE_ID
               << ",\"domain\":\"host_monotonic\",\"tick_hz\":"
               << NANOSECONDS_PER_SECOND << "}],\"stream_counts\":[";
        bool is_first = true;
        for (const auto count : summary.stream_counts)
        {
            if (!is_first)
            {
                output << ',';
            }
            output << count;
            is_first = false;
        }
        output << "],\"queue_peak\":" << summary.queue.peak_count
               << ",\"queue_timeouts\":" << summary.queue.timeout_count
               << ",\"files\":[{\"path\":" << quote_json(FRAME_RECORD_FILE)
               << ",\"size_bytes\":" << byte_count_
               << ",\"sha256\":" << quote_json(digest) << "}]}\n";
        return output.str();
    }

    void finalize(const TaskSummary &summary)
    {
        if (is_finalized_)
        {
            throw std::logic_error("task already finalized");
        }
        records_.sync_and_close();
        const auto manifest_bytes = manifest(summary, digest_.finish());
        publish(MANIFEST_FILE, manifest_bytes);
        if (summary.is_successful)
        {
            Sha256 manifest_digest;
            manifest_digest.update(manifest_bytes);
            try
            {
                publish(SIMULATION_COMPLETE_FILE,
                        manifest_digest.finish() + "\n");
            }
            catch (...)
            {
                invalidate_marker();
                throw;
            }
        }
        is_finalized_ = true;
    }

  private:
    void invalidate_marker()
    {
        if (::unlinkat(directory_.get(), SIMULATION_COMPLETE_FILE, 0) != 0
            && errno != ENOENT)
        {
            log_event(
                task_id_, "marker_cleanup_failed", std::to_string(errno), true);
        }
        if (::fsync(directory_.get()) != 0)
        {
            log_event(task_id_,
                      "marker_cleanup_sync_failed",
                      std::to_string(errno),
                      true);
        }
    }
    std::string task_id_;
    FileDescriptor directory_;
    FileDescriptor records_;
    Sha256 digest_;
    std::uint64_t byte_count_ = 0;
    bool is_finalized_ = false;
};

TaskStorage::TaskStorage(const std::filesystem::path &root,
                         const std::string &task_id)
    : implementation_(std::make_unique<Implementation>(root, task_id))
{
}
TaskStorage::~TaskStorage() = default;
void TaskStorage::append(const FrameRecord &record)
{
    implementation_->append(record);
}
void TaskStorage::finalize(const TaskSummary &summary)
{
    implementation_->finalize(summary);
}

bool TaskStorage::is_valid_task_id(const std::string &task_id)
{
    if (task_id.empty() || task_id.size() > MAX_TASK_IDENTIFIER_LENGTH
        || task_id.front() == '.')
    {
        return false;
    }
    for (const unsigned char character : task_id)
    {
        const bool is_alphanumeric = (character >= 'a' && character <= 'z')
                                     || (character >= 'A' && character <= 'Z')
                                     || (character >= '0' && character <= '9');
        if (!is_alphanumeric && character != '_' && character != '-'
            && character != '.')
        {
            return false;
        }
    }
    return true;
}
} // namespace capture
