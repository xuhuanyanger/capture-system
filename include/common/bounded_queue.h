#ifndef CAPTURE_COMMON_BOUNDED_QUEUE_H
#define CAPTURE_COMMON_BOUNDED_QUEUE_H

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace capture
{
enum class QueueResult
{
    Success,
    Timeout,
    Closed
};

struct QueueMetrics
{
    std::size_t pending_count =
        0; // Records currently waiting; not in-flight work.
    std::size_t peak_count = 0; // Maximum queued records since creation.
    std::size_t timeout_count =
        0; // Producer enqueue timeouts; consumer polling excluded.
};

// Blocking, bounded FIFO: close rejects producers and lets consumers drain.
// Timeout reports failure explicitly; callers retain retryable input before
// passing by value.
template <typename Value> class BoundedQueue
{
  public:
    explicit BoundedQueue(std::size_t capacity) : capacity_(capacity)
    {
        if (capacity == 0)
        {
            throw std::invalid_argument("queue capacity must be positive");
        }
    }

    QueueResult push_for(Value value, std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        const bool can_push = changed_.wait_for(
            lock,
            timeout,
            [this]
            {
                return is_closed_ || values_.size() < capacity_;
            });
        if (!can_push)
        {
            ++timeout_count_;
            return QueueResult::Timeout;
        }
        if (is_closed_)
        {
            return QueueResult::Closed;
        }
        values_.push_back(std::move(value));
        peak_count_ = std::max(peak_count_, values_.size());
        changed_.notify_all();
        return QueueResult::Success;
    }

    QueueResult pop_for(Value &value, std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        const bool can_pop =
            changed_.wait_for(lock,
                              timeout,
                              [this]
                              {
                                  return is_closed_ || !values_.empty();
                              });
        if (!can_pop)
        {
            return QueueResult::Timeout;
        }
        if (values_.empty())
        {
            return QueueResult::Closed;
        }
        value = std::move(values_.front());
        values_.pop_front();
        changed_.notify_all();
        return QueueResult::Success;
    }

    // Wakes both producers and consumers; safe to call repeatedly.
    void close()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        is_closed_ = true;
        changed_.notify_all();
    }

    QueueMetrics metrics() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return {values_.size(), peak_count_, timeout_count_};
    }

  private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Value> values_;
    bool is_closed_ = false;
    std::size_t peak_count_ = 0;
    std::size_t timeout_count_ = 0;
};
} // namespace capture

#endif
