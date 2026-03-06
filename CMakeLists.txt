cmake_minimum_required(VERSION 3.16)

project(cpp_toolbox_datrie_ac LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DAT_AC_ENABLE_SANITIZERS "Enable ASan/UBSan for debug checks" OFF)

set(DAT_AC_SANITIZER_FLAGS "")
if (DAT_AC_ENABLE_SANITIZERS)
    set(DAT_AC_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
endif()

add_library(dat_ac STATIC
    src/double_array_aho_corasick.cpp
)

target_include_directories(dat_ac PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(dat_ac PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    ${DAT_AC_SANITIZER_FLAGS}
)

if (DAT_AC_ENABLE_SANITIZERS)
    target_link_options(dat_ac PRIVATE ${DAT_AC_SANITIZER_FLAGS})
endif()

enable_testing()

add_executable(dat_ac_tests
    tests/test_main.cpp
)
target_link_libraries(dat_ac_tests PRIVATE dat_ac)
target_compile_options(dat_ac_tests PRIVATE ${DAT_AC_SANITIZER_FLAGS})
if (DAT_AC_ENABLE_SANITIZERS)
    target_link_options(dat_ac_tests PRIVATE ${DAT_AC_SANITIZER_FLAGS})
endif()
add_test(NAME dat_ac_tests COMMAND dat_ac_tests)

add_executable(dat_ac_bench
    benchmarks/benchmark.cpp
)
target_link_libraries(dat_ac_bench PRIVATE dat_ac)
target_compile_options(dat_ac_bench PRIVATE ${DAT_AC_SANITIZER_FLAGS})
if (DAT_AC_ENABLE_SANITIZERS)
    target_link_options(dat_ac_bench PRIVATE ${DAT_AC_SANITIZER_FLAGS})
endif()

