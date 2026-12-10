#ifndef STM32_BASE_BRIDGE_COMMAND_GATE_HPP
#define STM32_BASE_BRIDGE_COMMAND_GATE_HPP

#include <chrono>
#include <optional>
#include <array>

// 速度指令结构体
struct VelocityCommand
{
    double vx{0.0};
    double wz{0.0};
};

class CommandGate
{
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    CommandGate() = default;

    // 接收新的速度指令
    bool accept(
        double linear,
        double angular,
        TimePoint now,
        bool ready,
        const std::array<double, 4>& unsupported = {}
    );

    // 获取当前有效速度指令
    VelocityCommand output(
        TimePoint now,
        bool ready
    );

    // 清除历史速度指令
    void clear();

private:
    // 当前保存的速度指令
    VelocityCommand command_;

    // 最近一次有效指令接收时间
    std::optional<TimePoint> received_;

    // 最大线速度
    static constexpr double MAX_LINEAR{0.5};

    // 最大角速度
    static constexpr double MAX_ANGULAR{3.0};

    // 指令超时时间
    static constexpr std::chrono::milliseconds
        CMD_TIMEOUT{200};

    // 不支持方向的速度容差
    static constexpr double EPSILON{1e-9};
};

#endif