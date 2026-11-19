# 递归收集源文件 以及 头文件
file(GLOB_RECURSE APPLICATION_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cc")
file(GLOB_RECURSE APPLICATION_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

# Uri is authored in Ragel. Generate its C++ translation unit so it is linked
# into librare along with the ordinary .cc sources.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/sylar.cmake")
ragelmaker(src/uri.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")
ragelmaker(src/http/http11_parser.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")
ragelmaker(src/http/httpclient_parser.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")

project(rare)
# TODO: 添加制作动态库的选项

# 制作静态库
add_library(${PROJECT_NAME}
    STATIC
    ${APPLICATION_SOURCES}
    ${APPLICATION_HEADERS}
)

# 添加链接头文件
target_include_directories(${PROJECT_NAME}
    PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
# CMAKE_CURRENT_BINARY_DIR 当前 CMakeLists.txt 对应的构建目录
target_include_directories(${PROJECT_NAME}
    PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/include"
)

# 寻找三方库 yaml-cpp
find_package(yaml-cpp REQUIRED CONFIG)
if(NOT TARGET yaml-cpp::yaml-cpp AND TARGET yaml-cpp)
    add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
endif()

find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(jsoncpp REQUIRED)
find_package(Protobuf REQUIRED)
find_package(SQLite3 REQUIRED)

# 链接
target_link_libraries(${PROJECT_NAME} PUBLIC
        yaml-cpp::yaml-cpp
        OpenSSL::SSL
        OpenSSL::Crypto
        ZLIB::ZLIB
        JsonCpp::JsonCpp
        protobuf::libprotobuf
        SQLite::SQLite3
        mysqlclient
)
