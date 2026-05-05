#pragma once

#include <chrono>
#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <iomanip>

// ─── High-resolution scoped timer ───────────────────────────────────────────

class Timer {
public:
    void start() noexcept {
        t0_ = std::chrono::high_resolution_clock::now();
    }

    // Returns elapsed time in seconds.
    double elapsedSeconds() const noexcept {
        auto t1 = std::chrono::high_resolution_clock::now();
        return std::chrono::duration<double>(t1 - t0_).count();
    }

    long long elapsedNs() const noexcept {
        auto t1 = std::chrono::high_resolution_clock::now();
        return std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0_).count();
    }

private:
    std::chrono::high_resolution_clock::time_point t0_;
};

// ─── Single benchmark result ─────────────────────────────────────────────────

struct BenchResult {
    std::string label;
    int         orderCount;
    double      totalSeconds;
    double      throughput;   // ops / second
    double      latencyNsAvg; // ns per op
};

// ─── Benchmark runner ─────────────────────────────────────────────────────────

// Runs 'fn' and records timing. 'fn' should perform exactly 'orderCount'
// operations so that throughput is computed correctly.
inline BenchResult runBenchmark(const std::string& label,
                                int                orderCount,
                                std::function<void()> fn) {
    Timer t;
    t.start();
    fn();
    double elapsed = t.elapsedSeconds();

    BenchResult r;
    r.label        = label;
    r.orderCount   = orderCount;
    r.totalSeconds = elapsed;
    r.throughput   = (elapsed > 0) ? (orderCount / elapsed) : 0;
    r.latencyNsAvg = (orderCount > 0) ? (elapsed * 1e9 / orderCount) : 0;
    return r;
}

// Pretty-print a result table row.
inline void printResult(const BenchResult& r) {
    std::cout << std::left  << std::setw(32) << r.label
              << std::right << std::setw(10) << r.orderCount
              << std::setw(14) << std::fixed << std::setprecision(6) << r.totalSeconds << " s"
              << std::setw(18) << std::fixed << std::setprecision(0) << r.throughput   << " ops/s"
              << std::setw(12) << std::fixed << std::setprecision(2) << r.latencyNsAvg << " ns/op"
              << '\n';
}

// Print a horizontal separator.
inline void printSeparator() {
    std::cout << std::string(88, '-') << '\n';
}
