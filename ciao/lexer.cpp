#include "lexer.hpp"
#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace ciao {

static const std::unordered_set<std::string> kKeywords = {
    "SELECT", "FROM",   "WHERE", "ORDER",  "BY",   "ASC",  "DESC",    "LIMIT", "INSERT", "INTO",
    "VALUES", "AND",    "OR",    "NOT",    "IS",   "NULL", "TRUE",    "FALSE", "AS",     "GROUP",
    "HAVING", "UNION",  "CASE",  "WHEN",   "THEN", "ELSE", "END",     "IN",    "LIKE",   "BETWEEN",
    "SLEEP",  "CREATE", "TABLE", "DELETE", "DROP", "CHAR", "BETWEEN", "SET",   "UPDATE"};

bool isKeyword(const std::string& upper) {
    return kKeywords.count(upper) != 0;
}

static std::string upper(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        c = (char)std::toupper((unsigned char)c);
    return r;
}

static bool isIdentStart(char c) {
    return std::isalpha((unsigned char)c) || c == '_';
}
static bool isIdentChar(char c) {
    return std::isalnum((unsigned char)c) || c == '_';
}
static bool isDigit(char c) {
    return std::isdigit((unsigned char)c) != 0;
}

static void fillTaint(const TaintedString& out, Token& t) {
    t.tainted = false;
    t.prefixTainted = false;
    t.suffixTainted = false;
    t.taintedCount = 0;
    for (size_t i = t.begin; i < t.end; ++i) {
        if (out.taint[i]) {
            t.tainted = true;
            t.taintedCount++;
        }
    }
    if (t.tainted && t.taintedCount < (int)(t.end - t.begin)) {
        t.prefixTainted = out.taint[t.begin] != 0;
        t.suffixTainted = out.taint[t.end - 1] != 0;
    }
}

std::vector<Token> lex(const TaintedString& out) {
    const std::string& s = out.text;
    const size_t n = s.size();
    std::vector<Token> toks;
    size_t i = 0;
    auto push = [&](TokType type, size_t b, size_t e) {
        Token t;
        t.type = type;
        t.text = s.substr(b, e - b);
        t.begin = b;
        t.end = e;
        fillTaint(out, t);
        toks.push_back(std::move(t));
    };
    while (i < n) {
        char c = s[i];
        if (std::isspace((unsigned char)c)) {
            size_t b = i;
            while (i < n && std::isspace((unsigned char)s[i]))
                ++i;
            push(TokType::Whitespace, b, i);
        } else if (c == '-' && i + 1 < n && s[i + 1] == '-') {
            // line comment: "--" up to (not including) newline
            size_t b = i;
            i += 2;
            while (i < n && s[i] != '\n')
                ++i;
            push(TokType::Comment, b, i);
        } else if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            // block comment: closed at first "*/", or to end of input if unclosed
            size_t b = i;
            i += 2;
            while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/'))
                ++i;
            if (i + 1 < n)
                i += 2;
            else
                i = n;
            push(TokType::Comment, b, i);
        } else if (c == '\'') {
            // string literal: single quotes, '' is an escaped apostrophe
            size_t b = i;
            ++i;
            bool closed = false;
            while (i < n) {
                if (s[i] == '\'') {
                    if (i + 1 < n && s[i + 1] == '\'') {
                        i += 2;
                        continue;
                    }
                    ++i;
                    closed = true;
                    break;
                }
                ++i;
            }
            Token t;
            t.type = closed ? TokType::String : TokType::Invalid;
            t.text = s.substr(b, i - b);
            t.begin = b;
            t.end = i;
            fillTaint(out, t);
            toks.push_back(std::move(t));
        } else if (isDigit(c)) {
            size_t b = i;
            bool isFloat = false;
            while (i < n && isDigit(s[i]))
                ++i;
            if (i < n && s[i] == '.') {
                isFloat = true;
                ++i;
                while (i < n && isDigit(s[i]))
                    ++i;
            }
            if (i < n && (s[i] == 'e' || s[i] == 'E')) {
                size_t save = i;
                ++i;
                if (i < n && (s[i] == '+' || s[i] == '-'))
                    ++i;
                if (i < n && isDigit(s[i])) {
                    isFloat = true;
                    while (i < n && isDigit(s[i]))
                        ++i;
                } else {
                    i = save;
                }
            }
            push(isFloat ? TokType::Float : TokType::Int, b, i);
        } else if (isIdentStart(c)) {
            size_t b = i;
            while (i < n && isIdentChar(s[i]))
                ++i;
            std::string word = s.substr(b, i - b);
            push(isKeyword(upper(word)) ? TokType::Keyword : TokType::Ident, b, i);
        } else if (c == '(') {
            push(TokType::LParen, i, i + 1);
            ++i;
        } else if (c == ')') {
            push(TokType::RParen, i, i + 1);
            ++i;
        } else if (c == ',') {
            push(TokType::Comma, i, i + 1);
            ++i;
        } else if (c == ';') {
            push(TokType::Semicolon, i, i + 1);
            ++i;
        } else if (c == '<' || c == '>' || c == '=' || c == '!' || c == '+' || c == '-' ||
                   c == '*' || c == '/' || c == '%' || c == '.') {
            size_t b = i;
            // two-character comparison operators
            if ((c == '<' || c == '>' || c == '!') && i + 1 < n && s[i + 1] == '=')
                i += 2;
            else if (c == '<' && i + 1 < n && s[i + 1] == '>')
                i += 2;
            else
                ++i;
            push(TokType::Op, b, i);
        } else {
            push(TokType::Invalid, i, i + 1);
            ++i;
        }
    }
    Token eof;
    eof.type = TokType::Eof;
    eof.begin = n;
    eof.end = n;
    toks.push_back(eof);
    return toks;
}

} // namespace ciao
