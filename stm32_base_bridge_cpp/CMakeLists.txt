cmake_minimum_required(VERSION 3.16)

project(stm32_base_bridge_cpp LANGUAGES CXX)

# ==============================
# 1. C++ 标准配置
# ==============================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ==============================
# 2. ROS 2 依赖
# ==============================

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(nav_msgs REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(diagnostic_msgs REQUIRED)
find_package(rcl_interfaces REQUIRED)
# ==============================
# 3. 独立 C++ 核心业务库
# ==============================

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

# ==============================
# 4. ROS 2 BridgeNode 可执行文件
# ==============================

add_executable(bridge_node
    src/main.cpp
    src/bridge_node.cpp
)

target_link_libraries(bridge_node
    stm32_bridge_core
)

ament_target_dependencies(bridge_node
    rclcpp
    geometry_msgs
    nav_msgs
    sensor_msgs
    diagnostic_msgs
    rcl_interfaces
)

target_compile_options(bridge_node PRIVATE
    -Wall
    -Wextra
)

# ==============================
# 5. 安装可执行文件
# ==============================

install(
    TARGETS bridge_node
    DESTINATION lib/${PROJECT_NAME}
)

# ==============================
# 6. 安装配置文件
# ==============================

install(
    DIRECTORY config/
    DESTINATION share/${PROJECT_NAME}/config
)

# ==============================
# 7. 注册 ROS 2 功能包
# ==============================

ament_package()