#pragma once
// Tainted string used by the toy SQL application (Ray & Ligatti 2012, Section 4.1).
// Every character carries one taint bit. Concatenation keeps the flags.
#include <string>
#include <vector>

namespace ciao {

struct TaintedString {
    std::string text;
    std::vector<unsigned char> taint; // 1 = came from untrusted input

    TaintedString() = default;
    TaintedString(std::string t, bool tainted)
        : text(std::move(t)), taint(text.size(), tainted ? 1 : 0) {}

    static TaintedString trusted(const std::string& s) {
        return TaintedString(s, false);
    }
    static TaintedString untrusted(const std::string& s) {
        return TaintedString(s, true);
    }

    TaintedString& operator+=(const TaintedString& o) {
        text += o.text;
        taint.insert(taint.end(), o.taint.begin(), o.taint.end());
        return *this;
    }
    TaintedString operator+(const TaintedString& o) const {
        TaintedString r = *this;
        r += o;
        return r;
    }
    bool anyTainted() const {
        for (unsigned char c : taint)
            if (c)
                return true;
        return false;
    }
};

} // namespace ciao
