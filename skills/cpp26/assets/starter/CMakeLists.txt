cmake_minimum_required(VERSION 4.4...4.4)

# Experimental import-std identifiers are versioned by CMake, not universal constants.
# Verified against Kitware/CMake v4.4.4 Help/dev/experimental.rst.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
  message(FATAL_ERROR "This template verifies CMake 4.4.x. Check the import-std gate for your CMake version before updating this guard.")
endif()
set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "f35a9ac6-8463-4d38-8eec-5d6008153e7d")
project(cppe_demo VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16.1)
  message(FATAL_ERROR "Use GCC 16.1 or newer, preferably the newest release/trunk with the required capabilities. This profile never downgrades C++.")
endif()
if(NOT CMAKE_GENERATOR STREQUAL "Ninja")
  message(FATAL_ERROR "Select -G Ninja; this profile uses CMake module dependency scanning.")
endif()
if(NOT 26 IN_LIST CMAKE_CXX_COMPILER_IMPORT_STD)
  message(FATAL_ERROR "This compiler/libstdc++ installation does not advertise C++26 import std. Inspect libstdc++.modules.json and run cppe doctor.")
endif()

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_MODULE_STD ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CPPE_FEATURE_FLAGS "" CACHE STRING "Verified GCC feature flags; applied to every module producer/consumer")
option(CPPE_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

# Apply feature flags before any application targets (including std module generation).
foreach(feature_flag IN LISTS CPPE_FEATURE_FLAGS)
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:${feature_flag}>")
endforeach()
add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
if(CPPE_SANITIZE)
  if(WIN32)
    message(FATAL_ERROR "The sanitizer profile is verified on Linux GCC. Use Linux or configure a separate supported sanitizer toolchain.")
  endif()
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(cppe_demo_core)
target_sources(cppe_demo_core
  PUBLIC FILE_SET CXX_MODULES FILES src/total.cppm
  PRIVATE src/total.cpp)

# Required for print/contracts by some libstdc++ packages, including MinGW MSVCRT.
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libstdc++exp.a
  OUTPUT_VARIABLE CPPE_STDCXXEXP OUTPUT_STRIP_TRAILING_WHITESPACE)
if(EXISTS "${CPPE_STDCXXEXP}")
  target_link_libraries(cppe_demo_core PUBLIC "${CPPE_STDCXXEXP}")
endif()

add_executable(cppe_demo src/main.cpp)
target_link_libraries(cppe_demo PRIVATE cppe_demo_core)

enable_testing()
add_executable(cppe_demo_tests tests/total_test.cpp)
target_link_libraries(cppe_demo_tests PRIVATE cppe_demo_core)
add_test(NAME total_behavior COMMAND cppe_demo_tests)
add_test(NAME cli_smoke COMMAND cppe_demo 10 20 -5)
set_tests_properties(cli_smoke PROPERTIES PASS_REGULAR_EXPRESSION "total=25")
add_test(NAME cli_bad_input COMMAND cppe_demo 12oops)
set_tests_properties(cli_bad_input PROPERTIES WILL_FAIL TRUE)

# CPPE_FEATURE_TESTS
