cmake_minimum_required(VERSION 3.20)
project(lob_mm VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warning flags for our targets (not third-party submodules)
set(LOB_WARNING_FLAGS -Wall -Wextra -Wpedantic)
if(NOT MSVC)
    set(LOB_OPTIMIZE_FLAGS -O3)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-march=native" COMPILER_SUPPORTS_MARCH_NATIVE)
    if(COMPILER_SUPPORTS_MARCH_NATIVE)
        list(APPEND LOB_OPTIMIZE_FLAGS -march=native)
    endif()
endif()

# Sanitizer options
option(ENABLE_SANITY "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(ENABLE_SANITY AND NOT MSVC)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Core Library
add_library(lob_core STATIC
    src/order_book.cpp
    src/simulator.cpp
    src/avellaneda_stoikov.cpp
    src/metrics.cpp
)

target_include_directories(lob_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_options(lob_core PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})

# Fetch GoogleTest
include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
# For Windows: Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# Fetch Google Benchmark
FetchContent_Declare(
    googlebenchmark
    URL https://github.com/google/benchmark/archive/refs/tags/v1.8.3.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googlebenchmark)

# Tests executable
enable_testing()
add_executable(lob_tests
    tests/test_order_book.cpp
    tests/test_simulator.cpp
    tests/test_strategy.cpp
)
target_link_libraries(lob_tests PRIVATE lob_core gtest_main)
target_compile_options(lob_tests PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})
add_test(NAME lob_tests COMMAND lob_tests)

# Property tests (1,000,000 operations)
add_executable(lob_property_tests
    tests/test_property.cpp
)
target_link_libraries(lob_property_tests PRIVATE lob_core)
target_compile_options(lob_property_tests PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})
add_test(NAME lob_property_tests COMMAND lob_property_tests)

# Benchmarks executable
add_executable(lob_bench
    bench/bench_matching.cpp
)
target_link_libraries(lob_bench PRIVATE lob_core benchmark::benchmark)
target_compile_options(lob_bench PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})

# CLI Fuzzing harness
add_executable(lob_fuzz_cli
    src/cli_fuzz.cpp
)
target_link_libraries(lob_fuzz_cli PRIVATE lob_core)
target_compile_options(lob_fuzz_cli PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})

# Backtest executable
add_executable(lob_backtest
    src/main_backtest.cpp
)
target_link_libraries(lob_backtest PRIVATE lob_core)
target_compile_options(lob_backtest PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})

# Optional Python bindings via pybind11
option(BUILD_PYTHON_BINDINGS "Build Python pybind11 module" OFF)
if(BUILD_PYTHON_BINDINGS)
    find_package(Python3 COMPONENTS Interpreter Development REQUIRED)
    FetchContent_Declare(
        pybind11
        URL https://github.com/pybind/pybind11/archive/refs/tags/v2.12.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(pybind11)
    pybind11_add_module(lob_mm python/bindings.cpp)
    target_link_libraries(lob_mm PRIVATE lob_core)
    target_compile_options(lob_mm PRIVATE ${LOB_WARNING_FLAGS} ${LOB_OPTIMIZE_FLAGS})
endif()
