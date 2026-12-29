#pragma once
// CIAO monitors following Ray & Ligatti (POPL 2012), Sections 3-5.
// Implementation A: single pass over tokens, per-token noncode check.
// Implementation B: full parse tree, tainted leaves checked against value grammar.
#include "lexer.hpp"
#include "parser.hpp"
#include "tainted_string.hpp"
#include <string>
#include <vector>

namespace ciao {

struct Finding {
    std::string reason;
    std::string token;
    size_t begin = 0;      // char offset in output where the offending tainted span starts
    size_t end = 0;        // one past
    size_t tokenBegin = 0; // char offset of the token
    size_t tokenEnd = 0;
};

struct MonitorResult {
    bool isCiao = false;
    std::string verdict; // "CIAO" or "SAFE"
    bool parsed = false;
    std::string parseError;
    std::vector<Finding> findings;
};

MonitorResult runMonitorA(const TaintedString& out);
MonitorResult runMonitorB(const TaintedString& out);

// Helper used by tests: verdict of the paper's 2012 definition for every token
// (which tokens the monitor considers code).
struct TokenVerdict {
    bool tainted = false;
    bool code = false;
    std::string text;
    size_t begin = 0;
    size_t end = 0;
};
std::vector<TokenVerdict> tokenVerdicts(const TaintedString& out);

} // namespace ciao
