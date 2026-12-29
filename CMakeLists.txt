cmake_minimum_required(VERSION 3.25)
project(langc VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "langc targets Linux ELF; configure inside a Linux environment such as Debian WSL 2")
endif()
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
    message(FATAL_ERROR "langc currently targets x86_64 Linux; detected ${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LANGC_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(LANGC_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(LANGC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

set(LANGC_TARGET_TRIPLE "x86_64-unknown-linux-gnu")

find_program(LANGC_CLANGXX NAMES clang++ clang++-19 clang++-18 clang++-17 REQUIRED)
find_program(LANGC_CXX NAMES c++ g++ REQUIRED)
execute_process(
    COMMAND "${LANGC_CLANGXX}" --version
    OUTPUT_VARIABLE LANGC_CLANGXX_VERSION
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(REGEX MATCH "clang version ([0-9]+\\.[0-9]+\\.[0-9]+)" LANGC_CLANGXX_MATCH
             "${LANGC_CLANGXX_VERSION}")
if(CMAKE_MATCH_1)
    set(LANGC_LLVM_STATUS "${CMAKE_MATCH_1} (clang++ driver)")
else()
    set(LANGC_LLVM_STATUS "unavailable (clang++ version unknown)")
endif()

# Build ID is the commit being built, plus -dirty when the worktree differs.
# No timestamp, so a clean build of one commit is reproducible.
set(LANGC_BUILD_ID "unversioned")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        RESULT_VARIABLE LANGC_GIT_RESULT
        OUTPUT_VARIABLE LANGC_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(LANGC_GIT_RESULT EQUAL 0 AND NOT LANGC_GIT_COMMIT STREQUAL "")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=normal
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            RESULT_VARIABLE LANGC_GIT_STATUS_RESULT
            OUTPUT_VARIABLE LANGC_GIT_STATUS
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        set(LANGC_BUILD_ID "${LANGC_GIT_COMMIT}")
        if(NOT LANGC_GIT_STATUS_RESULT EQUAL 0 OR NOT LANGC_GIT_STATUS STREQUAL "")
            string(APPEND LANGC_BUILD_ID "-dirty")
        endif()
    endif()
endif()

include(CTest)

add_library(langc_options INTERFACE)
target_compile_features(langc_options INTERFACE cxx_std_20)
target_include_directories(langc_options INTERFACE "${PROJECT_SOURCE_DIR}/include")

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(langc_options INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
    )
    if(LANGC_WARNINGS_AS_ERRORS)
        target_compile_options(langc_options INTERFACE -Werror)
    endif()
else()
    message(FATAL_ERROR "Supported M1 compilers are GCC and Clang")
endif()

set(LANGC_SANITIZER_FLAGS "")
if(LANGC_ENABLE_ASAN)
    list(APPEND LANGC_SANITIZER_FLAGS -fsanitize=address -fno-omit-frame-pointer)
endif()
if(LANGC_ENABLE_UBSAN)
    list(APPEND LANGC_SANITIZER_FLAGS -fsanitize=undefined -fno-sanitize-recover=all
         -fno-omit-frame-pointer)
endif()
if(LANGC_SANITIZER_FLAGS)
    target_compile_options(langc_options INTERFACE ${LANGC_SANITIZER_FLAGS})
    target_link_options(langc_options INTERFACE ${LANGC_SANITIZER_FLAGS})
endif()
list(JOIN LANGC_SANITIZER_FLAGS "|" LANGC_RUNTIME_SANITIZERS)

add_library(langc_core STATIC
    src/support/error.cpp
)
add_library(langc::core ALIAS langc_core)
target_link_libraries(langc_core PUBLIC langc_options)

add_library(langc_frontend STATIC
    src/frontend/source.cpp
    src/frontend/ast.cpp
    src/frontend/token.cpp
    src/frontend/diagnostic.cpp
    src/frontend/lexer.cpp
    src/frontend/parser.cpp
    src/frontend/formatter.cpp
    src/frontend/test_main.cpp
    src/frontend/test_discovery.cpp
    src/frontend/bundled_modules.cpp
    src/frontend/frontend.cpp
    src/frontend/package.cpp
)
add_library(langc::frontend ALIAS langc_frontend)
target_link_libraries(langc_frontend PUBLIC langc_options)

add_library(langc_sema STATIC
    src/sema/hir.cpp
    src/sema/analyzer.cpp
    src/sema/evaluator.cpp
    src/sema/generics.cpp
)
add_library(langc::sema ALIAS langc_sema)
target_link_libraries(langc_sema PUBLIC langc::frontend)

add_library(langc_mir STATIC
    src/mir/mir.cpp
)
add_library(langc::mir ALIAS langc_mir)
target_link_libraries(langc_mir PUBLIC langc::sema)

add_library(langc_ssa STATIC
    src/ssa/ssa.cpp
    src/ssa/typed.cpp
    src/ssa/opt.cpp
    src/ssa/provenance.cpp
)
add_library(langc::ssa ALIAS langc_ssa)
target_link_libraries(langc_ssa PUBLIC langc::mir)

add_library(langc_analysis STATIC
    src/analysis/ownership.cpp
    src/analysis/borrow.cpp
    src/analysis/closure.cpp
)
add_library(langc::analysis ALIAS langc_analysis)
target_link_libraries(langc_analysis PUBLIC langc::mir)

add_library(langc_llvm_ir STATIC
    src/llvm/llvm_ir.cpp
)
add_library(langc::llvm_ir ALIAS langc_llvm_ir)
target_link_libraries(langc_llvm_ir PUBLIC langc::ssa)

add_library(langc_backend STATIC
    src/backend/machine_ir.cpp
    src/backend/schedule.cpp
    src/backend/regalloc.cpp
    src/backend/graph_coloring.cpp
    src/backend/layout.cpp
    src/backend/x86_64.cpp
)
target_link_libraries(langc_backend PUBLIC langc::ssa)
add_library(langc::backend ALIAS langc_backend)

add_executable(langc_test_dispatcher
    src/frontend/test_main.cpp
)
target_link_libraries(langc_test_dispatcher PRIVATE langc::frontend)
target_compile_definitions(langc_test_dispatcher PRIVATE
    LANGC_TEST_DISPATCHER="$<TARGET_FILE:langc_test_dispatcher>"
)

add_executable(langc
    src/driver/main.cpp
)
target_link_libraries(langc PRIVATE langc::core langc::frontend langc::sema langc::mir
                                   langc::analysis langc::ssa langc::llvm_ir langc::backend)
target_compile_definitions(langc PRIVATE
    LANGC_VERSION="${PROJECT_VERSION}"
    LANGC_BUILD_ID="${LANGC_BUILD_ID}"
    LANGC_TARGET_TRIPLE="${LANGC_TARGET_TRIPLE}"
    LANGC_LLVM_STATUS="${LANGC_LLVM_STATUS}"
    LANGC_CLANGXX="${LANGC_CLANGXX}"
    LANGC_CXX="${LANGC_CXX}"
    LANGC_RUNTIME_LIB="$<TARGET_FILE:langc_runtime>"
    LANGC_RUNTIME_SANITIZERS="${LANGC_RUNTIME_SANITIZERS}"
    LANGC_TEST_DISPATCHER="$<TARGET_FILE:langc_test_dispatcher>"
)
add_dependencies(langc langc_runtime)

add_subdirectory(runtime)

if(BUILD_TESTING)
    add_executable(langc_support_tests
        tests/unit/support_test.cpp
    )
    target_link_libraries(langc_support_tests PRIVATE langc::core)
    add_test(NAME langc_support_tests COMMAND langc_support_tests)

    add_executable(langc_runtime_tests
        tests/unit/runtime_link_test.cpp
    )
    target_link_libraries(langc_runtime_tests PRIVATE langc::runtime langc_options)
    add_test(NAME langc_runtime_tests COMMAND langc_runtime_tests)

    add_executable(langc_runtime_abi_tests
        tests/unit/runtime_abi_test.cpp
    )
    target_link_libraries(langc_runtime_abi_tests PRIVATE langc::runtime langc_options)
    add_test(NAME langc_runtime_abi_tests COMMAND langc_runtime_abi_tests)

    add_test(NAME langc_m15_tooling
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/m15/tooling_test.sh)
set_tests_properties(langc_m15_tooling PROPERTIES
                     ENVIRONMENT "LANGC=$<TARGET_FILE:langc>"
                     TIMEOUT 120)

    add_test(NAME langc_cross_backend_parity
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/cross_backend.sh $<TARGET_FILE:langc>)
set_tests_properties(langc_cross_backend_parity PROPERTIES
                     TIMEOUT 120)

    add_test(NAME langc_m17_parity
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/cross_backend.sh $<TARGET_FILE:langc> ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/m17)
set_tests_properties(langc_m17_parity PROPERTIES
                     TIMEOUT 120)

    add_test(NAME langc_m18_parity
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/cross_backend.sh $<TARGET_FILE:langc> ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/m18)
set_tests_properties(langc_m18_parity PROPERTIES
                     TIMEOUT 120)

    add_test(NAME langc_reference_compare
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/parity/reference_compare.sh $<TARGET_FILE:langc> $<TARGET_FILE:langc_evaluator_driver>)
set_tests_properties(langc_reference_compare PROPERTIES
                     TIMEOUT 120)

add_executable(langc_frontend_tests
        tests/unit/frontend_test.cpp
    )
    target_link_libraries(langc_frontend_tests PRIVATE langc::frontend)
    add_test(NAME langc_frontend_tests COMMAND langc_frontend_tests)

    add_executable(langc_frontend_fuzz_smoke
        tests/fuzz/frontend_fuzz_smoke.cpp
    )
    target_link_libraries(langc_frontend_fuzz_smoke PRIVATE langc::frontend)
    add_test(NAME langc_frontend_fuzz_smoke COMMAND langc_frontend_fuzz_smoke)

    add_test(
        NAME langc_check_contract
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m2/frontend_contract_test.sh"
                "$<TARGET_FILE:langc>"
    )

    add_test(
        NAME langc_m2_golden
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m2/golden_test.sh"
                "$<TARGET_FILE:langc>"
    )

    add_executable(langc_sema_tests
        tests/unit/sema_test.cpp
    )
    target_link_libraries(langc_sema_tests PRIVATE langc::sema)
    target_compile_options(langc_sema_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_sema_tests COMMAND langc_sema_tests)

    add_test(
        NAME langc_sema_contract
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m3/semantic_contract_test.sh"
                "$<TARGET_FILE:langc>"
    )

    add_executable(langc_ssa_ir_tests
        tests/unit/ssa_ir_test.cpp)
    target_link_libraries(langc_ssa_ir_tests PRIVATE langc::ssa)
    target_compile_options(langc_ssa_ir_tests PRIVATE -UNDEBUG)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # GCC 14 -O3 reports a false array-bounds in inlined std::vector copies here.
        target_compile_options(langc_ssa_ir_tests PRIVATE -Wno-error=array-bounds)
    endif()
    add_test(NAME langc_ssa_ir_tests COMMAND langc_ssa_ir_tests)

    add_executable(langc_machine_ir_tests
        tests/unit/machine_ir_test.cpp)
    target_link_libraries(langc_machine_ir_tests PRIVATE langc::backend)
    target_compile_options(langc_machine_ir_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_machine_ir_tests COMMAND langc_machine_ir_tests)

    add_executable(langc_machine_alloc_tests tests/m13/machine_alloc_test.cpp)
    target_link_libraries(langc_machine_alloc_tests PRIVATE langc::backend)
    target_compile_options(langc_machine_alloc_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_m13_machine_alloc COMMAND langc_machine_alloc_tests)

    add_executable(langc_m13_backend_tests tests/unit/m13_backend_test.cpp)
    target_link_libraries(langc_m13_backend_tests PRIVATE langc::backend langc::ssa)
    target_compile_options(langc_m13_backend_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_m13_backend COMMAND langc_m13_backend_tests)

    add_executable(langc_m14_backend_tests tests/unit/m14_backend_test.cpp)
    target_link_libraries(langc_m14_backend_tests PRIVATE langc::backend)
    target_compile_options(langc_m14_backend_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_m14_backend COMMAND langc_m14_backend_tests)

    add_test(
        NAME langc_m14_native_compare
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m14/native_compare.sh"
                "$<TARGET_FILE:langc>")

    add_test(
        NAME langc_m13_source_backend
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/m13/source_and_backend_test.sh
                $<TARGET_FILE:langc>)

    add_executable(langc_native_call_tests tests/unit/native_call_test.cpp)
    target_link_libraries(langc_native_call_tests PRIVATE langc::backend)
    target_compile_options(langc_native_call_tests PRIVATE -UNDEBUG)
    add_test(
        NAME langc_m12_call_abi
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m12/native_call_test.sh"
                "$<TARGET_FILE:langc_native_call_tests>"
    )

    add_executable(langc_native_fat_tests tests/unit/native_fat_test.cpp)
    target_link_libraries(langc_native_fat_tests PRIVATE langc::backend)
    target_compile_options(langc_native_fat_tests PRIVATE -UNDEBUG)
    add_test(
        NAME langc_m12_fat_abi
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m12/native_fat_test.sh"
                "$<TARGET_FILE:langc_native_fat_tests>"
    )

    add_executable(langc_ssa_opt_tests
        tests/unit/ssa_opt_test.cpp)
    target_link_libraries(langc_ssa_opt_tests PRIVATE langc::ssa)
    target_compile_options(langc_ssa_opt_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_ssa_opt_tests COMMAND langc_ssa_opt_tests)

    add_executable(langc_llvm_memory_tests
        tests/unit/llvm_memory_test.cpp
    )
    target_link_libraries(langc_llvm_memory_tests PRIVATE langc::llvm_ir)
    target_compile_options(langc_llvm_memory_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_llvm_memory_tests COMMAND langc_llvm_memory_tests)

    add_executable(langc_ssa_tests
        tests/unit/ssa_test.cpp
    )
    target_link_libraries(langc_ssa_tests PRIVATE langc::ssa)
    target_compile_options(langc_ssa_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_ssa_tests COMMAND langc_ssa_tests)

    add_executable(langc_ownership_tests
        tests/unit/ownership_test.cpp
    )
    target_link_libraries(langc_ownership_tests PRIVATE langc::analysis)
    target_compile_options(langc_ownership_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_ownership_tests COMMAND langc_ownership_tests)

    add_executable(langc_borrow_tests
        tests/unit/borrow_test.cpp
    )
    target_link_libraries(langc_borrow_tests PRIVATE langc::analysis)
    target_compile_options(langc_borrow_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_borrow_tests COMMAND langc_borrow_tests)

    add_executable(langc_generics_tests
        tests/unit/generics_test.cpp
    )
    target_link_libraries(langc_generics_tests PRIVATE langc::sema)
    target_compile_options(langc_generics_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_generics_tests COMMAND langc_generics_tests)

    add_executable(langc_closure_tests
        tests/unit/closure_test.cpp
    )
    target_link_libraries(langc_closure_tests PRIVATE langc::analysis)
    target_compile_options(langc_closure_tests PRIVATE -UNDEBUG)
    add_test(NAME langc_closure_tests COMMAND langc_closure_tests)

    add_executable(langc_evaluator_driver
        tests/m4/evaluator_driver.cpp
    )
    target_link_libraries(langc_evaluator_driver PRIVATE langc::sema)

    add_test(
        NAME langc_m4_e2e
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m4/end_to_end_test.sh" "$<TARGET_FILE:langc>"
    )
    add_test(
        NAME langc_m11_native
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m11/native_test.sh" "$<TARGET_FILE:langc>"
    )
    add_test(
        NAME langc_m11_no_llvm
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m11/no_llvm_test.sh" "$<TARGET_FILE:langc>"
    )
    add_test(
        NAME langc_bridge_contract
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/bridge/bridge_contract_test.sh" "$<TARGET_FILE:langc>"
    )
    add_test(
        NAME langc_m4_differential
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/m4/differential_test.sh"
                "$<TARGET_FILE:langc>" "$<TARGET_FILE:langc_evaluator_driver>"
    )

    add_test(NAME langc_help COMMAND langc --help)
    set_tests_properties(langc_help PROPERTIES
        PASS_REGULAR_EXPRESSION "Usage: langc"
    )

    add_test(
        NAME langc_version_contract
        COMMAND bash "${PROJECT_SOURCE_DIR}/tests/version/version_contract_test.sh"
                "$<TARGET_FILE:langc>"
    )
endif()

message(STATUS "langc ${PROJECT_VERSION}")
message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Target: ${LANGC_TARGET_TRIPLE}")
message(STATUS "Build ID: ${LANGC_BUILD_ID}")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "ASan: ${LANGC_ENABLE_ASAN}; UBSan: ${LANGC_ENABLE_UBSAN}")
