cmake_minimum_required(VERSION 3.16)
project(dat_ac VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Aggressive optimisation for release builds
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native")

# Header-only library target
add_library(dat_ac INTERFACE)
target_include_directories(dat_ac INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# ── Functional tests ──────────────────────────────────────────────────
enable_testing()

add_executable(test_functional tests/test_functional.cpp)
target_link_libraries(test_functional PRIVATE dat_ac)
target_compile_options(test_functional PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME functional COMMAND test_functional)

# ── Performance benchmark ─────────────────────────────────────────────
add_executable(bench_performance bench/bench_performance.cpp)
target_link_libraries(bench_performance PRIVATE dat_ac)
target_compile_options(bench_performance PRIVATE -Wall -Wextra -O3 -march=native)
