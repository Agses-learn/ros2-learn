#ifndef STM32_BASE_BRIDGE_NODE_HPP
#define STM32_BASE_BRIDGE_NODE_HPP

#include <rclcpp/rclcpp.hpp>

#include <string>
#include <chrono>
#include <cstdint>
#include <optional>

#include "serial_manager.hpp"
#include "telemetry_parser.hpp"
#include "connection_manager.hpp"
#include "command_gate.hpp"
#include "protocol.hpp"

#include <geometry_msgs/msg/twist.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <sensor_msgs/msg/imu.hpp>
#include <sensor_msgs/msg/temperature.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>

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

    ~BridgeNode() override;

private:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    // 处理一帧有效遥测
    void handle_sample(const Sample& sample,
                    TimePoint now);

    // 将遥测数据转换为 ROS 2 消息
    void publish_sample(const Sample& sample);

    // 串口连接管理
    bool connect();

    void disconnect(const std::string& error);

    // 控制指令发送
    bool send_command(double vx, double wz);

    // 初始化定时器
    void setup_timers();

    // 串口通信轮询
    void poll();

    // 发布诊断信息
    void publish_diagnostics();

    // 初始化 ROS 2 通信接口
    void setup_interfaces();

    // 速度指令接收回调
    void on_command(const geometry_msgs::msg::Twist& msg);

    // 参数管理
    void load_parameters();

    void validate_parameters() const;

    CommandGateConfig make_gate_config() const;
    ConnectionConfig make_connection_config() const;

    // 统一配置
    BridgeConfig config_;

    // 核心业务模块
    SerialManager serial_;

    TelemetryParser parser_;

    ConnectionManager connection_;

    CommandGate gate_;

    // ============================
    // 业务状态变量
    // ============================

    // 上位机发送控制帧的序列号
    uint16_t seq_{0};

    // 最近一次发送控制指令的时间
    std::optional<TimePoint> last_tx_;

    // 最近一次有效遥测接收时间
    std::optional<TimePoint> last_rx_;

    // STM32 最近一次遥测时间戳
    std::optional<uint32_t> last_stamp_;

    // STM32 最近一次遥测序列号
    std::optional<uint16_t> last_seq_;

    // 最新遥测状态标志
    uint8_t flags_{0};

    // ============================
    // 诊断统计变量
    // ============================

    // 已接收的有效遥测帧数量
    uint64_t received_frames_{0};

    // 遥测序列号缺失数量
    uint64_t sequence_gaps_{0};

    // 检测到的 MCU 重启次数
    uint64_t restarts_{0};

    // 串口异常次数
    uint64_t serial_errors_{0};

    // 最近一次串口错误信息
    std::string last_error_;

    rclcpp::Subscription<geometry_msgs::msg::Twist>::SharedPtr cmd_sub_;
    rclcpp::Publisher<nav_msgs::msg::Odometry>::SharedPtr odom_pub_;
    rclcpp::Publisher<sensor_msgs::msg::Imu>::SharedPtr imu_pub_;
    rclcpp::Publisher<sensor_msgs::msg::Temperature>::SharedPtr temperature_pub_;
    rclcpp::Publisher<diagnostic_msgs::msg::Diagnostic_array>::SharedPtr diagnostic_pub_;
    // 通信轮询定时器
    rclcpp::TimerBase::SharedPtr poll_timer_;

    // 诊断信息定时器
    rclcpp::TimerBase::SharedPtr diagnostics_timer_;
};

#endif