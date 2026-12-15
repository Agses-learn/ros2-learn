#include "bridge_node.hpp"

#include <cmath>
#include <stdexcept>
#include <rcl_interfaces/msg/parameter_descriptor.hpp>
#include <functional>
#include <diagnostic_msgs/msg/diagnostic_status.hpp>
#include <limits>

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

    connection_ = ConnectionConfig(make_connection_config());

    // 初始化 ROS 2 通信接口
    setup_interfaces();

    setup_timers();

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
    // ConnectionManager 使用整数毫秒，
    // 此处采用保守的可转换范围。
    const double max_seconds =
        static_cast<double>(
            std::numeric_limits<int32_t>::max()
        ) / 1000.0;

    if (config_.telemetry_timeout < 0.001 ||
        config_.telemetry_timeout > max_seconds)
    {
        throw std::invalid_argument(
            "Invalid telemetry_timeout range"
        );
    }

    if (config_.reconnect_interval < 0.001 ||
        config_.reconnect_interval > max_seconds)
    {
        throw std::invalid_argument(
            "Invalid reconnect_interval range"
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

ConnectionConfig BridgeNode::make_connection_config() const
{
    ConnectionConfig connection_config;

    connection_config.reconnect_interval = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(config_.reconnect_interval));

    connection_config.telemetry_timeout = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::duration<double>(config_.telemetry_timeout));

    return connection_config;
}

void BridgeNode::setup_interfaces()
{
    odom_pub_ = create_publisher<sensor_msgs::msg::Odometry>(config_.odom_topic, rclcpp::QoS(10));
    imu_pub_ = create_publisher<sensor_msgs::msg::Imu>(config_.imu_topic, rclcpp::SensorDataQoS());

    temperature_pub_ = create_publisher<sensor_msgs::msg::Temperature>("/imu/temperature", rclcpp::SensorDataQoS());

    diagnostics_pub_ = create_publisher<diagnostic_msgs::msg::DiagnosticArray>("/diagnostics", rclcpp::QoS(10));

    cmd_sub_ = create_subscription<geometry_msgs::msg::Twist>(config_.cmd_vel_topic, rclcpp::QoS(1), std::bind(&BridgeNode::on_command, this, std::placeholders::_1));

    RCLCPP_INFO(get_logger(), "ROS interfaces initialized");
}

void BridgeNode::on_command(const geometry_msgs::msg::Twist& msg)
{
    // 获取单调时钟时间
    const auto now = Clock::now();

    // 更新当前通信状态
    connection_.update(now);

    // 提取并检查速度指令
    gate_.accept(msg.linear.x, msg.angular.z, now, connection_.ready(),
        {
            msg.linear.y,
            msg.linear.z,
            msg.angular.x,
            msg.angular.y
        }
    );
}

void BridgeNode::setup_timers()
{
    // 每5ms执行一次通信轮询
    poll_timer_ = create_wall_timer(std::chrono::milliseconds(5), std::bind(&BridgeNode::poll, this));

    // 每1s发布一次诊断信息
    diagnostics_timer_ = create_wall_timer(std::chrono::seconds(1), std::bind(&BridgeNode::publish_diagnostics, this));
}

void BridgeNode::poll()
{
    const auto now = Clock::now();

    // 更新通信状态
    connection_.update(now);

    // 通信未就绪时清除历史指令
    if (!connection_.ready())
    {
        gate_.clear();
    }

    // TODO D39:
    // 1. 串口连接及自动重连
    // 2. 读取串口数据
    // 3. 解析遥测数据
    // 4. 发布 Odom 和 IMU
    // 5. 定时发送速度指令
}

void BridgeNode::publish_diagnostics()
{
    diagnostic_msgs::msg::DiagnosticArray msg;

    // 使用 ROS 时间作为消息时间戳
    msg.header.stamp = get_clock()->now();

    diagnostic_msgs::msg::DiagnosticStatus status;

    status.name = "curiousrobot/stm32_serial";

    status.hardware_id = config_.port;

    if (connection_.ready())
    {
        status.level =
            diagnostic_msgs::msg::DiagnosticStatus::OK;

        status.message = "Telemetry healthy";
    }
    else
    {
        status.level =
            diagnostic_msgs::msg::DiagnosticStatus::ERROR;

        status.message = "STM32 communication not ready";
    }

    msg.status.push_back(status);

    diagnostics_pub_->publish(msg);
}