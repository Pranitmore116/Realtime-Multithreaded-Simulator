cmake_minimum_required(VERSION 3.20)

project(
    OpalLockBench
    VERSION 0.1.0
    DESCRIPTION "OpalLock-Bench: Operation-Aware Hybrid Locking Research Benchmark (Phase 1 Foundation)"
    LANGUAGES CXX
)

# Enforce C++20 strictly without compiler-specific extensions.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to Release for single-config generators if no build type is provided.
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the build type (Debug, Release, RelWithDebInfo)." FORCE)
endif()

option(OPALLOCK_WERROR "Treat compiler warnings as errors" OFF)

find_package(Threads REQUIRED)

# Strict warning flags shared across all OpalLock-Bench targets.
add_library(opallock_warnings INTERFACE)
target_compile_features(opallock_warnings INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(opallock_warnings INTERFACE
        /W4
        /permissive-
        /Zc:__cplusplus
        /EHsc
        $<$<BOOL:${OPALLOCK_WERROR}>:/WX>
    )
else()
    target_compile_options(opallock_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        $<$<BOOL:${OPALLOCK_WERROR}>:-Werror>
    )
endif()

# Core shared library: common types, YAML experiment loader, and metric schemas.
add_library(opallock_common STATIC
    src/common/types.cpp
    src/common/workload_config.cpp
    src/common/benchmark_metrics.cpp
)
target_include_directories(opallock_common
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(opallock_common
    PUBLIC
        Threads::Threads
        opallock_warnings
)

# Main CLI executable.
add_executable(opallock_bench
    src/main.cpp
)
target_link_libraries(opallock_bench
    PRIVATE
        opallock_common
        opallock_warnings
)

# CTest integration and Phase 1 foundation tests.
include(CTest)
if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/foundation_tests.cpp")
    add_executable(opallock_foundation_tests
        tests/foundation_tests.cpp
    )
    target_link_libraries(opallock_foundation_tests
        PRIVATE
            opallock_common
            opallock_warnings
    )
    target_compile_definitions(opallock_foundation_tests
        PRIVATE
            OPALLOCK_DEFAULT_CONFIG_PATH="${CMAKE_CURRENT_SOURCE_DIR}/config/experiments.yaml"
    )

    add_test(
        NAME OpalLock.FoundationTests
        COMMAND opallock_foundation_tests --config "${CMAKE_CURRENT_SOURCE_DIR}/config/experiments.yaml"
    )
    add_test(
        NAME OpalLock.CliStartupAndConfigValidation
        COMMAND opallock_bench --config "${CMAKE_CURRENT_SOURCE_DIR}/config/experiments.yaml" --validate-only
    )
endif()
