cmake_minimum_required(VERSION 3.25)
project(specflow VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SPECFLOW_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

add_library(specflow_core STATIC
    src/source.cpp
    src/units.cpp
    src/lexer.cpp
    src/ast.cpp
    src/parser.cpp
    src/typecheck.cpp
    src/ir.cpp
    src/vm.cpp
)

target_include_directories(specflow_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(specflow_core PUBLIC
    -Wall -Wextra -Wpedantic
)

if(SPECFLOW_ENABLE_SANITIZERS)
    target_compile_options(specflow_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(specflow_core PUBLIC -fsanitize=address,undefined)
endif()

add_executable(specflow src/main.cpp)
target_link_libraries(specflow PRIVATE specflow_core)

add_executable(specflow_bench benchmarks/bench_main.cpp)
target_link_libraries(specflow_bench PRIVATE specflow_core)

enable_testing()

add_executable(test_compiler tests/test_compiler.cpp)
target_link_libraries(test_compiler PRIVATE specflow_core)
add_test(NAME test_compiler COMMAND test_compiler)

add_executable(test_ir_vm tests/test_ir_vm.cpp)
target_link_libraries(test_ir_vm PRIVATE specflow_core)
target_compile_definitions(test_ir_vm PRIVATE SPECFLOW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME test_ir_vm COMMAND test_ir_vm)

add_executable(test_fuzzer tests/test_fuzzer.cpp)
target_link_libraries(test_fuzzer PRIVATE specflow_core)
add_test(NAME test_fuzzer COMMAND test_fuzzer)
