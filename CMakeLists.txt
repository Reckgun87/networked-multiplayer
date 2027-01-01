cmake_minimum_required(VERSION 3.20)
project(networked_multiplayer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O3 -march=native -mtune=native -flto -pthread")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -DNDEBUG")
elseif(MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /O2 /arch:AVX2 /GL /MT")
endif()

find_package(benchmark REQUIRED)
find_package(Threads REQUIRED)

add_library(net_multiplayer STATIC
    src/serialization.cpp
    src/connection.cpp
    src/server.cpp
    src/client.cpp
    src/state_sync.cpp
    src/entity.cpp
)

target_include_directories(net_multiplayer PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(net_multiplayer PUBLIC Threads::Threads)

add_executable(server_main
    src/server_main.cpp
)

target_link_libraries(server_main net_multiplayer)

add_executable(client_main
    src/client_main.cpp
)

target_link_libraries(client_main net_multiplayer)

add_executable(net_benchmark
    bench/net_benchmark.cpp
)

target_link_libraries(net_benchmark net_multiplayer benchmark::benchmark_main Threads::Threads)

add_executable(net_tests
    test/serialization_test.cpp
    test/connection_test.cpp
    test/state_sync_test.cpp
)

target_link_libraries(net_tests net_multiplayer Threads::Threads)

install(TARGETS server_main client_main RUNTIME DESTINATION bin)
install(TARGETS net_multiplayer STATIC ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)