// Linear-time check for the CIAO monitors (Day 6).
// Generates queries of 10^2 .. 10^6 characters and times runMonitorA / runMonitorB.
// Output: CSV  impl,size,chars,reps,total_ms,ms_per_call,chars_per_ms
// Also supports a fixed seed and a "benign literal" generator that keeps the
// monitored output syntactically valid (a long string literal value).
#include "monitor.hpp"
#include "tainted_string.hpp"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

using namespace ciao;

static TaintedString makeQuery(size_t targetLen, bool taintedPayload = true) {
    // SELECT * FROM t WHERE c='<payload>' AND a=1
    const std::string prefix = "SELECT * FROM t WHERE c='";
    const std::string suffix = "' AND a=1";
    size_t payloadLen =
        targetLen > prefix.size() + suffix.size() ? targetLen - prefix.size() - suffix.size() : 1;
    std::string payload;
    payload.reserve(payloadLen);
    const std::string unit = "abcdefghij"; // benign characters, no quote
    while (payload.size() < payloadLen)
        payload += unit;
    payload.resize(payloadLen);
    TaintedString out = TaintedString::trusted(prefix);
    out += taintedPayload ? TaintedString::untrusted(payload) : TaintedString::trusted(payload);
    out += TaintedString::trusted(suffix);
    return out;
}

int main() {
    std::vector<size_t> sizes = {100, 1000, 10000, 100000, 1000000};
    int repsDefault = 2000;
    std::cout << "impl,size,chars,reps,total_ms,ms_per_call,chars_per_ms\n";
    for (size_t sz : sizes) {
        TaintedString q = makeQuery(sz, true);
        int reps = repsDefault;
        if (sz >= 100000)
            reps = 50;
        if (sz >= 1000000)
            reps = 5;
        // warmup
        volatile bool sink = false;
        for (int i = 0; i < 5; ++i) {
            sink = runMonitorA(q).isCiao;
            sink = runMonitorB(q).isCiao;
        }
        (void)sink;
        // Implementation A
        {
            auto t0 = std::chrono::steady_clock::now();
            bool acc = false;
            for (int i = 0; i < reps; ++i)
                acc ^= runMonitorA(q).isCiao;
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (acc)
                std::cout << "";
            std::printf("A,%zu,%zu,%d,%.4f,%.6f,%.2f\n", sz, q.text.size(), reps, ms, ms / reps,
                        (double)q.text.size() * reps / ms);
        }
        // Implementation B
        {
            auto t0 = std::chrono::steady_clock::now();
            bool acc = false;
            for (int i = 0; i < reps; ++i)
                acc ^= runMonitorB(q).isCiao;
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (acc)
                std::cout << "";
            std::printf("B,%zu,%zu,%d,%.4f,%.6f,%.2f\n", sz, q.text.size(), reps, ms, ms / reps,
                        (double)q.text.size() * reps / ms);
        }
    }
    return 0;
}
