cmake_minimum_required(VERSION 3.22)
project(RareVoyager)

# set(CMAKE_CXX_FLAGS "-Wno-macro-redefined")

include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


include(CTest)

add_subdirectory(csylar)
add_subdirectory(example)