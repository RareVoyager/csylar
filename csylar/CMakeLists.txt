list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../cmake")

# 递归收集源文件 以及 头文件
file(GLOB_RECURSE APPLICATION_SOURCES CONFIGURE_DEPENDS 
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)

file(GLOB_RECURSE APPLICATION_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

# Exclude orm.cc and main.cc from librare because they define main()
list(FILTER APPLICATION_SOURCES EXCLUDE REGEX ".*/orm/orm\.cc$")
list(FILTER APPLICATION_SOURCES EXCLUDE REGEX ".*/src/main\.cc$")

# Uri is authored in Ragel. Generate its C++ translation unit so it is linked
# into librare along with the ordinary .cc sources.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/sylar.cmake")
ragelmaker(src/uri.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")
ragelmaker(src/http/http11_parser.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")
ragelmaker(src/http/httpclient_parser.rl APPLICATION_SOURCES "${CMAKE_CURRENT_BINARY_DIR}")

project(rare)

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
find_package(tinyxml2 REQUIRED)
find_package(hiredis-vip REQUIRED)
find_library(LIBEVENT_LIB NAMES event PATHS /usr/local/lib /usr/lib/x86_64-linux-gnu REQUIRED)
find_library(ZOOKEEPER_LIB NAMES zookeeper_mt PATHS /usr/local/lib /usr/lib/x86_64-linux-gnu REQUIRED)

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
        tinyxml2::tinyxml2
        hiredis-vip::hiredis-vip
        ${LIBEVENT_LIB}
        ${ZOOKEEPER_LIB}
)

# orm code generator executable
add_executable(orm src/orm/orm.cc)
target_link_libraries(orm PRIVATE ${PROJECT_NAME} tinyxml2::tinyxml2)
set_target_properties(orm PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
