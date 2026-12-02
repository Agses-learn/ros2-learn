cmake_minimum_required(VERSION 3.16)

project(stm32_base_bridge_cpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(stm32_protocol STATIC
    src/protocol.cpp
    src/telemetry_parser.cpp
)

target_include_directories(stm32_protocol PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(stm32_protocol PRIVATE
    -Wall
    -Wextra
)

add_executable(test_parser
    test/test_fixture.cpp
    test/test_telemetry_parser.cpp
)

target_include_directories(test_parser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/test
)

target_compile_options(test_parser PRIVATE
    -Wall
    -Wextra
)

target_link_libraries(test_parser PRIVATE
    stm32_protocol
)

enable_testing()

add_test(
    NAME telemetry_parser_test
    COMMAND test_parser
)
