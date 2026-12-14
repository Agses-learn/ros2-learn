#include "connection_manager.hpp"

#include <cassert>
#include <iostream>
#include <chrono>

using State = ConnectionState;

using Clock = ConnectionManager::Clock;

using TimePoint = ConnectionManager::TimePoint;

using Milliseconds = std::chrono::milliseconds;

void test_initial_state()
{
    ConnectionManager manager;

    auto now = Clock::now();

    assert(manager.state() == State::DISCONNECTED);

    assert(!manager.ready());

    assert(manager.should_connect(now));

    std::cout << "test_initial_state: PASS\n";
}

void test_reconnect_interval()
{
    ConnectionManager manager;

    auto t0 = Clock::now();

    // 模拟连接失败或串口断开
    manager.on_disconnected(t0);

    assert(!manager.should_connect(t0));

    assert(!manager.should_connect(
        t0 + Milliseconds(999)
    ));

    assert(manager.should_connect(
        t0 + Milliseconds(1000)
    ));

    assert(manager.should_connect(
        t0 + Milliseconds(1001)
    ));

    std::cout << "test_reconnect_interval: PASS\n";
}

void test_connected_state()
{
    ConnectionManager manager;

    auto now = Clock::now();

    manager.on_connected();

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    assert(!manager.ready());

    assert(!manager.should_connect(now));

    // 尚未收到遥测，即使经过1秒
    // 也不应该进入READY
    manager.update(now + Milliseconds(1000));

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    assert(!manager.ready());

    std::cout << "test_connected_state: PASS\n";
}

void test_telemetry_timeout()
{
    ConnectionManager manager;

    auto t0 = Clock::now();

    manager.on_connected();

    // 收到有效且无电机故障的遥测
    manager.on_telemetry(t0, false);

    assert(manager.ready());

    // 遥测年龄499ms
    manager.update(t0 + Milliseconds(499));

    assert(manager.ready());

    // 遥测年龄500ms
    manager.update(t0 + Milliseconds(500));

    assert(!manager.ready());

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    // 遥测超时不应该触发串口重连
    assert(!manager.should_connect(
        t0 + Milliseconds(500)
    ));

    // 600ms时重新收到有效遥测
    manager.on_telemetry(
        t0 + Milliseconds(600),
        false
    );

    assert(manager.ready());

    std::cout << "test_telemetry_timeout: PASS\n";
}

void test_motor_fault()
{
    ConnectionManager manager;

    auto t0 = Clock::now();

    manager.on_connected();

    // 正常遥测
    manager.on_telemetry(t0, false);

    assert(manager.ready());

    // 100ms后收到电机故障遥测
    manager.on_telemetry(
        t0 + Milliseconds(100),
        true
    );

    assert(!manager.ready());

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    // 5ms后执行正常轮询
    manager.update(t0 + Milliseconds(105));

    // 不允许因为遥测未超时而恢复READY
    assert(!manager.ready());

    // 收到新的无故障遥测
    manager.on_telemetry(
        t0 + Milliseconds(200),
        false
    );

    assert(manager.ready());

    std::cout << "test_motor_fault: PASS\n";
}

void test_disconnect_recovery()
{
    ConnectionManager manager;

    auto t0 = Clock::now();

    // 1. 初次连接
    assert(manager.should_connect(t0));

    manager.on_connected();

    assert(!manager.ready());

    // 2. 收到有效遥测
    manager.on_telemetry(t0, false);

    assert(manager.ready());

    // 3. 模拟100ms后串口断开
    auto disconnect_time =
        t0 + Milliseconds(100);

    manager.on_disconnected(disconnect_time);

    assert(manager.state() == State::DISCONNECTED);

    assert(!manager.ready());

    // 4. 未连接时收到遥测事件
    // 不应该错误进入READY
    manager.on_telemetry(
        disconnect_time + Milliseconds(10),
        false
    );

    assert(manager.state() == State::DISCONNECTED);

    assert(!manager.ready());

    // 5. 尚未到达重连时间
    assert(!manager.should_connect(
        disconnect_time + Milliseconds(999)
    ));

    // 6. 到达重连时间
    auto reconnect_time =
        disconnect_time + Milliseconds(1000);

    assert(manager.should_connect(reconnect_time));

    // 7. 重新连接成功
    manager.on_connected();

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    assert(!manager.ready());

    // 8. 收到新的有效遥测
    manager.on_telemetry(
        reconnect_time + Milliseconds(50),
        false
    );

    assert(manager.ready());

    std::cout << "test_disconnect_recovery: PASS\n";
}

int main()
{
    test_initial_state();

    test_reconnect_interval();

    test_connected_state();

    test_telemetry_timeout();

    test_motor_fault();

    test_disconnect_recovery();

    std::cout
        << "All connection manager tests passed!\n";

    return 0;
}
