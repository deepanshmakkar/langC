// Day 6 property tests:
//  P1. Random benign literals must always pass (SAFE) under both monitors.
//  P2. Random inputs containing an unescaped quote that breaks out of a literal
//      must always be flagged (CIAO) under both monitors.
#include "monitor.hpp"
#include "tainted_string.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>

using namespace ciao;

static int failures = 0;
static int cases = 0;

int main() {
    std::mt19937 rng(12345); // fixed seed for reproducibility
    const std::string charset = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 "
                                "_.,;:!?@#$%^&*()[]{}|\\/<>~`\"";
    auto randomBody = [&](size_t maxLen) {
        size_t len = 1 + (rng() % maxLen);
        std::string s;
        for (size_t i = 0; i < len; ++i)
            s += charset[rng() % charset.size()];
        return s;
    };
    auto escapeQuotes = [](const std::string& s) {
        std::string r;
        for (char c : s) {
            if (c == '\'')
                r += "''";
            else
                r += c;
        }
        return r;
    };

    // P1: random benign literals always pass.
    int p1 = 0;
    for (int k = 0; k < 500; ++k) {
        std::string body = randomBody(60);
        std::string escaped = escapeQuotes(body);
        TaintedString out = TaintedString::trusted("SELECT * FROM t WHERE c='") +
                            TaintedString::untrusted(escaped) + TaintedString::trusted("'");
        auto ra = runMonitorA(out);
        auto rb = runMonitorB(out);
        ++cases;
        ++p1;
        if (ra.isCiao || rb.isCiao) {
            ++failures;
            std::cout << "FAIL P1: body=\"" << body << "\" escaped=\"" << escaped
                      << "\" A=" << ra.verdict << " B=" << rb.verdict << "\n";
        }
    }
    std::cout << "P1 benign literals: " << p1 << " cases, "
              << (failures == 0 ? "all SAFE" : "FAILURES") << "\n";

    // P2: random input whose first char is a quote (breaking out of the literal),
    // followed by a non-empty non-quote tail, must always be flagged.
    int p2 = 0;
    int before = failures;
    for (int k = 0; k < 500; ++k) {
        std::string tail;
        const std::string tailChars = "abcdefghijklmnopqrstuvwxyz0123456789 ()*+-=<>,;";
        size_t len = 1 + (rng() % 20);
        for (size_t i = 0; i < len; ++i)
            tail += tailChars[rng() % tailChars.size()];
        std::string injected = "'" + tail;
        TaintedString out = TaintedString::trusted("SELECT * FROM t WHERE c='") +
                            TaintedString::untrusted(injected) + TaintedString::trusted("'");
        auto ra = runMonitorA(out);
        auto rb = runMonitorB(out);
        ++cases;
        ++p2;
        if (!ra.isCiao || !rb.isCiao) {
            ++failures;
            std::cout << "FAIL P2: injected=\"" << injected << "\" A=" << ra.verdict
                      << " B=" << rb.verdict << "\n";
        }
    }
    std::cout << "P2 unescaped quote breakouts: " << p2 << " cases, "
              << (failures == before ? "all CIAO" : "FAILURES") << "\n";

    // P3: benign numeric literals always pass.
    int before3 = failures;
    int p3 = 0;
    for (int k = 0; k < 500; ++k) {
        std::string num = std::to_string(rng() % 1000000);
        TaintedString out =
            TaintedString::trusted("SELECT * FROM t WHERE a=") + TaintedString::untrusted(num);
        auto ra = runMonitorA(out);
        auto rb = runMonitorB(out);
        ++cases;
        ++p3;
        if (ra.isCiao || rb.isCiao) {
            ++failures;
            std::cout << "FAIL P3: num=\"" << num << "\" A=" << ra.verdict << " B=" << rb.verdict
                      << "\n";
        }
    }
    std::cout << "P3 benign integers: " << p3 << " cases, "
              << (failures == before3 ? "all SAFE" : "FAILURES") << "\n";

    std::cout << "total_cases=" << cases << " failures=" << failures << "\n";
    return failures == 0 ? 0 : 1;
}
