cmake_minimum_required(VERSION 3.16)

project(datac_ac
    VERSION 1.0.0
    DESCRIPTION "Production-grade double-array trie Aho-Corasick automaton"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DATAC_BUILD_TESTS "Build functional test binary" ON)
option(DATAC_BUILD_BENCHMARKS "Build performance benchmark binary" ON)

add_library(datac_ac STATIC
    src/double_array_aho_corasick.cpp)

target_include_directories(datac_ac
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_compile_options(datac_ac
    PRIVATE
        -Wall
        -Wextra
        -Wpedantic)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(datac_ac PRIVATE -O3)
endif()

if(DATAC_BUILD_TESTS)
    enable_testing()

    add_executable(datac_ac_tests
        tests/test_double_array_aho_corasick.cpp)
    target_link_libraries(datac_ac_tests PRIVATE datac_ac)
    add_test(NAME datac_ac_tests COMMAND datac_ac_tests)
endif()

if(DATAC_BUILD_BENCHMARKS)
    add_executable(datac_ac_bench
        benchmarks/benchmark_double_array_aho_corasick.cpp)
    target_link_libraries(datac_ac_bench PRIVATE datac_ac)
endif()
