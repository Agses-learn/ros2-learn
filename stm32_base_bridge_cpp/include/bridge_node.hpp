#ifndef STM32_BASE_BRIDGE_NODE_HPP
#define STM32_BASE_BRIDGE_NODE_HPP

#include <rclcpp/rclcpp.hpp>

#include <string>
#include <chrono>
#include <cstdint>

#include "serial_manager.hpp"
#include "telemetry_parser.hpp"
#include "connection_manager.hpp"
#include "command_gate.hpp"

// BridgeNode 统一配置结构体
struct BridgeConfig
{
    // 串口参数
    std::string port{"/dev/stm32_motor"};
    int64_t baudrate{115200};

    // Topic 参数
    std::string cmd_vel_topic{"/cmd_vel"};
    std::string odom_topic{"/odom/unfiltered"};
    std::string imu_topic{"/imu/data"};

    // 通信及速度控制参数
    double cmd_timeout{0.2};
    double telemetry_timeout{0.5};
    double reconnect_interval{1.0};
    double command_rate{20.0};
    double max_linear{0.5};
    double max_angular{3.0};

    // 坐标系参数
    std::string odom_frame{"odom"};
    std::string base_frame{"base_footprint"};
    std::string imu_frame{"imu_link"};

    // 传感器方差参数
    double odom_vx_variance{0.01};
    double odom_vy_variance{0.05};
    double odom_wz_variance{0.04};
    double gyro_variance{0.0004};
    double accel_variance{0.04};
};

class BridgeNode : public rclcpp::Node
{
public:
    BridgeNode();

private:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    // 参数管理
    void load_parameters();

    void validate_parameters() const;

    CommandGateConfig make_gate_config() const;

    // 统一配置
    BridgeConfig config_;

    // 核心业务模块
    SerialManager serial_;

    TelemetryParser parser_;

    ConnectionManager connection_;

    CommandGate gate_;
};

#endif