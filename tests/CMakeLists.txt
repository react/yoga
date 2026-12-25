# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# This source code is licensed under the MIT license found in the
# LICENSE file in the root directory of this source tree.


cmake_minimum_required(VERSION 3.16...3.26)
project(tests)
option(YOGA_USE_SYSTEM_GTEST "Build using system's GTest" OFF)
set(CMAKE_VERBOSE_MAKEFILE on)

include(GoogleTest)

set(YOGA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
include(${YOGA_ROOT}/cmake/project-defaults.cmake)

if(YOGA_USE_SYSTEM_GTEST)
  find_package(GTest REQUIRED)
else()
  # Fetch GTest
  include(FetchContent)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.zip
  )
  FetchContent_MakeAvailable(googletest)
endif()

add_subdirectory(${YOGA_ROOT}/yoga ${CMAKE_CURRENT_BINARY_DIR}/yoga)

file(GLOB SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/**/*.cpp)

enable_testing()

add_executable(yogatests ${SOURCES})
target_link_libraries(yogatests yogacore GTest::gtest_main)

# Compile the capture library's serializer, whose output the tests check
target_sources(yogatests PRIVATE ${YOGA_ROOT}/capture/NodeToString.cpp)
target_include_directories(yogatests PRIVATE ${YOGA_ROOT}/lib)

gtest_discover_tests(yogatests)
