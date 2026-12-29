// Day 5 differential check: random queries (valid and malformed) with random taint,
// compare implementation A (single-pass lexer check) and implementation B (parse tree).
// Reports every A/B verdict disagreement.
#include "monitor.hpp"
#include "tainted_string.hpp"
#include <cstddef>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using namespace ciao;

int main() {
    std::mt19937 rng(424242);
    std::vector<std::string> templates = {
        "SELECT * FROM t WHERE a=1",
        "SELECT * FROM t WHERE c='abc'",
        "SELECT * FROM t WHERE c='abc' AND b=2",
        "SELECT * FROM t WHERE c='' OR 1=1 --'",
        "SELECT * FROM t WHERE a=-1",
        "SELECT * FROM t WHERE a=1 ORDER BY a DESC LIMIT 5",
        "SELECT a, b FROM t WHERE a=TRUE",
        "SELECT * FROM t ORDER BY name",
        "INSERT INTO t (a, b) VALUES (1, 'x')",
        "INSERT INTO t VALUES (NULL, 2.5)",
        "SELECT * FROM t WHERE a = (SELECT 1)",
        "SELECT * FROM t WHERE a=1)",
        "SELECT * FROM t WHERE a=1 UNION SELECT * FROM x",
        "SELECT * FROM t WHERE a = 'SELECT'",
        "SELECT * FROM t WHERE a = 1 + 2 * 3",
        "SELECT * FROM t WHERE a = 1 AND b = 'x' OR c = 2",
        "SELECT * FROM t ORDER BY a, b ASC",
        "SELECT * FROM t LIMIT 10",
        "CREATE TABLE t (name CHAR(40))",
        "SELECT * FROM t WHERE c='ab' WHERE d=1",
        "SELECT * FROM t WHERE a = NOT TRUE",
        "SELECT * FROM t WHERE a = 1;",
        "SELECT 1 FROM t",
        "SELECT * FROM t WHERE a = 'a''b'",
        "SELECT * FROM t WHERE a = 1 -- comment",
        "SELECT * FROM t WHERE a = 1 /* comment */",
        "SELECT * FROM t WHERE a =",
        "SELECT * FROM t WHERE a = ()",
        "SELECT * FROM t WHERE a = 1.5e-3",
        "SELECT * FROM t WHERE a = FALSE",
    };
    const std::string alphabet = "abc01 '=(),;*+-_.";
    int total = 0, disagreements = 0;
    for (size_t ti = 0; ti < templates.size(); ++ti) {
        for (int k = 0; k < 60; ++k) {
            std::string s = templates[ti];
            // random mutation: insert/replace/delete a char with low probability
            int mut = static_cast<int>(rng() % 4);
            if (mut == 1 && !s.empty()) {
                size_t pos = rng() % s.size();
                s[pos] = alphabet[rng() % alphabet.size()];
            } else if (mut == 2) {
                size_t pos = rng() % (s.size() + 1);
                s.insert(s.begin() + static_cast<std::ptrdiff_t>(pos),
                         alphabet[rng() % alphabet.size()]);
            } else if (mut == 3 && s.size() > 2) {
                size_t pos = rng() % s.size();
                s.erase(s.begin() + static_cast<std::ptrdiff_t>(pos));
            }
            TaintedString out = TaintedString::trusted(s);
            // random taint spans: 1..3 spans
            int spans = 1 + static_cast<int>(rng() % 3);
            for (int sp = 0; sp < spans && !s.empty(); ++sp) {
                size_t a = rng() % s.size();
                size_t b = a + 1 + rng() % 5;
                if (b > s.size())
                    b = s.size();
                for (size_t p = a; p < b; ++p)
                    out.taint[p] = 1;
            }
            if (k % 5 == 0) {
                for (size_t p = 0; p < s.size(); ++p)
                    out.taint[p] = 1;
            }
            auto ra = runMonitorA(out);
            auto rb = runMonitorB(out);
            ++total;
            if (ra.isCiao != rb.isCiao) {
                ++disagreements;
                std::cout << "DISAGREE template=" << ti << " query=\"" << s << "\" taint=\"";
                for (unsigned char c : out.taint)
                    std::cout << (c ? '1' : '0');
                std::cout << "\" A=" << ra.verdict << " B=" << rb.verdict
                          << " (A parsed=" << ra.parsed << ", B parsed=" << rb.parsed << " error=\""
                          << rb.parseError << "\")\n";
            }
        }
    }
    std::cout << "total=" << total << " disagreements=" << disagreements << "\n";
    return disagreements == 0 ? 0 : 1;
}
