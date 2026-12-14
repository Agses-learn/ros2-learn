#include "command_gate.hpp"

#include <cassert>
#include <iostream>
#include <chrono>
#include <limits>

using Clock = CommandGate::Clock;
using Milliseconds = std::chrono::milliseconds;

// 判断是否为零速度
bool is_zero(const VelocityCommand& cmd)
{
    return cmd.vx == 0.0 &&
           cmd.wz == 0.0;
}

// 1. 初始状态测试
void test_initial_state()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(is_zero(gate.output(now, true)));

    std::cout << "test_initial_state: PASS\n";
}

// 2. 正常速度指令测试
void test_accept_command()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(gate.accept(0.3, 0.5, now, true));

    auto cmd = gate.output(now, true);

    assert(cmd.vx == 0.3);
    assert(cmd.wz == 0.5);

    std::cout << "test_accept_command: PASS\n";
}

// 3. 速度限幅测试
void test_clamp()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(gate.accept(0.8, -4.0, now, true));

    auto cmd = gate.output(now, true);

    assert(cmd.vx == 0.5);
    assert(cmd.wz == -3.0);

    assert(gate.accept(-0.8, 4.0, now, true));

    cmd = gate.output(now, true);

    assert(cmd.vx == -0.5);
    assert(cmd.wz == 3.0);

    std::cout << "test_clamp: PASS\n";
}

// 4. 指令超时测试
void test_timeout()
{
    CommandGate gate;

    auto t0 = Clock::now();

    assert(gate.accept(0.3, 0.5, t0, true));

    auto cmd = gate.output(
        t0 + Milliseconds(199),
        true
    );

    assert(cmd.vx == 0.3);
    assert(cmd.wz == 0.5);

    cmd = gate.output(
        t0 + Milliseconds(200),
        true
    );

    assert(is_zero(cmd));

    std::cout << "test_timeout: PASS\n";
}

// 5. 通信未就绪时拒绝指令
void test_not_ready()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(!gate.accept(0.3, 0.5, now, false));

    assert(is_zero(gate.output(now, false)));
    assert(is_zero(gate.output(now, true)));

    std::cout << "test_not_ready: PASS\n";
}

// 6. 非法数值测试
void test_invalid_value()
{
    CommandGate gate;

    auto now = Clock::now();

    double nan =
        std::numeric_limits<double>::quiet_NaN();

    double inf =
        std::numeric_limits<double>::infinity();

    assert(gate.accept(0.3, 0.5, now, true));

    assert(!gate.accept(nan, 0.5, now, true));

    assert(is_zero(gate.output(now, true)));

    assert(gate.accept(0.3, 0.5, now, true));

    assert(!gate.accept(0.3, inf, now, true));

    assert(is_zero(gate.output(now, true)));

    std::cout << "test_invalid_value: PASS\n";
}

// 7. 不支持的运动方向测试
void test_unsupported_direction()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(gate.accept(0.3, 0.5, now, true));

    bool accepted = gate.accept(
        0.3,
        0.5,
        now,
        true,
        {0.1, 0.0, 0.0, 0.0}
    );

    assert(!accepted);

    assert(is_zero(gate.output(now, true)));

    std::cout
        << "test_unsupported_direction: PASS\n";
}

// 8. 主动清除指令测试
void test_clear()
{
    CommandGate gate;

    auto now = Clock::now();

    assert(gate.accept(0.3, 0.5, now, true));

    gate.clear();

    assert(is_zero(gate.output(now, true)));

    assert(gate.accept(0.2, 0.1, now, true));

    auto cmd = gate.output(now, true);

    assert(cmd.vx == 0.2);
    assert(cmd.wz == 0.1);

    std::cout << "test_clear: PASS\n";
}

// 9. 通信快速恢复后禁止执行旧指令
void test_no_stale_command_recovery()
{
    CommandGate gate;

    auto t0 = Clock::now();

    // 正常接收速度指令
    assert(gate.accept(0.3, 0.5, t0, true));

    // 50ms后通信异常
    auto cmd = gate.output(
        t0 + Milliseconds(50),
        false
    );

    assert(is_zero(cmd));

    // 100ms时通信恢复
    // 旧指令仍未达到200ms超时限制
    cmd = gate.output(
        t0 + Milliseconds(100),
        true
    );

    // 不允许恢复历史指令
    assert(is_zero(cmd));

    // 接收新的速度指令
    auto new_time =
        t0 + Milliseconds(150);

    assert(gate.accept(
        0.2, 0.1, new_time, true
    ));

    cmd = gate.output(new_time, true);

    assert(cmd.vx == 0.2);
    assert(cmd.wz == 0.1);

    std::cout
        << "test_no_stale_command_recovery: PASS\n";
}

void test_custom_config()
{
    CommandGateConfig config;

    config.timeout = Milliseconds(300);
    config.max_linear = 0.2;
    config.max_angular = 1.5;

    CommandGate gate(config);

    auto now = Clock::now();

    assert(gate.accept(0.8, -4.0, now, true));

    auto cmd = gate.output(now, true);

    assert(cmd.vx == 0.2);
    assert(cmd.wz == -1.5);

    cmd = gate.output(
        now + Milliseconds(299),
        true
    );

    assert(cmd.vx == 0.2);

    cmd = gate.output(
        now + Milliseconds(300),
        true
    );

    assert(is_zero(cmd));

    std::cout << "test_custom_config: PASS\n";
}

int main()
{
    test_initial_state();

    test_accept_command();

    test_clamp();

    test_timeout();

    test_not_ready();

    test_invalid_value();

    test_unsupported_direction();

    test_clear();

    test_no_stale_command_recovery();

    test_custom_config();
    
    std::cout
        << "All command gate tests passed!\n";

    return 0;
}