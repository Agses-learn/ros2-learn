#include "bridge_node.hpp"

#include <cmath>
#include <stdexcept>
#include <rcl_interfaces/msg/parameter_descriptor.hpp>
#include <functional>
#include <diagnostic_msgs/msg/diagnostic_status.hpp>
#include <limits>
#include <diagnostic_msgs/msg/key_value.hpp>

// ====================================
// 1. 节点构造函数
// ====================================

BridgeNode::BridgeNode() : rclcpp::Node("stm32_base_bridge")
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

BridgeNode::~BridgeNode()
{
    // 清除历史速度指令
    gate_.clear();

    // 尝试发送最后一帧零速度
    if (serial_.is_open())
    {
        try
        {
            send_command(0.0, 0.0);
        }
        catch (...)
        {
            // 析构阶段不允许异常向外传播
        }
    }

    // 无论零速度是否发送成功，都关闭串口
    serial_.close_port();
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

    // 1. 检查串口连接状态
    if (!serial_.is_open())
    {
        if (connection_.should_connect(now))
        {
            connect();
        }

        return;
    }

    // 2. 检查遥测是否超时
    connection_.update(now);

    if (!connection_.ready())
    {
        gate_.clear();
    }

    // 3. 读取串口数据
    std::vector<uint8_t> data;

    if (!serial_.read(data))
    {
        disconnect("Serial read failed");

        return;
    }

    // 4. 解析并处理遥测
    const auto samples = parser_.feed(data);

    for (const auto& sample : samples)
    {
        handle_sample(sample, Clock::now());
    }

    // 5. 检查控制指令发送周期
    const auto tx_now = Clock::now();

    const std::chrono::duration<double>
        command_period(
            1.0 / config_.command_rate
        );

    if (last_tx_.has_value() &&
        tx_now - last_tx_.value() < command_period)
    {
        return;
    }

    // 6. 获取当前有效速度指令
    connection_.update(tx_now);

    const auto cmd = gate_.output(
        tx_now,
        connection_.ready()
    );

    // 7. 编码并发送速度指令
    if (!send_command(cmd.vx, cmd.wz))
    {
        disconnect("Serial write failed");

        return;
    }

    // 8. 更新发送时间
    last_tx_ = Clock::now();
}

void BridgeNode::publish_diagnostics()
{
    const auto now = Clock::now();

    // 更新通信健康状态
    connection_.update(now);

    if (!connection_.ready())
    {
        gate_.clear();
    }

    // 1. 创建诊断消息
    diagnostic_msgs::msg::DiagnosticArray msg;

    msg.header.stamp = get_clock()->now();

    diagnostic_msgs::msg::DiagnosticStatus status;

    status.name = "curiousrobot/stm32_serial";

    status.hardware_id = config_.port;

    // 2. 判断状态标志
    const bool connected = serial_.is_open();

    const bool motor_fault = (flags_ & MOTOR_FAULT) != 0;

    const bool command_active = (flags_ & COMMAND_ACTIVE) != 0;

    const bool odom_valid = (flags_ & ODOM_VALID) != 0;

    const bool imu_valid = (flags_ & IMU_VALID) != 0;

    // 3. 判断诊断等级
    if (!connected || !connection_.ready())
    {
        status.level = diagnostic_msgs::msg::DiagnosticStatus::ERROR;

        status.message = "STM32 communication not ready";
    }
    else if (!odom_valid || !imu_valid)
    {
        status.level = diagnostic_msgs::msg::DiagnosticStatus::WARN;

        status.message = "Incomplete sensor data";
    }
    else
    {
        status.level = diagnostic_msgs::msg::DiagnosticStatus::OK;

        status.message = "Telemetry healthy";
    }

    // 4. 计算遥测数据年龄
    double telemetry_age = -1.0;

    if (last_rx_.has_value())
    {
        telemetry_age = std::chrono::duration<double>(now - last_rx_.value()).count();
    }

    // 5. 定义诊断字段添加函数
    auto add_value = [&status](const std::string& key, const std::string& value)
    {
        diagnostic_msgs::msg::KeyValue item;

        item.key = key;

        item.value = value;

        status.values.push_back(item);
    };

    // 6. 添加诊断统计信息
    add_value("connected", connected ? "true" : "false");

    add_value("telemetry_age_s", std::to_string(telemetry_age));

    add_value("frames", std::to_string(received_frames_));

    add_value("crc_errors", std::to_string(parser_.crc_errors()));

    add_value("format_errors", std::to_string(parser_.format_errors()));

    add_value("sequence_gaps", std::to_string(sequence_gaps_));

    add_value("mcu_restarts", std::to_string(restarts_));

    add_value("serial_errors", std::to_string(serial_errors_));

    add_value("command_active", command_active ? "true" : "false");

    add_value("motor_fault", motor_fault ? "true" : "false");

    add_value("odom_valid", odom_valid ? "true" : "false");

    add_value("imu_valid", imu_valid ? "true" : "false");

    add_value("last_error", last_error_);

    // 7. 发布诊断消息
    msg.status.push_back(status);

    diagnostics_pub_->publish(msg);
}

bool BridgeNode::connect()
{
    if(!serial_.open_port(config_.port))
    {
        disconnect("Failed to open serial port");
        return false;
    }

    gate_.clear();
    parser_.clear_buffer();
    last_rx.reset();
    last_stamp_.reset();
    last_seq_.reset();
    last_tx_.reset();

    flags_ = 0;

    if (!serial_.flush_input())
    {
        disconnect("Failed to flush serial input");
        return false;
    }

    if (!send_command(0.0, 0.0))
    {
        disconnect("Failed to send initial zero command");

        return false;
    }

    last_tx_ = Clock::now();
    connection_.on_connected();

    RCLCPP_INFO(get_logger(), "Serial connected: %s, waiting for telemetry", config_.port.c_str());

    return true;
}

void BridgeNode::disconnect(const std::string& error)
{
    last_error_ = error;
    ++serial_errors_;

    gate_.clear();
    last_rx_.reset();
    last_tx_.reset();
    last_stamp_.reset();
    last_seq_.reset();

    flags_ = 0;

    parser_.clear_buffer();
    serial_.close_port();
    connection_.on_disconnected(Clock::now());

    RCLCPP_WARN(get_logger(), "Serial unavailable: %s", last_error_.c_str());
}

bool BridgeNode::send_command(double vx, double wz)
{
    if (!serial_.is_open())
    {
        return false;
    }

    const auto frame = encode_command(seq_, vx, wz);

    if (!serial_.write(frame))
    {
        return false;
    }

    seq_ = static_cast<uint16_t>(seq_ + 1);

    return true;
}

void BridgeNode::handle_sample(const Sample& sample, TimePoint now)
{
    // 1. 检查 MCU 时间戳
    if (last_stamp_.has_value())
    {
        const uint32_t dt = static_cast<uint32_t>(sample.timestamp_ms - last_stamp_.value());

        // 重复时间戳，跳过当前遥测帧
        if (dt == 0)
        {
            return;
        }

        // 时间戳异常后退，按 MCU 重启处理
        if (dt > 0x7FFFFFFFu)
        {
            gate_.clear();

            ++restarts_;

            last_seq_.reset();

            RCLCPP_WARN(get_logger(), "MCU restart detected");
        }
    }

    // 2. 检查遥测序列号
    if (last_seq_.has_value())
    {
        const uint16_t gap = static_cast<uint16_t>(sample.sequence - last_seq_.value());

        if (gap > 1 && gap < 0x8000u)
        {
            sequence_gaps_ += gap - 1;
        }
    }

    // 3. 更新最新遥测状态
    last_stamp_ = sample.timestamp_ms;
    last_seq_ = sample.sequence;
    last_rx_ = now;
    flags_ = sample.flags;
    ++received_frames_;

    last_error_.clear();

    // 4. 检查电机故障
    const bool motor_fault = (flags_ & MOTOR_FAULT) != 0;

    if (motor_fault)
    {
        gate_.clear();
    }

    // 5. 更新通信状态机
    connection_.on_telemetry(now, motor_fault);

    // 6. 发布 ROS 2 遥测消息
    publish_sample(sample);
}

void BridgeNode::publish_sample(
    const Sample& sample)
{
    // 1. 获取统一的 ROS 时间戳
    const auto stamp = get_clock()->now();

    // 2. 发布 Odometry
    if ((sample.flags & ODOM_VALID) != 0)
    {
        nav_msgs::msg::Odometry odom;

        // 时间戳及坐标系
        odom.header.stamp = stamp;

        odom.header.frame_id =
            config_.odom_frame;

        odom.child_frame_id =
            config_.base_frame;

        // 位置
        odom.pose.pose.position.x = sample.x;

        odom.pose.pose.position.y = sample.y;

        odom.pose.pose.position.z = 0.0;

        // Yaw 转换为四元数
        const double half_yaw =
            sample.yaw * 0.5;

        odom.pose.pose.orientation.x = 0.0;

        odom.pose.pose.orientation.y = 0.0;

        odom.pose.pose.orientation.z =
            std::sin(half_yaw);

        odom.pose.pose.orientation.w =
            std::cos(half_yaw);

        // 线速度
        odom.twist.twist.linear.x =
            sample.vx;

        odom.twist.twist.linear.y =
            sample.vy;

        // 角速度
        odom.twist.twist.angular.z =
            sample.wz;

        // 初始化协方差矩阵
        odom.pose.covariance.fill(0.0);

        odom.twist.covariance.fill(0.0);

        // 对角线默认设置较大方差
        for (int i = 0; i < 6; ++i)
        {
            const int index = i * 7;

            odom.pose.covariance[index] = 1e6;

            odom.twist.covariance[index] = 1e6;
        }

        // 有效位姿的方差
        odom.pose.covariance[0] = 0.1;

        odom.pose.covariance[7] = 0.1;

        odom.pose.covariance[35] = 0.2;

        // 有效速度的方差
        odom.twist.covariance[0] =
            config_.odom_vx_variance;

        odom.twist.covariance[7] =
            config_.odom_vy_variance;

        odom.twist.covariance[35] =
            config_.odom_wz_variance;

        // 发布里程计
        odom_pub_->publish(odom);
    }

    // 3. 发布 IMU
    if ((sample.flags & IMU_VALID) != 0)
    {
        sensor_msgs::msg::Imu imu;

        // 时间戳及坐标系
        imu.header.stamp = stamp;

        imu.header.frame_id =
            config_.imu_frame;

        // 不提供姿态估计
        imu.orientation.w = 1.0;

        imu.orientation_covariance.fill(0.0);

        imu.orientation_covariance[0] = -1.0;

        // 三轴角速度
        imu.angular_velocity.x =
            sample.gyro[0];

        imu.angular_velocity.y =
            sample.gyro[1];

        imu.angular_velocity.z =
            sample.gyro[2];

        // 三轴线加速度
        imu.linear_acceleration.x =
            sample.accel[0];

        imu.linear_acceleration.y =
            sample.accel[1];

        imu.linear_acceleration.z =
            sample.accel[2];

        // 初始化协方差矩阵
        imu.angular_velocity_covariance.fill(0.0);

        imu.linear_acceleration_covariance.fill(0.0);

        // 设置对角线方差
        for (int i = 0; i < 3; ++i)
        {
            const int index = i * 4;

            imu.angular_velocity_covariance[index] =
                config_.gyro_variance;

            imu.linear_acceleration_covariance[index] =
                config_.accel_variance;
        }

        // 发布 IMU
        imu_pub_->publish(imu);

        // 4. 发布 IMU 温度
        sensor_msgs::msg::Temperature temperature;

        temperature.header = imu.header;

        temperature.temperature =
            sample.temperature;

        // 温度方差未知
        temperature.variance = 0.0;

        temperature_pub_->publish(temperature);
    }
}