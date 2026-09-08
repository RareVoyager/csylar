include(../cmake/utils.cmake)
include(../cmake/sylar.cmake)

add_example_executable(logger_example logger/logger_example.cpp)
force_redefine_file_macro_for_sources(logger_example)
add_example_executable(config_example config/config_example.cpp)
add_example_executable(yaml_example config/yaml_example.cpp)
add_example_executable(thread_example thread/thread_example.cpp)
add_example_executable(fiber_example thread/fiber_example.cpp)
add_example_executable(e_assert utils/utils.cc)
add_example_executable(scheduler_example thread/scheduler_example.cc)
add_example_executable(scheduler_e thread/scheduler_e.cc)
add_example_executable(test_iomanager thread/test_iomanager.cc)
add_example_executable(test_timer thread/test_timer.cc)


add_executable(context_test test.cc)
