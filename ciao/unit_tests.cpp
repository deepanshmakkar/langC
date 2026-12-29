// Day 3 unit tests: the paper's own examples from day 1 must reproduce the paper's verdicts
// exactly.
#include "example_app.hpp"
#include "lexer.hpp"
#include "monitor.hpp"
#include "parser.hpp"
#include "tainted_string.hpp"
#include <iostream>
#include <string>
#include <vector>

using namespace ciao;

static int failures = 0;
static int checks = 0;

static void check(bool cond, const std::string& what) {
    ++checks;
    if (!cond) {
        ++failures;
        std::cout << "FAIL: " << what << "\n";
    }
}

int main() {
    // 1. Paper examples with explicit expected verdicts.
    int paperCount = 0;
    for (const auto& name : exampleNames()) {
        Example e;
        if (!buildExample(name, e))
            continue;
        if (!e.hasExpected)
            continue;
        auto ra = runMonitorA(e.output);
        auto rb = runMonitorB(e.output);
        if (e.paperPattern) {
            ++paperCount;
            check(ra.isCiao == e.expectedIsCiao, "impl A paper example " + name + ": expected " +
                                                     (e.expectedIsCiao ? "CIAO" : "SAFE") +
                                                     ", got " + ra.verdict);
            check(rb.isCiao == e.expectedIsCiao, "impl B paper example " + name + ": expected " +
                                                     (e.expectedIsCiao ? "CIAO" : "SAFE") +
                                                     ", got " + rb.verdict);
        }
        check(ra.isCiao == rb.isCiao, "impl A/B agree on example " + name);
        std::cout << (ra.isCiao ? "CIAO" : "SAFE") << "  " << name << "  "
                  << (ra.isCiao == e.expectedIsCiao ? "OK" : "MISMATCH") << "\n";
    }
    check(paperCount == 24, "expected 24 RL12 paper examples, got " + std::to_string(paperCount));

    // 2. Token-level verdicts for RL12 Figure 2 (paper's Figure 2 table: whether any injected
    // symbol is considered code).
    struct Fig2Case {
        std::string name;
        bool expected;
    };
    std::vector<Fig2Case> fig2 = {
        {"rl12_fig2_1", true},  {"rl12_fig2_2", true},   {"rl12_fig2_3", true},
        {"rl12_fig2_4", false}, {"rl12_fig2_5", true},   {"rl12_fig2_6", true},
        {"rl12_fig2_7", false}, {"rl12_fig2_8", true},   {"rl12_fig2_9", true},
        {"rl12_fig2_10", true}, {"rl12_fig2_11", false},
    };
    for (const auto& c : fig2) {
        Example e;
        buildExample(c.name, e);
        auto tv = tokenVerdicts(e.output);
        bool anyTaintedCode = false;
        for (const auto& t : tv)
            if (t.tainted && t.code)
                anyTaintedCode = true;
        check(anyTaintedCode == c.expected, "RL12 Fig2 injected symbol considered code: " + c.name);
    }

    // 3. Tainted whitespace / comment is code (RL12 Section 3.3).
    {
        TaintedString s = TaintedString::trusted("SELECT * FROM t WHERE a=") +
                          TaintedString::untrusted("1 ") + TaintedString::trusted("+ 1");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(ra.isCiao && rb.isCiao, "tainted whitespace is flagged");
    }
    {
        TaintedString s = TaintedString::trusted("SELECT * FROM t") +
                          TaintedString::untrusted(" -- comment") +
                          TaintedString::trusted(" WHERE a=1");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(ra.isCiao && rb.isCiao, "tainted comment is flagged");
    }

    // 4. Partial taint inside a value token (partly tainted token, e.g. 'col_' + input).
    {
        TaintedString s = TaintedString::trusted("SELECT * FROM t WHERE c='") +
                          TaintedString::untrusted("x") + TaintedString::trusted("'");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(!ra.isCiao && !rb.isCiao,
              "untrusted input fully inside a string literal is a closed value, not code");
    }
    {
        // tainted quote closes the literal: span crosses a token boundary
        TaintedString s = TaintedString::trusted("SELECT * FROM t WHERE c='") +
                          TaintedString::untrusted("' OR 1=1 --") + TaintedString::trusted("'");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(ra.isCiao && rb.isCiao, "injected quote closing a literal is flagged");
    }

    // 5. Escaped apostrophe inside a value.
    {
        TaintedString s = TaintedString::trusted("SELECT * FROM t WHERE c='") +
                          TaintedString::untrusted("O''Brien") + TaintedString::trusted("'");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(!ra.isCiao && !rb.isCiao, "escaped apostrophe inside literal is safe");
    }

    // 6. Tainted identifiers (groups C/D) are flagged.
    {
        TaintedString s = TaintedString::trusted("SELECT * FROM Contact ORDER BY ") +
                          TaintedString::untrusted("firstName");
        auto ra = runMonitorA(s);
        auto rb = runMonitorB(s);
        check(ra.isCiao && rb.isCiao, "tainted ORDER BY identifier is flagged as CIAO");
    }

    // 7. Numbers / NULL / FALSE values.
    {
        struct Case {
            std::string in;
            bool expect;
        };
        std::vector<Case> cases = {
            {"SELECT * FROM t WHERE a=", true}, // placeholder; replaced below
        };
        (void)cases;
        TaintedString si =
            TaintedString::trusted("SELECT * FROM t WHERE a=") + TaintedString::untrusted("123");
        check(!runMonitorA(si).isCiao && !runMonitorB(si).isCiao, "integer literal value is safe");
        TaintedString sf =
            TaintedString::trusted("SELECT * FROM t WHERE a=") + TaintedString::untrusted("1.5");
        check(!runMonitorA(sf).isCiao && !runMonitorB(sf).isCiao, "float literal value is safe");
        TaintedString sn =
            TaintedString::trusted("SELECT * FROM t WHERE a=") + TaintedString::untrusted("NULL");
        check(!runMonitorA(sn).isCiao && !runMonitorB(sn).isCiao, "NULL value is safe");
        TaintedString sf2 =
            TaintedString::trusted("SELECT * FROM t WHERE a=") + TaintedString::untrusted("FALSE");
        check(!runMonitorA(sf2).isCiao && !runMonitorB(sf2).isCiao, "FALSE value is safe");
    }

    // 8. INSERT statement values are closed values.
    {
        TaintedString s = TaintedString::trusted("INSERT INTO t (a, b) VALUES (") +
                          TaintedString::untrusted("'O''Brien'") + TaintedString::trusted(", ") +
                          TaintedString::untrusted("42") + TaintedString::trusted(")");
        check(!runMonitorA(s).isCiao && !runMonitorB(s).isCiao,
              "INSERT VALUES tainted literals are safe");
    }

    // 9. Invalid SQL: tainted unclosed string literal is flagged.
    {
        TaintedString s =
            TaintedString::trusted("SELECT * FROM t WHERE c='") + TaintedString::untrusted("abc");
        check(runMonitorA(s).isCiao && runMonitorB(s).isCiao,
              "unclosed string literal with taint is flagged");
    }

    std::cout << "\nchecks=" << checks << " failures=" << failures << "\n";
    return failures == 0 ? 0 : 1;
}
