include_directories(${CMAKE_SOURCE_DIR})
include(../cmake/utils.cmake)
include(../cmake/sylar.cmake)

set(EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR}/bin)
add_example_executable(test_logger test_logger.cc)
force_redefine_file_macro_for_sources(test_logger)
add_example_executable(test_config test_config.cc)
add_example_executable(test_yaml test_yaml.cc)
add_example_executable(test_thread test_thread.cc)
add_example_executable(test_fiber test_fiber.cc)
add_example_executable(test_utils test_utils.cc)
add_example_executable(test_scheduler test_scheduler.cc)
add_example_executable(test_scheduler_e test_scheduler_e.cc)
add_example_executable(test_iomanager test_iomanager.cc)
add_example_executable(test_timer test_timer.cc)
add_example_executable(test_timer_fiber test_timer_fiber.cc)
add_example_executable(test_address1 test_address1.cc)
add_example_executable(test_socket test_socket.cc)
add_example_executable(test_bytearray test_bytearray.cc)
add_example_executable(test_uri test_uri.cc)
add_example_executable(test_daemon test_daemon.cc)
add_example_executable(test_http test_http.cc)
add_example_executable(test_http_server test_http_server.cc)
add_example_executable(test_http_parser test_http_parser.cc)
add_example_executable(test_http_connection test_http_connection.cc)
add_example_executable(test_timer_event_demo test_timer_event_demo.cc)
add_example_executable(test_ws_client test_ws_client.cc)
add_example_executable(test_ws_server test_ws_server.cc)
add_example_executable(test_sqlite3 test_sqlite3.cc)
add_example_executable(test_mysql test_mysql.cc)
add_example_executable(test_mutex test_mutex.cc)
add_example_executable(test_orm test_orm.cc ../orm_out/test/orm/user_info.cc)
add_example_executable(test_email test_email.cc)
add_example_executable(test_redis test_redis.cc)
add_example_executable(test_ns test_ns.cc)
target_include_directories(test_ns PRIVATE ${CMAKE_SOURCE_DIR}/csylar)


add_example_executable(test_echo_server test_echo_server.cc)
add_example_executable(test_echo_server_udp test_echo_server_udp.cc)
add_example_executable(test_echo_udp_client test_echo_udp_client.cc)





add_executable(test_context test_context.cc)

if(BUILD_TESTING)
    add_test(NAME email COMMAND test_email)
    set_tests_properties(email PROPERTIES TIMEOUT 15 LABELS email)

    add_test(NAME redis COMMAND test_redis)
    set_tests_properties(redis PROPERTIES TIMEOUT 20 LABELS redis)

    add_test(NAME ns.node_registry COMMAND test_ns node_registry)
    add_test(NAME ns.protobuf_round_trip COMMAND test_ns protobuf_round_trip)
    set_tests_properties(ns.node_registry ns.protobuf_round_trip PROPERTIES TIMEOUT 10 LABELS ns)

    add_example_executable(test_address test_address.cc)

    set(address_cases
        ipv4_parse ipv4_default_port ipv4_invalid ipv4_constructor
        ipv6_parse ipv6_loopback ipv6_unspecified ipv6_invalid
        address_null address_ipv4 address_ipv6 address_unknown ip_create comparison
        lookup_ipv4 lookup_ipv6 lookup_ipv6_bare lookup_any lookup_invalid
        interfaces_wildcard interfaces_local
        unix_path unix_abstract unix_length_setter unix_limits
    )
    foreach(prefix IN ITEMS 0 1 24 31 32 33)
        foreach(operation IN ITEMS network broadcast mask)
            list(APPEND address_cases "ipv4_${operation}_${prefix}")
        endforeach()
    endforeach()
    foreach(prefix IN ITEMS 0 1 64 65 127 128 129)
        foreach(operation IN ITEMS network broadcast mask)
            list(APPEND address_cases "ipv6_${operation}_${prefix}")
        endforeach()
    endforeach()
    foreach(case IN LISTS address_cases)
        add_test(NAME "address.${case}" COMMAND test_address "${case}")
        set_tests_properties("address.${case}" PROPERTIES TIMEOUT 10 LABELS address)
    endforeach()
endif()
