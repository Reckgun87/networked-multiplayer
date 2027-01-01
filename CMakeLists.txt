cmake_minimum_required(VERSION 3.20)
project(networked_multiplayer VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(NET_MP_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    if(NET_MP_SANITIZE)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O1 -g -pthread -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer")
    else()
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O3 -march=native -mtune=native -flto -pthread -Wall -Wextra -Wpedantic")
    endif()
    # Tests rely on assert(); do not add -DNDEBUG in Release builds.
    set(CMAKE_CXX_FLAGS_RELEASE "-O3")
elseif(MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /O2 /arch:AVX2 /GL /MT /W4")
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

option(BUILD_BENCHMARK "Build benchmark executable" OFF)

if(BUILD_BENCHMARK)
    add_executable(net_benchmark
        bench/net_benchmark.cpp
    )
    target_link_libraries(net_benchmark net_multiplayer benchmark::benchmark_main Threads::Threads)
endif()

enable_testing()

foreach(test_name serialization_test connection_test state_sync_test)
    add_executable(${test_name} test/${test_name}.cpp)
    target_link_libraries(${test_name} net_multiplayer Threads::Threads)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

option(BUILD_INSTALL "Build install targets" OFF)

if(BUILD_INSTALL)
    set(CMAKE_INSTALL_PREFIX "/usr/local" CACHE PATH "Install path" FORCE)
    
    install(TARGETS server_main client_main RUNTIME DESTINATION bin)
    install(TARGETS net_multiplayer STATIC ARCHIVE DESTINATION lib)
    install(DIRECTORY include/ DESTINATION include)
endif()
