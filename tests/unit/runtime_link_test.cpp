// M1 links the C++20 runtime target into a test so the target is not merely
// compiled in isolation. The real v2.1 runtime ABI arrives at its own milestone.
namespace langc::runtime {

void m1_link_anchor() noexcept;

} // namespace langc::runtime

int main() {
    langc::runtime::m1_link_anchor();
    return 0;
}
