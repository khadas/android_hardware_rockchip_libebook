# set minimum cmake version
cmake_minimum_required(VERSION 3.5)

# project name and language
project(allocator)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++14 -O2")

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(ENABLE_ASAN)
  message(STATUS "BUILD WITH ADDRESS SANTITIZE")
  set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -fno-omit-frame-pointer -fsanitize=address")
  set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -fno-omit-frame-pointer -fsanitize=address")
  set(CMAKE_LINKER_FLAGS_DEBUG "${CMAKE_LINKER_FLAGS_DEBUG} -fno-omit-frame-pointer -fsanitize=address")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Android")
else()
  if(CMAKE_C_COMPILER MATCHES "aarch64")
    set(LIB_ARCH aarch64)
  else()
    set(LIB_ARCH armhf)
  endif()
endif()

message(STATUS "Build for soc: ${TARGET_SOC}")

if(TARGET_SOC STREQUAL "rk356x")
  add_definitions(-DENABLE_RK3566)
elseif(TARGET_SOC STREQUAL "rk3588")
  add_definitions(-DENABLE_RK3588)
elseif(TARGET_SOC STREQUAL "rk3576")
    add_definitions(-DENABLE_RK3576)
else()
  message(FATAL_ERROR "TARGET_SOC is not set, ref value: rk356x or rk3588")
endif()

include_directories(
  ${CMAKE_CURRENT_SOURCE_DIR}/include)

set(alloctor_SRCS
  src/allocator/EBookAllocator.cpp
  src/allocator/ion.c
  src/buffer/EBookBuffer.cpp
  src/buffer/EBookBufferQueue.cpp
)

add_library(allocator STATIC ${alloctor_SRCS})

target_link_libraries(allocator -Wl,--whole-archive ${RKAUTH_LIB} -Wl,--no-whole-archive dl m)

if(ANDROID)
  target_link_libraries(allocator log z)
else()
  target_link_libraries(allocator pthread)
endif()
