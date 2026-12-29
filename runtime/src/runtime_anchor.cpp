// M1 build anchor only. This is not part of the language runtime ABI.
// The exact C-linkage functions are implemented against the v2.1 runtime
// contract when runtime integration begins.
namespace langc::runtime {

void m1_link_anchor() noexcept {}

} // namespace langc::runtime
