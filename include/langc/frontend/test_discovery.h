#pragma once

#include "langc/frontend/source.h"

#include <string>
#include <vector>

namespace langc::frontend {

struct TestCase {
    std::string module_path;
    std::string name;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

std::vector<TestCase> discoverTests(const SourceFile& source);

} // namespace langc::frontend
