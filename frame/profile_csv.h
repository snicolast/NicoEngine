// One optional CSV per stage. The game module builds scenes and
// the host records images. They can run on different threads and clocks.
#pragma once
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>

namespace nico::profile {

inline uint64_t now() {
    using namespace std::chrono;
    return uint64_t(duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count());
}

class Csv {
    FILE* file_ = nullptr;
public:
    Csv(const char* suffix, const char* header) {
        const char* prefix = std::getenv("NICO_R3D_PROFILE");
        if (!prefix || !*prefix) return;
        const std::string path = std::string(prefix) + suffix;
        file_ = std::fopen(path.c_str(), "wb");
        if (file_) std::fprintf(file_, "%s\n", header);
        else std::fprintf(stderr, "Real3D profiling: cannot open %s\n", path.c_str());
    }
    Csv(const Csv&) = delete;
    Csv& operator=(const Csv&) = delete;
    ~Csv() { if (file_) std::fclose(file_); }
    explicit operator bool() const { return file_ != nullptr; }

    // One write per row, with integers independent of the host's locale.
    template<class... Values>
    void row(Values... values) {
        char buf[21 * sizeof...(values)];
        char* p = buf;
        for (uint64_t v : {uint64_t(values)...}) {
            p = std::to_chars(p, p + 20, v).ptr;
            *p++ = ',';
        }
        p[-1] = '\n';
        // Some game hosts finish with ExitProcess, bypassing C++ teardown.
        std::fwrite(buf, 1, size_t(p - buf), file_);
        std::fflush(file_);
    }
};

} // namespace nico::profile
