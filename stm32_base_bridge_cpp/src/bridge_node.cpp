#include "bridge_node.hpp"

#include <cmath>
#include <stdexcept>
#include <rcl_interfaces/msg/parameter_descriptor.hpp>

// ====================================
// 1. 节点构造函数
// ====================================

BridgeNode::BridgeNode()
    : rclcpp::Node("stm32_base_bridge")
{
    // 读取 ROS 2 参数
    load_parameters();

    // 检查参数是否合法
    validate_parameters();

    // 根据参数初始化 CommandGate
    gate_ = CommandGate(make_gate_config());

    RCLCPP_INFO(
        get_logger(),
        "STM32 C++ BridgeNode initialized"
    );

    RCLCPP_INFO(
        get_logger(),
        "Port: %s, baudrate: %lld",
        config_.port.c_str(),
        static_cast<long long>(config_.baudrate)
    );

    RCLCPP_INFO(
        get_logger(),
        "Command timeout: %.3f s",
        config_.cmd_timeout
    );

    RCLCPP_INFO(
        get_logger(),
        "Velocity limits: %.3f m/s, %.3f rad/s",
        config_.max_linear,
        config_.max_angular
    );
}

// ====================================
// 2. 声明并读取 ROS 2 参数
// ====================================

void BridgeNode::load_parameters()
{
    // 本阶段只允许启动时配置参数
    rcl_interfaces::msg::ParameterDescriptor descriptor;
    descriptor.read_only = true;

    // 串口参数
    config_.port = declare_parameter<std::string>(
        "port", config_.port, descriptor
    );

    config_.baudrate = declare_parameter<int64_t>(
        "baudrate", config_.baudrate, descriptor
    );

    // Topic 参数
    config_.cmd_vel_topic =
        declare_parameter<std::string>(
            "cmd_vel_topic",
            config_.cmd_vel_topic,
            descriptor
        );

    config_.odom_topic =
        declare_parameter<std::string>(
            "odom_topic",
            config_.odom_topic,
            descriptor
        );

    config_.imu_topic =
        declare_parameter<std::string>(
            "imu_topic",
            config_.imu_topic,
            descriptor
        );

    // 通信及控制参数
    config_.cmd_timeout = declare_parameter<double>(
        "cmd_timeout", config_.cmd_timeout, descriptor
    );

    config_.telemetry_timeout =
        declare_parameter<double>(
            "telemetry_timeout",
            config_.telemetry_timeout,
            descriptor
        );

    config_.reconnect_interval =
        declare_parameter<double>(
            "reconnect_interval",
            config_.reconnect_interval,
            descriptor
        );

    config_.command_rate = declare_parameter<double>(
        "command_rate", config_.command_rate, descriptor
    );

    config_.max_linear = declare_parameter<double>(
        "max_linear", config_.max_linear, descriptor
    );

    config_.max_angular = declare_parameter<double>(
        "max_angular", config_.max_angular, descriptor
    );

    // 坐标系参数
    config_.odom_frame = declare_parameter<std::string>(
        "odom_frame", config_.odom_frame, descriptor
    );

    config_.base_frame = declare_parameter<std::string>(
        "base_frame", config_.base_frame, descriptor
    );

    config_.imu_frame = declare_parameter<std::string>(
        "imu_frame", config_.imu_frame, descriptor
    );

    // 方差参数
    config_.odom_vx_variance = declare_parameter<double>(
        "odom_vx_variance",
        config_.odom_vx_variance,
        descriptor
    );

    config_.odom_vy_variance = declare_parameter<double>(
        "odom_vy_variance",
        config_.odom_vy_variance,
        descriptor
    );

    config_.odom_wz_variance = declare_parameter<double>(
        "odom_wz_variance",
        config_.odom_wz_variance,
        descriptor
    );

    config_.gyro_variance = declare_parameter<double>(
        "gyro_variance", config_.gyro_variance, descriptor
    );

    config_.accel_variance = declare_parameter<double>(
        "accel_variance", config_.accel_variance, descriptor
    );
}

// ====================================
// 3. 参数合法性检查
// ====================================

void BridgeNode::validate_parameters() const
{
    // 检查参数是否为有限正数
    auto require_positive =
        [](double value, const std::string& name)
    {
        if (!std::isfinite(value) || value <= 0.0)
        {
            throw std::invalid_argument(
                name + " must be finite and positive"
            );
        }
    };

    require_positive(
        config_.cmd_timeout, "cmd_timeout"
    );

    require_positive(
        config_.telemetry_timeout, "telemetry_timeout"
    );

    require_positive(
        config_.reconnect_interval, "reconnect_interval"
    );

    require_positive(
        config_.command_rate, "command_rate"
    );

    require_positive(
        config_.max_linear, "max_linear"
    );

    require_positive(
        config_.max_angular, "max_angular"
    );

    require_positive(
        config_.odom_vx_variance, "odom_vx_variance"
    );

    require_positive(
        config_.odom_vy_variance, "odom_vy_variance"
    );

    require_positive(
        config_.odom_wz_variance, "odom_wz_variance"
    );

    require_positive(
        config_.gyro_variance, "gyro_variance"
    );

    require_positive(
        config_.accel_variance, "accel_variance"
    );

    // 当前 STM32 固件固定使用115200波特率
    if (config_.baudrate != 115200)
    {
        throw std::invalid_argument(
            "STM32 requires 115200 baud"
        );
    }

    // 控制指令发送频率范围
    if (config_.command_rate < 10.0 ||
        config_.command_rate > 50.0)
    {
        throw std::invalid_argument(
            "command_rate must be 10..50 Hz"
        );
    }

    // 指令超时时间范围
    if (config_.cmd_timeout < 0.001 ||
        config_.cmd_timeout > 0.3)
    {
        throw std::invalid_argument(
            "cmd_timeout must be 0.001..0.3 s"
        );
    }

    // 不能超过 STM32 支持的速度上限
    if (config_.max_linear > 0.5 ||
        config_.max_angular > 3.0)
    {
        throw std::invalid_argument(
            "Host limits must not exceed STM32 limits"
        );
    }
}

// ====================================
// 4. 转换 CommandGate 配置
// ====================================

CommandGateConfig BridgeNode::make_gate_config() const
{
    CommandGateConfig gate_config;

    gate_config.timeout = std::chrono::duration_cast<
        std::chrono::milliseconds
    >(
        std::chrono::duration<double>(
            config_.cmd_timeout
        )
    );

    gate_config.max_linear = config_.max_linear;

    gate_config.max_angular = config_.max_angular;

    return gate_config;
}