cmake_minimum_required(VERSION 3.20)

project(
    OpalLockBench
    VERSION 0.3.0
    DESCRIPTION "OpalLock-Bench: Operation-Aware Hybrid Locking Research Benchmark (Phase 3)"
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
option(OPALLOCK_ENABLE_ASAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer where supported" OFF)
option(OPALLOCK_ENABLE_TSAN "Enable ThreadSanitizer where supported" OFF)

if(OPALLOCK_ENABLE_ASAN AND OPALLOCK_ENABLE_TSAN)
    message(FATAL_ERROR "OPALLOCK_ENABLE_ASAN and OPALLOCK_ENABLE_TSAN cannot be enabled simultaneously.")
endif()

find_package(Threads REQUIRED)

# Strict warning flags and optional sanitizers shared across all OpalLock-Bench targets.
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
    if(OPALLOCK_ENABLE_ASAN)
        target_compile_options(opallock_warnings INTERFACE /fsanitize=address)
    endif()
    if(OPALLOCK_ENABLE_TSAN)
        message(WARNING "ThreadSanitizer is not supported by MSVC; use GCC or Clang on Linux/WSL for OPALLOCK_ENABLE_TSAN.")
    endif()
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
    if(OPALLOCK_ENABLE_ASAN)
        if(MINGW)
            message(WARNING "ASan/UBSan support on MinGW depends on Clang/runtime availability.")
        endif()
        target_compile_options(opallock_warnings INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(opallock_warnings INTERFACE -fsanitize=address,undefined)
    elseif(OPALLOCK_ENABLE_TSAN)
        if(WIN32)
            message(WARNING "ThreadSanitizer is typically unsupported on native Windows toolchains; run on Linux/WSL.")
        endif()
        target_compile_options(opallock_warnings INTERFACE -fsanitize=thread -fno-omit-frame-pointer)
        target_link_options(opallock_warnings INTERFACE -fsanitize=thread)
    endif()
endif()

# Core shared library: common types, YAML experiment loader, metric instrumentation,
# baseline locks, OPAL-inspired hybrid lock, adaptive controller, and B+ Tree.
add_library(opallock_common STATIC
    src/common/types.cpp
    src/common/workload_config.cpp
    src/common/benchmark_metrics.cpp
    src/locks/rw_lock.cpp
    src/locks/versioned_lock.cpp
    src/locks/mcs_lock.cpp
    src/locks/update_batcher.cpp
    src/locks/adaptive_controller.cpp
    src/locks/opal_hybrid_lock.cpp
    src/index/bplus_tree.cpp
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

# CTest integration and Phase 1-3 test suites.
include(CTest)
if(BUILD_TESTING)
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

    add_executable(opallock_bptree_tests
        tests/bptree_tests.cpp
    )
    target_link_libraries(opallock_bptree_tests
        PRIVATE
            opallock_common
            opallock_warnings
    )

    add_executable(opallock_sync_tests
        tests/sync_tests.cpp
    )
    target_link_libraries(opallock_sync_tests
        PRIVATE
            opallock_common
            opallock_warnings
    )

    add_executable(opallock_concurrent_index_tests
        tests/concurrent_index_tests.cpp
    )
    target_link_libraries(opallock_concurrent_index_tests
        PRIVATE
            opallock_common
            opallock_warnings
    )

    add_executable(opallock_hybrid_sync_tests
        tests/hybrid_sync_tests.cpp
    )
    target_link_libraries(opallock_hybrid_sync_tests
        PRIVATE
            opallock_common
            opallock_warnings
    )

    add_test(
        NAME OpalLock.FoundationTests
        COMMAND opallock_foundation_tests --config "${CMAKE_CURRENT_SOURCE_DIR}/config/experiments.yaml"
    )
    add_test(
        NAME OpalLock.BPlusTreeTests
        COMMAND opallock_bptree_tests
    )
    add_test(
        NAME OpalLock.SynchronizationTests
        COMMAND opallock_sync_tests
    )
    add_test(
        NAME OpalLock.ConcurrentIndexTests
        COMMAND opallock_concurrent_index_tests
    )
    add_test(
        NAME OpalLock.HybridSyncTests
        COMMAND opallock_hybrid_sync_tests
    )
    add_test(
        NAME OpalLock.CliStartupAndConfigValidation
        COMMAND opallock_bench --config "${CMAKE_CURRENT_SOURCE_DIR}/config/experiments.yaml" --validate-only
    )
endif()
