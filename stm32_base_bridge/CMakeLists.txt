cmake_minimum_required(VERSION 3.16)

project(stm32_base_bridge_cpp LANGUAGES CXX)

# ========================================
# 1. C++ 编译标准
# ========================================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 查找线程库
find_package(Threads REQUIRED)

# ========================================
# 2. 核心业务静态库
# ========================================

add_library(stm32_bridge_core STATIC
    src/protocol.cpp
    src/telemetry_parser.cpp
    src/serial_manager.cpp
    src/connection_manager.cpp
    src/command_gate.cpp
)

target_include_directories(stm32_bridge_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_options(stm32_bridge_core PRIVATE
    -Wall
    -Wextra
)

# ========================================
# 3. 公共测试数据静态库
# ========================================

add_library(test_fixture STATIC
    test/test_fixture.cpp
)

target_include_directories(test_fixture PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/test
)

target_link_libraries(test_fixture PUBLIC
    stm32_bridge_core
)

target_compile_options(test_fixture PRIVATE
    -Wall
    -Wextra
)

# ========================================
# 4. TelemetryParser 测试
# ========================================

add_executable(test_parser
    test/test_telemetry_parser.cpp
)

target_link_libraries(test_parser PRIVATE
    stm32_bridge_core
    test_fixture
)

# ========================================
# 5. SerialManager 测试
# ========================================

add_executable(test_serial_manager
    test/test_serial_manager.cpp
)

target_link_libraries(test_serial_manager PRIVATE
    stm32_bridge_core
    Threads::Threads
    util
)

# ========================================
# 6. ConnectionManager 测试
# ========================================

add_executable(test_connection_manager
    test/test_connection_manager.cpp
)

target_link_libraries(test_connection_manager PRIVATE
    stm32_bridge_core
)

# ========================================
# 7. CommandGate 测试
# ========================================

add_executable(test_command_gate
    test/test_command_gate.cpp
)

target_link_libraries(test_command_gate PRIVATE
    stm32_bridge_core
)

# ========================================
# 8. 多模块集成测试
# ========================================

add_executable(test_integration
    test/test_integration.cpp
)

target_link_libraries(test_integration PRIVATE
    stm32_bridge_core
    test_fixture
    Threads::Threads
    util
)

# ========================================
# 9. 串口压力测试
# ========================================

add_executable(test_serial_stress
    test/test_serial_stress.cpp
)

target_link_libraries(test_serial_stress PRIVATE
    stm32_bridge_core
    test_fixture
    Threads::Threads
    util
)

# ========================================
# 10. 统一配置测试程序编译选项
# ========================================

foreach(target
    test_parser
    test_serial_manager
    test_connection_manager
    test_command_gate
    test_integration
    test_serial_stress
)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -UNDEBUG
    )
endforeach()

# ========================================
# 11. CTest 测试管理
# ========================================

enable_testing()

add_test(
    NAME telemetry_parser_test
    COMMAND test_parser
)

add_test(
    NAME serial_manager_test
    COMMAND test_serial_manager
)

add_test(
    NAME connection_manager_test
    COMMAND test_connection_manager
)

add_test(
    NAME command_gate_test
    COMMAND test_command_gate
)

add_test(
    NAME integration_test
    COMMAND test_integration
)

add_test(
    NAME serial_stress_test
    COMMAND test_serial_stress
)

# ========================================
# 12. 测试超时保护
# ========================================

set_tests_properties(
    telemetry_parser_test
    serial_manager_test
    connection_manager_test
    command_gate_test
    integration_test

    PROPERTIES TIMEOUT 10
)

set_tests_properties(
    serial_stress_test

    PROPERTIES TIMEOUT 30
)