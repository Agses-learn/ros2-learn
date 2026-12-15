#include "connection_manager.hpp"
#include <stdexcept>

ConnectionManager::ConnectionManager(const ConnectionConfig& config) : config_(config)
{
    if (config_.reconnect_interval.count() <= 0)
    {
        throw std::invalid_argument("Reconnect interval must be positive");
    }

    if (config_.telemetry_timeout.count() <= 0)
    {
        throw std::invalid_argument("Telemetry timeout must be positive");
    }
}

ConnectionState ConnectionManager::state() const
{
    return state_;
}

bool ConnectionManager::ready() const
{
    return state_ == ConnectionState::READY;
}

bool ConnectionManager::should_connect(TimePoint now) const
{
    return state_ == ConnectionState::DISCONNECTED && now >= next_connect_;
}

void ConnectionManager::on_connected()
{
    state_ = ConnectionState::CONNECTED_NOT_READY;

    last_rx_.reset();
}

void ConnectionManager::on_disconnected(TimePoint now)
{
    state_ = ConnectionState::DISCONNECTED;

    last_rx_.reset();

    next_connect_ = now + config_.reconnect_interval;
}

void ConnectionManager::on_telemetry(TimePoint now, bool motor_fault)
{
    // 未连接时不接受遥测事件
    if (state_ == ConnectionState::DISCONNECTED)
    {
        return;
    }

    // 更新最近一次有效遥测时间
    last_rx_ = now;

    // 根据电机故障标志更新状态
    if (motor_fault)
    {
        state_ = ConnectionState::CONNECTED_NOT_READY;
    }
    else
    {
        state_ = ConnectionState::READY;
    }
}

void ConnectionManager::update(TimePoint now)
{
    // 未连接时不需要检查遥测超时
    if (state_ == ConnectionState::DISCONNECTED)
    {
        return;
    }

    // 尚未收到有效遥测
    if (!last_rx_.has_value())
    {
        state_ = ConnectionState::CONNECTED_NOT_READY;

        return;
    }

    // 判断遥测是否超时
    if (now - last_rx_.value() >= config_.telemetry_timeout)
    {
        state_ = ConnectionState::CONNECTED_NOT_READY;
    }
}