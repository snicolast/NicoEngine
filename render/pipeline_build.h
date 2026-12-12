// The renderer's start-up batch. Only the caller touches the window, and
// every builder is finished before the shader modules can be released.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <future>
#include <system_error>
#include <thread>

namespace nico {

template<class Build, class Progress>
unsigned build_pipelines(size_t count, unsigned limit, Build build, Progress progress) {
    using namespace std::chrono;
    constexpr auto interval = milliseconds(100);
    constexpr unsigned max_threads = 4;
    const unsigned threads = std::min({max_threads, limit ? limit : max_threads, std::thread::hardware_concurrency()});
    if (threads > 1 && count > 1) {
        std::atomic<size_t> next{0}, done{0};
        auto work = [&] {
            for (;;) {
                size_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= count) break;
                build(i);
                done.fetch_add(1, std::memory_order_relaxed);
            }
        };
        std::future<void> workers[max_threads];
        unsigned started = 0;
        try {
            for (; started < threads && started < count; ++started)
                workers[started] = std::async(std::launch::async, work);
        } catch (const std::system_error&) {
            // Fewer threads available: those already running drain the same list.
        }
        if (started) {
            for (unsigned i = 0; i < started; ++i) {
                while (workers[i].wait_for(interval) == std::future_status::timeout)
                    progress(done.load(std::memory_order_relaxed));
                workers[i].get();
            }
            return started;
        }
    }
    auto last = steady_clock::now();
    for (size_t i = 0; i < count; ++i) {
        build(i);
        if (steady_clock::now() - last >= interval) {
            progress(i + 1);
            last = steady_clock::now();
        }
    }
    return 1;
}

}  // namespace nico
