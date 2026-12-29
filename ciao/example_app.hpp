#pragma once
// Toy SQL application: builds queries only by concatenating trusted template text
// with untrusted input (TaintedString). This is the pattern counted by Dennis et al. (2024).
#include "tainted_string.hpp"
#include <string>

namespace ciao {

struct Example {
    std::string name;
    std::string kind;
    TaintedString output;
    bool expectedIsCiao; // paper's 2012 verdict, where the paper states one
    bool hasExpected;
    bool paperPattern; // true if this is one of the paper's own examples (test suite requirement)
};

// Builds one example by name. Returns false if unknown.
bool buildExample(const std::string& name, Example& out);
std::vector<std::string> exampleNames();

} // namespace ciao
