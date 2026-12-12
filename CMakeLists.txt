cmake_minimum_required(VERSION 3.16)
project(huffzip LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Core library: everything except main(), so tests can link against it too.
add_library(hzcore src/lz77.cpp src/huffman.cpp src/codec.cpp src/archive.cpp)
target_include_directories(hzcore PUBLIC include)
if(NOT MSVC)
  target_compile_options(hzcore PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(huffzip src/main.cpp)
target_link_libraries(huffzip PRIVATE hzcore)

enable_testing()
add_executable(test_roundtrip tests/test_roundtrip.cpp)
target_link_libraries(test_roundtrip PRIVATE hzcore)
add_test(NAME roundtrip COMMAND test_roundtrip)

# cmake -B build-asan -DHZ_SANITIZE=ON   (catches memory bugs and undefined behaviour)
option(HZ_SANITIZE "Build with AddressSanitizer + UBSan" OFF)
if(HZ_SANITIZE)
  target_compile_options(hzcore PUBLIC -fsanitize=address,undefined -g)
  target_link_options(hzcore PUBLIC -fsanitize=address,undefined)
endif()
