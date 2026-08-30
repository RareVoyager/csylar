# 收集文件
file(GLOB_RECURSE APPLICATION_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB_RECURSE APPLICATION_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

# TODO: 添加制作动态库的选项

# 制作静态库
add_library(RareVoyagerLib
    STATIC
    ${APPLICATION_SOURCES}
    ${APPLICATION_HEADERS}
)

# 添加链接头文件
target_include_directories(RareVoyagerLib
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_include_directories(RareVoyagerLib
    PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}"
)

# 寻找三方库 yaml-cpp
find_package(yaml-cpp REQUIRED CONFIG)

# 链接
target_link_libraries(RareVoyagerLib PUBLIC
        yaml-cpp
)

