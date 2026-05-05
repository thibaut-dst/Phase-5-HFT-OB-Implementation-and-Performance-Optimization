cmake_minimum_required(VERSION 3.16)
project(HFT_Phase5 LANGUAGES CXX)

# ── C++20 required for [[likely]] / [[unlikely]] ─────────────────────────────
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Compiler flags ────────────────────────────────────────────────────────────
# Release flags: full optimisation + native ISA tuning.
# Debug flags  : sanitisers for catching memory/UB issues during development.

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(COMMON_FLAGS
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wno-unused-parameter
)

set(RELEASE_FLAGS
    -O3
    -march=native
    -funroll-loops
    -ffast-math
    -DNDEBUG
)

set(DEBUG_FLAGS
    -O0
    -g3
    -fsanitize=address,undefined
)

# ── Include directories ───────────────────────────────────────────────────────
include_directories(${CMAKE_SOURCE_DIR}/include)

# ── Shared library of order-book object files ─────────────────────────────────
add_library(hft_core STATIC
    src/OrderBook.cpp
    src/OptimizedOrderBook.cpp
)
target_compile_options(hft_core PRIVATE
    ${COMMON_FLAGS}
    $<$<CONFIG:Release>:${RELEASE_FLAGS}>
    $<$<CONFIG:Debug>:${DEBUG_FLAGS}>
)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_link_options(hft_core PUBLIC -fsanitize=address,undefined)
endif()

# ── Executable helper ─────────────────────────────────────────────────────────
function(add_hft_executable name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE hft_core)
    target_compile_options(${name} PRIVATE
        ${COMMON_FLAGS}
        $<$<CONFIG:Release>:${RELEASE_FLAGS}>
        $<$<CONFIG:Debug>:${DEBUG_FLAGS}>
    )
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_link_options(${name} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

# ── Targets ───────────────────────────────────────────────────────────────────

# Interactive demo
add_hft_executable(hft_main      src/main.cpp)

# Full multi-scale benchmark (writes results/benchmark.csv)
add_hft_executable(hft_benchmark src/Benchmark.cpp)

# Unit test suite
add_hft_executable(hft_tests     test/test_orderbook.cpp)

# Stress test suite
add_hft_executable(hft_stress    test/stress_test.cpp)

# ── Convenience target: run all tests ────────────────────────────────────────
add_custom_target(run_tests
    COMMAND hft_tests
    COMMAND hft_stress
    DEPENDS hft_tests hft_stress
    COMMENT "Running unit tests and stress tests"
)

# ── Print build summary ───────────────────────────────────────────────────────
message(STATUS "Build type : ${CMAKE_BUILD_TYPE}")
message(STATUS "Compiler   : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Targets    : hft_main  hft_benchmark  hft_tests  hft_stress")
