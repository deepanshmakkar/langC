#pragma once

#include <string>

namespace langc::frontend {

[[nodiscard]] std::string bundledModuleSource(const std::string& name);

} // namespace langc::frontend
