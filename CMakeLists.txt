# set minimum cmake version
cmake_minimum_required(VERSION 3.5)

# project name and language
project(ebook)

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

# git version
add_custom_target(gitversion
  COMMAND rm -f "${PROJECT_SOURCE_DIR}/EBookGitVersion.h"
  COMMAND ${CMAKE_COMMAND}
  -Dinput_dir="${PROJECT_SOURCE_DIR}/cmake"
  -Doutput_dir="${PROJECT_SOURCE_DIR}/include"
  -P "${PROJECT_SOURCE_DIR}/cmake/gitversion.cmake"
)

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

include_directories(${RKAUTH_HEAD_PATH})

# rga
set(RGA_HEAD_PATH ${CMAKE_SOURCE_DIR}/lib/rga/include)
set(RGA_LIB_PATH ${CMAKE_SOURCE_DIR}/lib/rga)

if(CMAKE_SYSTEM_NAME STREQUAL "Android")
  set(RGA_LIB ${RGA_LIB_PATH}/${CMAKE_SYSTEM_NAME}/${CMAKE_ANDROID_ARCH_ABI}/librga.a)
else()
  set(RGA_LIB ${RGA_LIB_PATH}/${CMAKE_SYSTEM_NAME}/${LIB_ARCH}/librga.a)
endif()

include_directories(${RGA_HEAD_PATH})

# rkcfa
set(RKCFA_HEAD_PATH ${CMAKE_SOURCE_DIR}/lib/rkcfa/include)
set(RKCFA_LIB_PATH ${CMAKE_SOURCE_DIR}/lib/rkcfa)

if(CMAKE_SYSTEM_NAME STREQUAL "Android")
  set(RKCFA_LIB ${RKCFA_LIB_PATH}/${CMAKE_SYSTEM_NAME}/${CMAKE_ANDROID_ARCH_ABI}/librkcfa.so)
else()
  set(RKCFA_LIB ${RKCFA_LIB_PATH}/${CMAKE_SYSTEM_NAME}/${LIB_ARCH}/librkcfa.so)
endif()

include_directories(${RKCFA_HEAD_PATH})

include_directories(
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/allocator/include)

set(ebook_SRCS
  src/EBookApi.cpp
  src/EBook.cpp
  src/EBookCtx.cpp
  src/EBookImage.cpp
  src/EBookBackend/EBookBackend.cpp
  src/EBookBackend/EBookCvtCommit.cpp
  src/sw-sync/sync.c
  src/utils/autolock.cpp
  src/utils/EBookDebug.cpp
  src/utils/worker.cpp
  src/utils/android_utils.cpp
  src/utils/drm_utils.cpp
  src/utils/utils.cpp
  src/utils/Log.cpp
  src/utils/Effect.cpp
)

add_library(ebook SHARED ${ebook_SRCS})
target_link_libraries(ebook
  ${RGA_LIB}
  ${RKCFA_LIB}
  allocator
  dl
)

target_link_libraries(ebook dl m)
add_dependencies(ebook gitversion)

if(ANDROID)
  target_link_libraries(ebook log z)
else()
  target_link_libraries(ebook pthread)
endif()

set_target_properties(ebook PROPERTIES LINK_FLAGS  -Wl,--no-undefined,--version-script,${CMAKE_SOURCE_DIR}/libebook_cpp_export.map)

add_subdirectory(allocator)
# add_subdirectory(tests)
add_subdirectory(examples/ebook-demo)


if(CMAKE_SYSTEM_NAME STREQUAL "Android")
  INSTALL(TARGETS ebook DESTINATION lib/${CMAKE_SYSTEM_NAME}/${TARGET_SOC}/${CMAKE_ANDROID_ARCH_ABI})
else()
  INSTALL(TARGETS ebook DESTINATION lib/${CMAKE_SYSTEM_NAME}/${TARGET_SOC}/${LIB_ARCH})
endif()


set(INSTALL_HEAD_PATH lib/${CMAKE_SYSTEM_NAME}/${TARGET_SOC}/include)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/EBookApi.h DESTINATION ${INSTALL_HEAD_PATH})
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/EBookType.h DESTINATION ${INSTALL_HEAD_PATH})
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/EBookImage.h DESTINATION ${INSTALL_HEAD_PATH})
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/EBookVersion.h DESTINATION ${INSTALL_HEAD_PATH})
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/EBookGitVersion.h DESTINATION ${INSTALL_HEAD_PATH})
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/sw-sync/sync/sync.h DESTINATION ${INSTALL_HEAD_PATH}/sw-sync/sync)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/sw-sync/ndk/sync.h DESTINATION ${INSTALL_HEAD_PATH}/sw-sync/ndk)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/sw-sync/android/sync.h DESTINATION ${INSTALL_HEAD_PATH}/sw-sync/android)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/sw-sync/sw_sync.h DESTINATION ${INSTALL_HEAD_PATH}/sw-sync)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/sw-sync/linux/sync_file.h DESTINATION ${INSTALL_HEAD_PATH}/sw-sync)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/include/utils/autofd.h DESTINATION ${INSTALL_HEAD_PATH}/utils)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/allocator/include/allocator/EBookAllocator.h DESTINATION ${INSTALL_HEAD_PATH}/allocator)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/allocator/include/buffer/EBookBuffer.h DESTINATION ${INSTALL_HEAD_PATH}/buffer)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/allocator/include/buffer/drm_fourcc.h DESTINATION ${INSTALL_HEAD_PATH}/buffer)
INSTALL(FILES ${CMAKE_SOURCE_DIR}/allocator/include/buffer/drm_utils.h DESTINATION ${INSTALL_HEAD_PATH}/buffer)