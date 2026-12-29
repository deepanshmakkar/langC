// Batch corpus runner: reads one case per line as JSON-free TSV:
//   id \t group \t source \t label_2012 \t label_human \t json_concatenation
// where json_concatenation is a JSON array of {"trusted": "..."} / {"untrusted": "..."}
// segments. Outputs one JSON object per line with impl A and impl B verdicts.
// Kept dependency-free (no JSON library) because the project uses no SQL/JSON library here.
#include "monitor.hpp"
#include "tainted_string.hpp"
#include <fstream>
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

// Parse a JSON array of {"trusted": "..."} / {"untrusted": "..."} objects.
// Supports JSON string escapes including \uXXXX (BMP only).
static bool parseSegments(const std::string& json, TaintedString& out) {
    size_t i = 0, n = json.size();
    auto ws = [&]() {
        while (i < n && (json[i] == ' ' || json[i] == '\t' || json[i] == '\n' || json[i] == '\r'))
            ++i;
    };
    auto parseString = [&](std::string& s) -> bool {
        ws();
        if (i >= n || json[i] != '"')
            return false;
        ++i;
        s.clear();
        while (i < n && json[i] != '"') {
            char c = json[i++];
            if (c == '\\') {
                if (i >= n)
                    return false;
                char e = json[i++];
                switch (e) {
                case '"':
                    s += '"';
                    break;
                case '\\':
                    s += '\\';
                    break;
                case '/':
                    s += '/';
                    break;
                case 'b':
                    s += '\b';
                    break;
                case 'f':
                    s += '\f';
                    break;
                case 'n':
                    s += '\n';
                    break;
                case 'r':
                    s += '\r';
                    break;
                case 't':
                    s += '\t';
                    break;
                case 'u': {
                    if (i + 4 > n)
                        return false;
                    unsigned code = 0;
                    for (int k = 0; k < 4; ++k) {
                        char h = json[i + k];
                        code <<= 4;
                        if (h >= '0' && h <= '9')
                            code |= h - '0';
                        else if (h >= 'a' && h <= 'f')
                            code |= h - 'a' + 10;
                        else if (h >= 'A' && h <= 'F')
                            code |= h - 'A' + 10;
                        else
                            return false;
                    }
                    i += 4;
                    if (code < 0x80)
                        s += (char)code;
                    else if (code < 0x800) {
                        s += (char)(0xC0 | (code >> 6));
                        s += (char)(0x80 | (code & 0x3F));
                    } else {
                        s += (char)(0xE0 | (code >> 12));
                        s += (char)(0x80 | ((code >> 6) & 0x3F));
                        s += (char)(0x80 | (code & 0x3F));
                    }
                    break;
                }
                default:
                    return false;
                }
            } else {
                s += c;
            }
        }
        if (i >= n || json[i] != '"')
            return false;
        ++i;
        return true;
    };
    ws();
    if (i >= n || json[i] != '[')
        return false;
    ++i;
    out = TaintedString();
    ws();
    if (i < n && json[i] == ']')
        return true;
    while (i < n) {
        ws();
        if (json[i] != '{')
            return false;
        ++i;
        ws();
        std::string key;
        if (!parseString(key))
            return false;
        ws();
        if (i >= n || json[i] != ':')
            return false;
        ++i;
        std::string val;
        if (!parseString(val))
            return false;
        ws();
        if (i >= n || json[i] != '}')
            return false;
        ++i;
        if (key == "trusted")
            out += TaintedString::trusted(val);
        else if (key == "untrusted")
            out += TaintedString::untrusted(val);
        else
            return false;
        ws();
        if (i < n && json[i] == ',') {
            ++i;
            continue;
        }
        if (i < n && json[i] == ']') {
            ++i;
            break;
        }
        return false;
    }
    return true;
}

static std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : line) {
        if (c == '\t') {
            parts.push_back(cur);
            cur.clear();
        } else
            cur += c;
    }
    parts.push_back(cur);
    return parts;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: ciao_batch <corpus.tsv>\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    if (!in) {
        std::cerr << "cannot open " << argv[1] << "\n";
        return 2;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#')
            continue;
        auto p = splitTabs(line);
        if (p.size() != 6) {
            std::cerr << "bad corpus line: " << line << "\n";
            return 2;
        }
        TaintedString out;
        if (!parseSegments(p[5], out)) {
            std::cerr << "bad concatenation json for " << p[0] << "\n";
            return 2;
        }
        auto ra = runMonitorA(out);
        auto rb = runMonitorB(out);
        std::cout << "{\"id\":\"" << jsonEscape(p[0]) << "\",\"group\":\"" << jsonEscape(p[1])
                  << "\",\"source\":\"" << jsonEscape(p[2]) << "\",\"label_2012\":\""
                  << jsonEscape(p[3]) << "\",\"label_human\":\"" << jsonEscape(p[4])
                  << "\",\"output\":\"" << jsonEscape(out.text) << "\",\"taint\":\"";
        for (unsigned char c : out.taint)
            std::cout << (c ? '1' : '0');
        std::cout << "\",\"impl_a\":" << resultJson(ra) << ",\"impl_b\":" << resultJson(rb)
                  << "}\n";
    }
    return 0;
}
