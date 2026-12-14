#include "command_gate.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

CommandGate::CommandGate(const CommandGateConfig& config) : config_(config)
{
    if(config_.timeout.count() <= 0)
    {
        throw std::invalid_argument("Command timeout must be positive");
    }

    if(!std::isfinite(config_.max_linear) || config_.max_linear < 0.0)
    {
        throw std::invalid_argument("Invalid max_linear");
    }

    if(!std::isfinite(config_.max_angular) || config_.max_angular < 0.0)
    {
        throw std::invalid_argument("Invalid max_angular");
    }

    clear();
}
void CommandGate::clear()
{
    command_.vx = 0.0;

    command_.wz = 0.0;

    received_.reset();
}

bool CommandGate::accept(double linear, double angular, TimePoint now, bool ready, const std::array<double, 4>& unsupported)
{
    // 1. 检查通信是否就绪
    if (!ready)
    {
        clear();

        return false;
    }

    // 2. 检查线速度和角速度是否合法
    if (!std::isfinite(linear) || !std::isfinite(angular))
    {
        clear();

        return false;
    }

    // 3. 检查不支持的速度方向
    for (double value : unsupported)
    {
        if (!std::isfinite(value) || std::abs(value) > EPSILON)
        {
            clear();

            return false;
        }
    }

    // 4. 速度限幅
    command_.vx = std::clamp(linear, -config_.max_linear, config_.max_linear);

    command_.wz = std::clamp(angular, -config_.max_angular, config_.max_angular);

    // 5. 保存指令接收时间
    received_ = now;

    return true;
}

VelocityCommand CommandGate::output(TimePoint now, bool ready)
{
    // 1. 通信未就绪
    if (!ready)
    {
        clear();

        return command_;
    }

    // 2. 尚未收到有效指令
    if (!received_.has_value())
    {
        clear();

        return command_;
    }

    // 3. 速度指令超时
    if (now - received_.value() >= config_.timeout)
    {
        clear();

        return command_;
    }

    // 4. 返回有效速度指令
    return command_;
}