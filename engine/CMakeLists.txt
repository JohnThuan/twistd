cmake_minimum_required(VERSION 3.16)
project(twistd_engine CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Threads REQUIRED)

add_library(twistd_core STATIC src/cube.cpp src/twophase.cpp)
target_include_directories(twistd_core PUBLIC include)

# Shared library with a C ABI, loaded by the Python service via ctypes.
add_library(twistd_engine SHARED src/c_api.cpp)
target_link_libraries(twistd_engine PRIVATE twistd_core)

add_executable(twistd-solve tools/solve_cli.cpp)
target_link_libraries(twistd-solve PRIVATE twistd_core)

add_executable(twistd-bench tools/bench.cpp)
target_link_libraries(twistd-bench PRIVATE twistd_core Threads::Threads)

enable_testing()
add_executable(test_engine tests/test_engine.cpp)
target_link_libraries(test_engine PRIVATE twistd_core)
add_test(NAME engine COMMAND test_engine)
