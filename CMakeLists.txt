cmake_minimum_required(VERSION 3.20)
project(hot-potatoes LANGUAGES CXX)

find_package(Threads REQUIRED)
add_library(hot-potatoes INTERFACE)
target_include_directories(hot-potatoes INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(hot-potatoes INTERFACE cxx_std_23)
target_link_libraries(hot-potatoes INTERFACE Threads::Threads)

include(CTest)
if(BUILD_TESTING)
    find_package(Catch2 3 CONFIG REQUIRED)
    add_executable(hot-potatoes-tests tests.cpp)
    target_link_libraries(hot-potatoes-tests PRIVATE hot-potatoes Catch2::Catch2WithMain)

    include(Catch)
    catch_discover_tests(hot-potatoes-tests PROPERTIES TIMEOUT 10)
endif()

add_executable(hot-potatoes-benchmark-throughput benchmark_throughput.cpp)
target_link_libraries(hot-potatoes-benchmark-throughput PRIVATE hot-potatoes)

add_executable(hot-potatoes-benchmark-latency benchmark_latency.cpp)
target_link_libraries(hot-potatoes-benchmark-latency PRIVATE hot-potatoes)
