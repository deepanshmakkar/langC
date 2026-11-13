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
set(LANGC_LLVM_STATUS "unavailable (LLVM support not built)")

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
    src/frontend/frontend.cpp
)
add_library(langc::frontend ALIAS langc_frontend)
target_link_libraries(langc_frontend PUBLIC langc_options)

add_library(langc_sema STATIC
    src/sema/hir.cpp
    src/sema/analyzer.cpp
    src/sema/evaluator.cpp
)
add_library(langc::sema ALIAS langc_sema)
target_link_libraries(langc_sema PUBLIC langc::frontend)

add_executable(langc
    src/driver/main.cpp
)
target_link_libraries(langc PRIVATE langc::core langc::frontend langc::sema)
target_compile_definitions(langc PRIVATE
    LANGC_VERSION="${PROJECT_VERSION}"
    LANGC_BUILD_ID="${LANGC_BUILD_ID}"
    LANGC_TARGET_TRIPLE="${LANGC_TARGET_TRIPLE}"
    LANGC_LLVM_STATUS="${LANGC_LLVM_STATUS}"
)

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
