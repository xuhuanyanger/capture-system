#include "common/bounded_queue.h"
#include "common/named_executor.h"
#include "common/runtime_log.h"
#include <iostream>
#include <stdexcept>

namespace
{
constexpr std::chrono::milliseconds TEST_WAIT{500};
constexpr std::chrono::milliseconds SATURATION_WAIT{5};
constexpr std::size_t SINGLE_SLOT = 1;
constexpr int FIRST_VALUE = 42;
constexpr int SECOND_VALUE = 43;

void require(bool is_satisfied, const char *description)
{
    if (!is_satisfied)
    {
        throw std::runtime_error(description);
    }
}

void test_fifo_close_and_timeout()
{
    capture::BoundedQueue<int> queue(SINGLE_SLOT);
    require(queue.push_for(FIRST_VALUE, TEST_WAIT)
                == capture::QueueResult::Success,
            "push accepted");
    require(queue.push_for(SECOND_VALUE, SATURATION_WAIT)
                == capture::QueueResult::Timeout,
            "full queue reports timeout");
    queue.close();
    queue.close();
    int value = 0;
    require(queue.pop_for(value, TEST_WAIT) == capture::QueueResult::Success
                && value == FIRST_VALUE,
            "closed queue drains original record");
    require(queue.pop_for(value, TEST_WAIT) == capture::QueueResult::Closed,
            "drained queue closed");
    require(queue.push_for(value, TEST_WAIT) == capture::QueueResult::Closed,
            "closed rejects push");
    require(queue.metrics().timeout_count == SINGLE_SLOT, "timeout counted");
    require(queue.metrics().peak_count == SINGLE_SLOT, "peak bounded");
}

void test_close_wakes_consumer()
{
    capture::BoundedQueue<int> queue(SINGLE_SLOT);
    capture::NamedExecutor executor(
        {"test-consumer", SINGLE_SLOT, SINGLE_SLOT, TEST_WAIT, "unit-test"});
    std::promise<void> started;
    auto has_started = started.get_future();
    auto completion = executor.submit(
        [&]
        {
            int value = 0;
            started.set_value();
            require(queue.pop_for(value, TEST_WAIT)
                        == capture::QueueResult::Closed,
                    "close wakes consumer");
        });
    has_started.get();
    queue.close();
    completion.get();
    executor.shutdown();
    executor.shutdown();
}

void test_executor_saturation_and_exceptions()
{
    capture::NamedExecutor executor({"test-executor",
                                     SINGLE_SLOT,
                                     SINGLE_SLOT,
                                     SATURATION_WAIT,
                                     "unit-test"});
    std::promise<void> started;
    std::promise<void> release;
    auto has_started = started.get_future();
    auto can_finish = release.get_future();
    auto first = executor.submit(
        [&]
        {
            started.set_value();
            can_finish.get();
        });
    has_started.get();
    auto second = executor.submit(
        []
        {
            throw std::runtime_error("expected test failure");
        });
    bool has_rejected_overflow = false;
    try
    {
        executor.submit(
            []
            {
                throw std::logic_error("overflow job must never run");
            });
    }
    catch (const std::runtime_error &)
    {
        has_rejected_overflow = true;
    }
    release.set_value();
    first.get();
    bool has_forwarded_failure = false;
    try
    {
        second.get();
    }
    catch (const std::runtime_error &)
    {
        has_forwarded_failure = true;
    }
    executor
        .submit(
            []
            { /* Deliberate no-op verifies worker survives a failed callback. */
            })
        .get();
    executor.shutdown();
    require(has_rejected_overflow,
            "executor rejects overflowing jobs explicitly");
    require(has_forwarded_failure, "callback exceptions reach owner");
}

void test_json_escaping()
{
    require(capture::quote_json("a\"\n\\") == "\"a\\\"\\n\\\\\"",
            "JSON escapes control characters");
}
} // namespace

int main()
{
    try
    {
        test_fifo_close_and_timeout();
        test_close_wakes_consumer();
        test_executor_saturation_and_exceptions();
        test_json_escaping();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "runtime_primitives_test: " << error.what() << '\n';
        return 1;
    }
}
