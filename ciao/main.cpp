// CLI for the CIAO toy SQL monitor.
// Usage:
//   ciao_monitor --example <name> [--impl a|b|both]
//   ciao_monitor --query <sql>
//   ciao_monitor --query <sql> --taint <start>:<end>[,...]   (char offsets, 0-based, end exclusive)
//   ciao_monitor --examples
#include "example_app.hpp"
#include "lexer.hpp"
#include "monitor.hpp"
#include "parser.hpp"
#include "tainted_string.hpp"
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace ciao;

static std::string jsonEscape(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
        case '"':
            r += "\\\"";
            break;
        case '\\':
            r += "\\\\";
            break;
        case '\n':
            r += "\\n";
            break;
        case '\r':
            r += "\\r";
            break;
        case '\t':
            r += "\\t";
            break;
        default:
            if ((unsigned char)c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof(buf), "\\u%04x", (unsigned char)c);
                r += buf;
            } else
                r += c;
        }
    }
    return r;
}

static std::string resultJson(const MonitorResult& r) {
    std::ostringstream o;
    o << "{\"verdict\":\"" << r.verdict << "\",\"is_ciao\":" << (r.isCiao ? "true" : "false")
      << ",\"parsed\":" << (r.parsed ? "true" : "false") << ",\"parse_error\":\""
      << jsonEscape(r.parseError) << "\",\"findings\":[";
    for (size_t i = 0; i < r.findings.size(); ++i) {
        const auto& f = r.findings[i];
        if (i)
            o << ",";
        o << "{\"reason\":\"" << jsonEscape(f.reason) << "\",\"token\":\"" << jsonEscape(f.token)
          << "\",\"token_start\":" << f.tokenBegin << ",\"token_end\":" << f.tokenEnd
          << ",\"tainted_start\":" << f.begin << ",\"tainted_end\":" << f.end << "}";
    }
    o << "]}";
    return o.str();
}

static TaintedString makeTainted(const std::string& sql,
                                 const std::vector<std::pair<size_t, size_t>>& ranges) {
    TaintedString out = TaintedString::trusted(sql);
    for (const auto& rg : ranges) {
        for (size_t i = rg.first; i < rg.second && i < out.taint.size(); ++i)
            out.taint[i] = 1;
    }
    return out;
}

static bool parseRanges(const std::string& s, std::vector<std::pair<size_t, size_t>>& out) {
    std::istringstream is(s);
    std::string part;
    while (std::getline(is, part, ',')) {
        auto colon = part.find(':');
        if (colon == std::string::npos)
            return false;
        try {
            size_t a = std::stoull(part.substr(0, colon));
            size_t b = std::stoull(part.substr(colon + 1));
            out.push_back({a, b});
        } catch (...) {
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv) {
    std::string example, query, taintSpec, impl = "both";
    bool listExamples = false;
    bool wantTokens = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--example" && i + 1 < argc)
            example = argv[++i];
        else if (a == "--query" && i + 1 < argc)
            query = argv[++i];
        else if (a == "--taint" && i + 1 < argc)
            taintSpec = argv[++i];
        else if (a == "--impl" && i + 1 < argc)
            impl = argv[++i];
        else if (a == "--examples")
            listExamples = true;
        else if (a == "--tokens")
            wantTokens = true;
        else {
            std::cerr << "usage: ciao_monitor --example <name> | --query <sql> [--taint a:b,...] "
                         "[--impl a|b|both] [--tokens] | --examples\n";
            return 2;
        }
    }
    if (listExamples) {
        for (const auto& n : exampleNames())
            std::cout << n << "\n";
        return 0;
    }
    TaintedString out;
    if (!example.empty()) {
        Example e;
        if (!buildExample(example, e)) {
            std::cerr << "unknown example: " << example << "\n";
            return 2;
        }
        out = e.output;
    } else if (!query.empty()) {
        std::vector<std::pair<size_t, size_t>> ranges;
        if (!taintSpec.empty() && !parseRanges(taintSpec, ranges)) {
            std::cerr << "bad --taint specification\n";
            return 2;
        }
        out = makeTainted(query, ranges);
    } else {
        std::cerr << "nothing to do\n";
        return 2;
    }
    std::cout << "{\"output\":\"" << jsonEscape(out.text) << "\",\"taint\":\"";
    for (unsigned char c : out.taint)
        std::cout << (c ? '1' : '0');
    std::cout << "\"";
    if (impl == "a" || impl == "both") {
        auto r = runMonitorA(out);
        std::cout << ",\"impl_a\":" << resultJson(r);
    }
    if (impl == "b" || impl == "both") {
        auto r = runMonitorB(out);
        std::cout << ",\"impl_b\":" << resultJson(r);
    }
    if (wantTokens) {
        auto tv = tokenVerdicts(out);
        std::cout << ",\"tokens\":[";
        for (size_t i = 0; i < tv.size(); ++i) {
            if (i)
                std::cout << ",";
            std::cout << "{\"text\":\"" << jsonEscape(tv[i].text)
                      << "\",\"tainted\":" << (tv[i].tainted ? "true" : "false")
                      << ",\"code\":" << (tv[i].code ? "true" : "false")
                      << ",\"begin\":" << tv[i].begin << ",\"end\":" << tv[i].end << "}";
        }
        std::cout << "]";
    }
    std::cout << "}\n";
    return 0;
}
