add_library(langc_runtime STATIC
    src/runtime_anchor.cpp
    src/runtime_abi.cpp
    src/runtime_math.cpp
)
add_library(langc::runtime ALIAS langc_runtime)

target_compile_features(langc_runtime PUBLIC cxx_std_20)
target_link_libraries(langc_runtime PRIVATE langc_options)

# The hosted runtime ABI is implemented at its assigned compiler milestone.
# Keep exceptions and RTTI disabled at this boundary from the beginning.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(langc_runtime PRIVATE -fno-exceptions -fno-rtti)
endif()
