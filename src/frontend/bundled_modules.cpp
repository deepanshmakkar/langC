#include "langc/frontend/bundled_modules.h"

#include <string>

namespace langc::frontend {

std::string bundledModuleSource(const std::string& name) {
    if (name == "core") {
        return "module core;\n"
               "pub fn i32_identity(x: i32) -> i32 { return x; }\n"
               "pub fn i32_add(a: i32, b: i32) -> i32 { return a + b; }\n"
               "pub fn f64_identity(x: f64) -> f64 { return x; }\n";
    }
    if (name == "math") {
        return "module math;\n"
               "pub fn f64_is_positive(x: f64) -> bool { return x > 0.0; }\n";
    }
    return {};
}

} // namespace langc::frontend
