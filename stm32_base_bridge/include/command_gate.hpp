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

struct CommandGateConfig
{
    std::chrono::milliseconds timeout{200};
    double max_linear{0.5};
    double max_angular{3.0};
};

class CommandGate
{
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    explicit CommandGate(const CommandGateConfig& config = {});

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
    // 保存配置参数
    CommandGateConfig config_;

    // 当前保存的速度指令
    VelocityCommand command_;

    // 最近一次有效指令接收时间
    std::optional<TimePoint> received_;

    // 不支持方向的速度容差
    static constexpr double EPSILON{1e-9};
};

#endif