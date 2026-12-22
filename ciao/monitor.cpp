#include "monitor.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>

namespace ciao {

std::string upper(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        c = (char)std::toupper((unsigned char)c);
    return r;
}

bool isValueKeyword(const std::string& text) {
    std::string u = upper(text);
    return u == "TRUE" || u == "FALSE" || u == "NULL";
}

std::string lower(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        c = (char)std::tolower((unsigned char)c);
    return r;
}

// Value position in the toy SQL grammar, computed in a single pass over the tokens.
// Literals (string/int/float/TRUE/FALSE/NULL) are values only inside a WHERE expression
// or a VALUES list. In every other clause they are code: SELECT list, FROM table,
// ORDER BY, LIMIT parameter, INSERT table, INSERT column list, and any unrecognized
// statement (e.g. RL12 Section 3.3 example 10, CREATE TABLE t (name CHAR(40))).
static std::vector<bool> valuePositions(const std::vector<Token>& toks) {
    enum class Clause : std::uint8_t {
        None,
        SelectList,
        FromTable,
        WhereExpr,
        OrderBy,
        Limit,
        InsertTable,
        InsertCols,
        Values
    };
    Clause clause = Clause::None;
    int parenDepth = 0;
    int valuesParenDepth = -1; // depth at which VALUES' opening '(' was seen
    std::vector<bool> res(toks.size(), false);
    for (size_t i = 0; i < toks.size(); ++i) {
        const Token& t = toks[i];
        if (t.type == TokType::LParen) {
            ++parenDepth;
            if (clause == Clause::InsertTable || clause == Clause::InsertCols) {
                clause = Clause::InsertCols;
            }
        } else if (t.type == TokType::RParen) {
            if (valuesParenDepth >= 0 && parenDepth == valuesParenDepth)
                valuesParenDepth = -1;
            if (parenDepth > 0)
                --parenDepth;
        } else if (t.type == TokType::Keyword) {
            std::string u = upper(t.text);
            if (u == "SELECT") {
                clause = Clause::SelectList;
                parenDepth = 0;
                valuesParenDepth = -1;
            } else if (u == "FROM") {
                clause = Clause::FromTable;
            } else if (u == "WHERE") {
                clause = Clause::WhereExpr;
            } else if (u == "ORDER") {
                clause = Clause::OrderBy;
            } else if (u == "LIMIT") {
                clause = Clause::Limit;
            } else if (u == "INSERT") {
                clause = Clause::InsertTable;
                parenDepth = 0;
                valuesParenDepth = -1;
            } else if (u == "VALUES" &&
                       (clause == Clause::InsertTable || clause == Clause::InsertCols)) {
                clause = Clause::Values;
                valuesParenDepth = parenDepth + 1;
            }
        }
        bool inValue = (clause == Clause::WhereExpr || clause == Clause::Values);
        res[i] = inValue;
    }
    return res;
}

// Implementation A: one pass, token by token.
// A token is noncode iff it is a single closed-value token in the toy SQL grammar
// (string/int/float literal or TRUE/FALSE/NULL) in a value position, and no maximal
// contiguous tainted run containing a tainted char of the token extends outside the
// token (an injected quote closing a string is a tainted span crossing a token boundary).
// Everything else (identifiers, other keywords, operators, punctuation, whitespace,
// comments, invalid tokens) is code.
MonitorResult runMonitorA(const TaintedString& out) {
    MonitorResult r;
    auto toks = lex(out);
    bool lexFailed = false;
    for (const auto& t : toks) {
        if (t.type == TokType::Eof)
            break;
        if (t.type == TokType::Invalid)
            lexFailed = true;
    }
    // RL12 Definition 7 / Section 5.3: a span is a closed value only if it is a term of
    // the language L. If the whole output is not a valid program of the toy grammar, no
    // span is a closed value and every tainted symbol is code.
    ParseResult pr = parse(toks);
    bool parseFailed = !lexFailed && !pr.ok;
    r.parsed = !lexFailed && pr.ok;
    if (lexFailed)
        r.parseError = "lexical error (unclosed string literal or invalid symbol)";
    else if (parseFailed)
        r.parseError = pr.error;
    bool programInvalid = lexFailed || parseFailed;

    // Extent of each maximal contiguous tainted run: since a token is short, checking
    // whether a tainted run touches/exits the token boundary is done per token in O(len).
    const size_t n = out.taint.size();

    std::vector<bool> valuePos = valuePositions(toks);
    for (size_t idx = 0; idx < toks.size(); ++idx) {
        const auto& t = toks[idx];
        if (t.type == TokType::Eof)
            continue;
        if (!t.tainted)
            continue;

        bool valueTok =
            (t.type == TokType::String || t.type == TokType::Int || t.type == TokType::Float ||
             (t.type == TokType::Keyword && isValueKeyword(t.text)));
        if (valueTok && !valuePos[idx])
            valueTok = false;
        // A tainted run crosses a token boundary iff the tainted character at the
        // token's left/right edge is contiguous with a tainted character outside it.
        bool crossesBoundary = false;
        if (t.begin > 0 && out.taint[t.begin - 1] && out.taint[t.begin])
            crossesBoundary = true;
        if (t.end < n && out.taint[t.end] && out.taint[t.end - 1])
            crossesBoundary = true;
        bool isCiao = false;
        std::string reason;
        if (t.type == TokType::Whitespace || t.type == TokType::Comment) {
            isCiao = true;
            reason =
                "tainted whitespace/comment (RL12 Section 3.3: whitespace and comments are code)";
        } else if (t.type == TokType::Invalid) {
            isCiao = true;
            reason = "tainted malformed token (e.g. unclosed string literal)";
        } else if (programInvalid) {
            isCiao = true;
            reason =
                "output is not a valid toy SQL program; no span is a closed value (RL12 Def. 7)";
        } else if (!valueTok) {
            isCiao = true;
            reason =
                "tainted token is not a value (identifier/keyword/operator/punctuation are code)";
        } else if (crossesBoundary) {
            isCiao = true;
            reason = "tainted span crosses a token boundary (injected quote or prefix/suffix)";
        }
        if (!isCiao)
            continue;

        Finding f;
        f.reason = reason;
        f.token = t.text;
        // offending span: the tainted characters inside the token
        size_t b = t.begin, e = t.begin;
        for (size_t i = t.begin; i < t.end; ++i) {
            if (out.taint[i]) {
                b = i;
                break;
            }
        }
        for (size_t i = t.end; i > t.begin; --i) {
            if (out.taint[i - 1]) {
                e = i;
                break;
            }
        }
        f.begin = b;
        f.end = e;
        f.tokenBegin = t.begin;
        f.tokenEnd = t.end;
        r.findings.push_back(std::move(f));
    }
    r.isCiao = !r.findings.empty();
    r.verdict = r.isCiao ? "CIAO" : "SAFE";
    return r;
}

// Implementation B: parse the whole program into a tree, then decide for every
// tainted token whether its symbols fall inside a closed value node.
MonitorResult runMonitorB(const TaintedString& out) {
    MonitorResult r;
    auto toks = lex(out);
    ParseResult pr = parse(toks);
    r.parsed = pr.ok;
    r.parseError = pr.ok ? "" : pr.error;

    // Collect char ranges [begin, end) covered by closed value nodes in the parse tree.
    std::vector<std::pair<size_t, size_t>> valueRanges;
    if (pr.ok && pr.root) {
        std::vector<const Node*> stack;
        stack.push_back(pr.root.get());
        while (!stack.empty()) {
            const Node* n = stack.back();
            stack.pop_back();
            if (n->value) {
                valueRanges.push_back({n->begin, n->end});
            }
            for (const auto& c : n->children)
                stack.push_back(c.get());
        }
        std::sort(valueRanges.begin(), valueRanges.end());
    }
    auto insideValue = [&](size_t pos) {
        // sorted, non-overlapping-enough ranges: binary search the last range starting <= pos
        auto it = std::upper_bound(valueRanges.begin(), valueRanges.end(),
                                   std::make_pair(pos, (size_t)-1));
        while (it != valueRanges.begin()) {
            --it;
            if (pos >= it->first && pos < it->second)
                return true;
            if (it->first < pos)
                break;
        }
        return false;
    };

    for (const auto& t : toks) {
        if (t.type == TokType::Eof)
            continue;
        if (!t.tainted)
            continue;
        // Every tainted character of the token must be inside some closed value range.
        bool allInValue = true;
        for (size_t i = t.begin; i < t.end; ++i) {
            if (out.taint[i] && !insideValue(i)) {
                allInValue = false;
                break;
            }
        }
        if (allInValue && t.type != TokType::Whitespace && t.type != TokType::Comment &&
            t.type != TokType::Invalid)
            continue;

        Finding f;
        f.token = t.text;
        f.tokenBegin = t.begin;
        f.tokenEnd = t.end;
        size_t b = t.begin, e = t.begin;
        for (size_t i = t.begin; i < t.end; ++i)
            if (out.taint[i]) {
                b = i;
                break;
            }
        for (size_t i = t.end; i > t.begin; --i)
            if (out.taint[i - 1]) {
                e = i;
                break;
            }
        f.begin = b;
        f.end = e;
        if (t.type == TokType::Whitespace || t.type == TokType::Comment) {
            f.reason =
                "tainted whitespace/comment (RL12 Section 3.3: whitespace and comments are code)";
        } else if (t.type == TokType::Invalid) {
            f.reason = "tainted malformed token (e.g. unclosed string literal)";
        } else if (!pr.ok) {
            f.reason = "output does not parse as a toy SQL statement; tainted token is not in a "
                       "closed value";
        } else {
            f.reason = "tainted token is not inside a closed value node of the parse tree";
        }
        r.findings.push_back(std::move(f));
    }
    r.isCiao = !r.findings.empty();
    r.verdict = r.isCiao ? "CIAO" : "SAFE";
    return r;
}

std::vector<TokenVerdict> tokenVerdicts(const TaintedString& out) {
    auto toks = lex(out);
    ParseResult pr = parse(toks);
    std::vector<std::pair<size_t, size_t>> valueRanges;
    if (pr.ok && pr.root) {
        std::vector<const Node*> stack;
        stack.push_back(pr.root.get());
        while (!stack.empty()) {
            const Node* n = stack.back();
            stack.pop_back();
            if (n->value)
                valueRanges.push_back({n->begin, n->end});
            for (const auto& c : n->children)
                stack.push_back(c.get());
        }
    }
    std::vector<TokenVerdict> res;
    for (const auto& t : toks) {
        if (t.type == TokType::Eof)
            continue;
        TokenVerdict tv;
        tv.tainted = t.tainted;
        tv.text = t.text;
        tv.begin = t.begin;
        tv.end = t.end;
        bool inValue = false;
        if (pr.ok && t.type != TokType::Whitespace && t.type != TokType::Comment &&
            t.type != TokType::Invalid) {
            inValue = true;
            for (size_t i = t.begin; i < t.end; ++i) {
                bool ok = false;
                auto jt = std::upper_bound(valueRanges.begin(), valueRanges.end(),
                                           std::make_pair(i, (size_t)-1));
                while (jt != valueRanges.begin()) {
                    --jt;
                    if (i >= jt->first && i < jt->second) {
                        ok = true;
                        break;
                    }
                    if (jt->first < i)
                        break;
                }
                if (!ok) {
                    inValue = false;
                    break;
                }
            }
        }
        tv.code = !inValue;
        res.push_back(std::move(tv));
    }
    return res;
}

} // namespace ciao
