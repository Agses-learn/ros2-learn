#ifndef STM32_BASE_BRIDGE_CONNECTION_MANAGER_HPP
#define STM32_BASE_BRIDGE_CONNECTION_MANAGER_HPP

#include <chrono>
#include <optional>

enum class ConnectionState
{
    DISCONNECTED,
    CONNECTED_NOT_READY,
    READY
};

struct ConnectionConfig
{
    std::chrono::milliseconds reconnect_interval{1000};

    std::chrono::milliseconds telemetry_timeout{500};
};

class ConnectionManager
{
public:
    using Clock = std::chrono::steady_clock;

    using TimePoint = Clock::time_point;

    explicit ConnectionManager(const ConnectionConfig& config = {});

    // 获取当前连接状态
    ConnectionState state() const;

    // 判断当前是否允许尝试连接
    bool should_connect(TimePoint now) const;

    // 串口连接并初始化成功
    void on_connected();

    // 串口连接失败或通信异常
    void on_disconnected(TimePoint now);

    // 收到有效遥测数据
    void on_telemetry(
        TimePoint now,
        bool motor_fault
    );

    // 检查遥测是否超时
    void update(TimePoint now);

    // 判断通信是否就绪
    bool ready() const;

private:
    ConnectionConfig config_;
    // 当前连接状态
    ConnectionState state_{ConnectionState::DISCONNECTED};

    // 下一次允许尝试连接的时间
    TimePoint next_connect_{TimePoint::min()};

    // 最近一次有效遥测接收时间
    std::optional<TimePoint> last_rx_;

};

#endif