cmake_minimum_required(VERSION 3.25)
project(LSM LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(LSM_BUILD_TESTS "Build the test suites" ON)
option(LSM_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Sanitizers come first so that dependencies (gtest) are instrumented too.
include(Sanitizers)
include(CompilerWarnings)
include(Dependencies)
include(Module)
include(Test)

if(LSM_BUILD_TESTS)
    enable_testing()
endif()

# Modules, in dependency order. Add each new module here.
add_subdirectory(common)
add_subdirectory(memtable)
add_subdirectory(engine)
add_subdirectory(bench)
