cmake_minimum_required(VERSION 3.22)
project(RareVoyager)

# 禁用第三方老旧 CMake 脚本（如 libjsoncpp-dev 的 jsoncppConfig.cmake）的弃用策略警告
set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)

# 若当前在 Conda 环境中，避免 Conda 的动态库路径干扰系统基础库搜索，防止产生安全运行时路径冲突警告
if(DEFINED ENV{CONDA_PREFIX})
    list(APPEND CMAKE_IGNORE_PREFIX_PATH "$ENV{CONDA_PREFIX}")
endif()

# 抑制重定义 __FILE__ 宏产生的编译器内置宏重定义警告
add_compile_options(
    $<$<CXX_COMPILER_ID:GNU>:-Wno-builtin-macro-redefined>
    $<$<CXX_COMPILER_ID:Clang>:-Wno-macro-redefined>
)

include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


include(CTest)

add_subdirectory(csylar)
add_subdirectory(example)