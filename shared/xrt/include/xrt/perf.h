#pragma once

// Cheap per-frame cost accounting. The runtime adds the time spent in its
// slow paths (file I/O, shader translation and compilation, texture uploads);
// the platform reads and clears the totals once per presented frame, so a
// hitch in the frame log can name its cause.

#include <atomic>
#include <cstdint>
#include <ctime>

namespace xrt::perf {

enum Cost { File, ShaderTranslate, ShaderCompile, Texture, kCostCount };

inline std::atomic<int64_t>& slot(Cost c) {
    static std::atomic<int64_t> s[kCostCount];
    return s[c];
}

inline std::atomic<int64_t>& counter(Cost c) {
    static std::atomic<int64_t> s[kCostCount];
    return s[c];
}

inline int64_t nowNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

struct Scope {
    Cost c;
    int64_t t0 = nowNs();
    explicit Scope(Cost cost) : c(cost) {}
    ~Scope() {
        slot(c).fetch_add(nowNs() - t0, std::memory_order_relaxed);
        counter(c).fetch_add(1, std::memory_order_relaxed);
    }
};

// Totals since the last call, in nanoseconds, plus call counts.
inline void take(int64_t (&ns)[kCostCount], int64_t (&calls)[kCostCount]) {
    for (int i = 0; i < kCostCount; ++i) {
        ns[i] = slot(Cost(i)).exchange(0, std::memory_order_relaxed);
        calls[i] = counter(Cost(i)).exchange(0, std::memory_order_relaxed);
    }
}

}
