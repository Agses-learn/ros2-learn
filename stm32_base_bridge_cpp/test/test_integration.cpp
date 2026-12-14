#include "serial_manager.hpp"
#include "telemetry_parser.hpp"
#include "test_fixture.hpp"

#include <pty.h>
#include <unistd.h>

#include <cassert>
#include <iostream>
#include <chrono>
#include <thread>
#include <cmath>
#include <vector>
#include <cstdint>

#include "protocol.hpp"

#include <fcntl.h>
#include <cerrno>
#include <iomanip>

#include "connection_manager.hpp"
#include "command_gate.hpp"

std::vector<Sample> receive_data(
    SerialManager& serial,
    TelemetryParser& parser,
    std::size_t expected_bytes)
{
    std::vector<Sample> samples;

    std::vector<uint8_t> chunk;

    std::size_t total_bytes = 0;

    for (int i = 0; i < 100; ++i)
    {
        // 从串口读取数据
        bool success = serial.read(chunk);

        assert(success);

        total_bytes += chunk.size();

        // 将读取到的数据交给Parser
        auto decoded = parser.feed(chunk);

        // 保存解析出的Sample
        samples.insert(
            samples.end(),
            decoded.begin(),
            decoded.end()
        );

        if (total_bytes >= expected_bytes)
        {
            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    assert(total_bytes == expected_bytes);

    return samples;
}

void test_receive_integration()
{
    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

    // 1. 创建PTY
    int result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    // 2. 创建通信模块
    SerialManager serial;

    TelemetryParser parser;

    bool opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 3. 获取完整遥测帧
    auto frame = fixture_frame();

    assert(frame.size() == 52);

    // 4. 发送前20字节
    ssize_t written = ::write(
        master_fd,
        frame.data(),
        20
    );

    assert(written == 20);

    // 5. 接收第一部分
    auto samples = receive_data(
        serial,
        parser,
        20
    );

    assert(samples.empty());
    assert(parser.buffered_size() == 20);

    std::cout << "First chunk: "
              << "Samples = " << samples.size()
              << ", Buffer = "
              << parser.buffered_size()
              << '\n';

    // 6. 发送剩余32字节
    written = ::write(
        master_fd,
        frame.data() + 20,
        32
    );

    assert(written == 32);

    // 7. 接收第二部分
    samples = receive_data(
        serial,
        parser,
        32
    );

    assert(samples.size() == 1);
    assert(parser.buffered_size() == 0);

    std::cout << "Second chunk: "
              << "Samples = " << samples.size()
              << ", Buffer = "
              << parser.buffered_size()
              << '\n';

    // 8. 验证解析结果
    const Sample& sample = samples.front();

    assert(std::abs(sample.x - 1.234) < 1e-6);
    assert(std::abs(sample.y + 2.5) < 1e-6);
    assert(std::abs(sample.yaw - 1.571) < 1e-6);

    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);

    std::cout << "x: " << sample.x << '\n';
    std::cout << "y: " << sample.y << '\n';
    std::cout << "yaw: " << sample.yaw << '\n';

    // 9. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout << "test_receive_integration: PASS\n";
}

void test_send_integration()
{
    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

    // 1. 创建PTY
    int result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    // 2. 打开虚拟串口
    SerialManager serial;

    bool opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 3. 将Master设置为非阻塞模式
    int flags = ::fcntl(master_fd, F_GETFL);

    assert(flags >= 0);

    result = ::fcntl(
        master_fd,
        F_SETFL,
        flags | O_NONBLOCK
    );

    assert(result == 0);

    // 4. 编码速度控制指令
    auto frame = encode_command(0, -0.2, 0.3);

    // 固定的预期协议数据
    const std::vector<uint8_t> expected = {
        0xA5, 0x5A,
        0x01, 0x02,
        0x00, 0x00,
        0x04,
        0x38, 0xFF,
        0x2C, 0x01,
        0x12, 0xC0
    };

    assert(frame.size() == 13);
    assert(frame == expected);

    // 5. 通过串口发送控制指令
    bool success = serial.write(frame);

    assert(success);

    // 6. 模拟STM32接收控制指令
    std::vector<uint8_t> received;

    uint8_t buffer[4096];

    for (int i = 0; i < 100; ++i)
    {
        ssize_t n = ::read(
            master_fd,
            buffer,
            sizeof(buffer)
        );

        if (n > 0)
        {
            received.insert(
                received.end(),
                buffer,
                buffer + n
            );
        }
        else if (n < 0)
        {
            assert(
                errno == EAGAIN ||
                errno == EWOULDBLOCK ||
                errno == EINTR
            );
        }

        if (received.size() >= expected.size())
        {
            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    // 7. 验证接收到的完整控制指令
    assert(received == expected);

    std::cout << "Command received: ";

    for (uint8_t byte : received)
    {
        std::cout << std::hex
                  << std::uppercase
                  << std::setw(2)
                  << std::setfill('0')
                  << static_cast<int>(byte)
                  << ' ';
    }

    std::cout << std::dec << '\n';

    // 8. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout << "test_send_integration: PASS\n";
}

void test_reconnect_integration()
{
    using State = ConnectionState;
    using Clock = ConnectionManager::Clock;
    using Milliseconds = std::chrono::milliseconds;

    SerialManager serial;
    ConnectionManager manager;

    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

    auto t0 = Clock::now();

    // 1. 首次启动，允许连接
    assert(manager.should_connect(t0));

    // 2. 创建第一对PTY
    int result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    bool opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 发送初始零速度指令
    bool sent = serial.write(
        encode_command(0, 0.0, 0.0)
    );

    assert(sent);

    manager.on_connected();

    assert(serial.is_open());
    assert(!manager.ready());

    std::cout << "First connection: "
              << slave_name << '\n';

    // 3. 模拟收到有效遥测
    manager.on_telemetry(t0, false);

    assert(manager.ready());

    std::cout << "State: READY\n";

    // 4. 模拟设备突然断开
    ::close(master_fd);

    master_fd = -1;

    std::vector<uint8_t> data;

    bool detected = false;

    for (int i = 0; i < 100; ++i)
    {
        if (!serial.read(data))
        {
            detected = true;
            break;
        }

        std::this_thread::sleep_for(
            Milliseconds(1)
        );
    }

    assert(detected);

    // 5. 联动两个模块进行异常处理
    serial.close_port();

    auto disconnect_time = Clock::now();

    manager.on_disconnected(disconnect_time);

    assert(!serial.is_open());

    assert(
        manager.state() == State::DISCONNECTED
    );

    assert(!manager.ready());

    std::cout << "State: DISCONNECTED\n";

    // 6. 验证重连时间边界
    assert(!manager.should_connect(
        disconnect_time + Milliseconds(999)
    ));

    auto reconnect_time =
        disconnect_time + Milliseconds(1000);

    assert(manager.should_connect(
        reconnect_time
    ));

    std::cout << "Reconnect interval: PASS\n";

    // 7. 创建第二对PTY
    result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    // 使用原来的SerialManager对象
    opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 重连后再次发送初始零速度
    sent = serial.write(
        encode_command(1, 0.0, 0.0)
    );

    assert(sent);

    manager.on_connected();

    assert(serial.is_open());

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    assert(!manager.ready());

    std::cout << "Second connection: "
              << slave_name << '\n';

    std::cout
        << "State: CONNECTED_NOT_READY\n";

    // 8. 模拟收到新的有效遥测
    manager.on_telemetry(
        reconnect_time + Milliseconds(50),
        false
    );

    assert(manager.ready());

    std::cout << "State: READY\n";

    // 9. 释放资源
    serial.close_port();

    manager.on_disconnected(
        reconnect_time + Milliseconds(100)
    );

    ::close(master_fd);

    assert(!serial.is_open());
    assert(!manager.ready());

    std::cout
        << "test_reconnect_integration: PASS\n";
}

bool is_zero_command(const VelocityCommand& cmd)
{
    return cmd.vx == 0.0 &&
           cmd.wz == 0.0;
}

void test_motor_fault_command_integration()
{
    using Clock = ConnectionManager::Clock;
    using Milliseconds = std::chrono::milliseconds;

    ConnectionManager manager;
    CommandGate gate;

    auto t0 = Clock::now();

    // 1. 串口连接成功
    manager.on_connected();

    // 2. 收到正常遥测
    manager.on_telemetry(t0, false);

    assert(manager.ready());

    // 3. 收到正常速度指令
    bool accepted = gate.accept(
        0.3,
        0.5,
        t0,
        manager.ready()
    );

    assert(accepted);

    auto cmd = gate.output(
        t0,
        manager.ready()
    );

    assert(cmd.vx == 0.3);
    assert(cmd.wz == 0.5);

    std::cout << "Normal command: "
              << cmd.vx << ", "
              << cmd.wz << '\n';

    // 4. 50ms后检测到电机故障
    auto fault_time =
        t0 + Milliseconds(50);

    manager.on_telemetry(
        fault_time,
        true
    );

    assert(!manager.ready());

    // 模拟BridgeNode主动清除历史指令
    if (!manager.ready())
    {
        gate.clear();
    }

    // 5. 100ms时电机故障恢复
    auto recovery_time =
        t0 + Milliseconds(100);

    manager.on_telemetry(
        recovery_time,
        false
    );

    assert(manager.ready());

    // 即使通信恢复，也不能输出历史速度
    cmd = gate.output(
        recovery_time,
        manager.ready()
    );

    assert(is_zero_command(cmd));

    std::cout << "After fault recovery: "
              << cmd.vx << ", "
              << cmd.wz << '\n';

    // 6. 150ms时收到新的速度指令
    auto new_time =
        t0 + Milliseconds(150);

    accepted = gate.accept(
        0.2,
        0.1,
        new_time,
        manager.ready()
    );

    assert(accepted);

    cmd = gate.output(
        new_time,
        manager.ready()
    );

    assert(cmd.vx == 0.2);
    assert(cmd.wz == 0.1);

    std::cout << "New command: "
              << cmd.vx << ", "
              << cmd.wz << '\n';

    std::cout
        << "test_motor_fault_command_integration: PASS\n";
}

void test_telemetry_timeout_command_integration()
{
    using Clock = ConnectionManager::Clock;
    using Milliseconds = std::chrono::milliseconds;

    ConnectionManager manager;
    CommandGate gate;

    auto t0 = Clock::now();

    manager.on_connected();

    manager.on_telemetry(t0, false);

    assert(manager.ready());

    // 400ms时接收新的速度指令
    auto command_time =
        t0 + Milliseconds(400);

    manager.update(command_time);

    assert(manager.ready());

    bool accepted = gate.accept(
        0.3,
        0.5,
        command_time,
        manager.ready()
    );

    assert(accepted);

    // 499ms时遥测仍然有效
    manager.update(
        t0 + Milliseconds(499)
    );

    assert(manager.ready());

    // 500ms时遥测超时
    auto timeout_time =
        t0 + Milliseconds(500);

    manager.update(timeout_time);

    assert(!manager.ready());

    // 必须在处理新遥测之前清理旧指令
    if (!manager.ready())
    {
        gate.clear();
    }

    // 同一轮poll中收到新的遥测
    manager.on_telemetry(
        timeout_time,
        false
    );

    assert(manager.ready());

    // 此时旧速度指令仅过去100ms
    // 但仍然不能恢复执行
    auto cmd = gate.output(
        timeout_time,
        manager.ready()
    );

    assert(is_zero_command(cmd));

    std::cout
        << "Telemetry timeout: PASS\n";

    std::cout
        << "Command after telemetry recovery: "
        << cmd.vx << ", "
        << cmd.wz << '\n';

    std::cout
        << "test_telemetry_timeout_command_integration: PASS\n";
}

void test_reconnect_command_integration()
{
    using Clock = ConnectionManager::Clock;
    using Milliseconds = std::chrono::milliseconds;

    ConnectionManager manager;
    CommandGate gate;

    auto t0 = Clock::now();

    // 1. 正常连接并接收遥测
    manager.on_connected();

    manager.on_telemetry(t0, false);

    assert(manager.ready());

    bool accepted = gate.accept(
        0.3,
        0.5,
        t0,
        manager.ready()
    );

    assert(accepted);

    // 2. 50ms后断开连接
    auto disconnect_time =
        t0 + Milliseconds(50);

    manager.on_disconnected(disconnect_time);

    gate.clear();

    assert(!manager.ready());

    // 3. 断线期间拒绝新的运动指令
    accepted = gate.accept(
        0.4,
        0.6,
        disconnect_time + Milliseconds(10),
        manager.ready()
    );

    assert(!accepted);

    // 4. 到达重连时间
    auto reconnect_time =
        disconnect_time + Milliseconds(1000);

    assert(manager.should_connect(
        reconnect_time
    ));

    manager.on_connected();

    gate.clear();

    assert(!manager.ready());

    // 5. 已连接但尚未收到遥测
    accepted = gate.accept(
        0.4,
        0.6,
        reconnect_time,
        manager.ready()
    );

    assert(!accepted);

    // 6. 收到新的有效遥测
    auto telemetry_time =
        reconnect_time + Milliseconds(10);

    manager.on_telemetry(
        telemetry_time,
        false
    );

    assert(manager.ready());

    auto cmd = gate.output(
        telemetry_time,
        manager.ready()
    );

    assert(is_zero_command(cmd));

    std::cout << "After reconnect: "
              << cmd.vx << ", "
              << cmd.wz << '\n';

    // 7. 收到新的有效速度指令
    auto command_time =
        reconnect_time + Milliseconds(20);

    accepted = gate.accept(
        0.2,
        -0.3,
        command_time,
        manager.ready()
    );

    assert(accepted);

    cmd = gate.output(
        command_time,
        manager.ready()
    );

    assert(cmd.vx == 0.2);
    assert(cmd.wz == -0.3);

    std::cout << "New command: "
              << cmd.vx << ", "
              << cmd.wz << '\n';

    std::cout
        << "test_reconnect_command_integration: PASS\n";
}

bool initialize_connection(
    SerialManager& serial,
    TelemetryParser& parser,
    ConnectionManager& manager,
    CommandGate& gate,
    const std::string& port,
    uint16_t seq)
{
    // 1. 打开串口
    if (!serial.open_port(port))
    {
        manager.on_disconnected(
            ConnectionManager::Clock::now()
        );

        gate.clear();

        return false;
    }

    // 2. 清除历史控制指令
    gate.clear();

    // 3. 清除Parser历史半包
    parser.clear_buffer();

    // 4. 清除内核接收缓冲区
    if (!serial.flush_input())
    {
        serial.close_port();

        manager.on_disconnected(
            ConnectionManager::Clock::now()
        );

        return false;
    }

    // 5. 发送初始零速度指令
    auto frame = encode_command(
        seq,
        0.0,
        0.0
    );

    if (!serial.write(frame))
    {
        serial.close_port();

        manager.on_disconnected(
            ConnectionManager::Clock::now()
        );

        return false;
    }

    // 6. 所有初始化操作均成功
    manager.on_connected();

    return true;
}

void handle_disconnect(
    SerialManager& serial,
    ConnectionManager& manager,
    CommandGate& gate,
    ConnectionManager::TimePoint now)
{
    // 清除历史速度指令
    gate.clear();

    // 关闭串口
    serial.close_port();

    // 更新状态并安排重连
    manager.on_disconnected(now);
}

void test_full_reconnect_integration()
{
    using Clock = ConnectionManager::Clock;
    using State = ConnectionState;
    using Milliseconds =
        std::chrono::milliseconds;

    SerialManager serial;
    TelemetryParser parser;
    ConnectionManager manager;
    CommandGate gate;

    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

    auto frame = fixture_frame();

    // ==================================
    // 阶段1：首次连接
    // ==================================

    assert(manager.should_connect(
        Clock::now()
    ));

    int result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    bool initialized = initialize_connection(
        serial,
        parser,
        manager,
        gate,
        slave_name,
        0
    );

    assert(initialized);

    ::close(slave_fd);

    assert(serial.is_open());
    assert(!manager.ready());

    std::cout
        << "First initialization: PASS\n";

    // ==================================
    // 阶段2：接收真实遥测数据
    // ==================================

    ssize_t n = ::write(
        master_fd,
        frame.data(),
        frame.size()
    );

    assert(n == 52);

    auto samples = receive_data(
        serial,
        parser,
        52
    );

    assert(samples.size() == 1);

    auto now = Clock::now();

    // 根据真实遥测帧中的故障标志更新状态
    manager.on_telemetry(
        now,
        (samples.front().flags & 0x08) != 0
    );

    assert(manager.ready());

    std::cout
        << "First telemetry received: PASS\n";

    // 接收正常速度指令
    bool accepted = gate.accept(
        0.3,
        0.5,
        now,
        manager.ready()
    );

    assert(accepted);

    auto cmd = gate.output(
        now,
        manager.ready()
    );

    assert(cmd.vx == 0.3);
    assert(cmd.wz == 0.5);

    std::cout
        << "Before disconnect command: "
        << cmd.vx << ", "
        << cmd.wz << '\n';

    // ==================================
    // 阶段3：模拟断线前存在半包
    // ==================================

    n = ::write(
        master_fd,
        frame.data(),
        20
    );

    assert(n == 20);

    samples = receive_data(
        serial,
        parser,
        20
    );

    assert(samples.empty());
    assert(parser.buffered_size() == 20);

    std::cout
        << "Buffer before disconnect: "
        << parser.buffered_size()
        << " bytes\n";

    // ==================================
    // 阶段4：模拟设备挂断
    // ==================================

    ::close(master_fd);

    master_fd = -1;

    std::vector<uint8_t> data;

    bool detected = false;

    for (int i = 0; i < 100; ++i)
    {
        if (!serial.read(data))
        {
            detected = true;
            break;
        }

        std::this_thread::sleep_for(
            Milliseconds(1)
        );
    }

    assert(detected);

    auto disconnect_time = Clock::now();

    handle_disconnect(
        serial,
        manager,
        gate,
        disconnect_time
    );

    assert(!serial.is_open());

    assert(
        manager.state() ==
        State::DISCONNECTED
    );

    assert(!manager.ready());

    // 此时Parser仍保留断线前半包
    assert(parser.buffered_size() == 20);

    std::cout
        << "Disconnect handled: PASS\n";

    // ==================================
    // 阶段5：判断重连时间
    // ==================================

    assert(!manager.should_connect(
        disconnect_time + Milliseconds(999)
    ));

    auto reconnect_time =
        disconnect_time + Milliseconds(1000);

    assert(manager.should_connect(
        reconnect_time
    ));

    // ==================================
    // 阶段6：创建新的PTY
    // ==================================

    result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    initialized = initialize_connection(
        serial,
        parser,
        manager,
        gate,
        slave_name,
        1
    );

    assert(initialized);

    ::close(slave_fd);

    // 验证历史Parser缓存已经被清除
    assert(parser.buffered_size() == 0);

    assert(
        manager.state() ==
        State::CONNECTED_NOT_READY
    );

    assert(!manager.ready());

    std::cout
        << "Buffer after reconnect: "
        << parser.buffered_size()
        << " bytes\n";

    std::cout
        << "Reconnect initialization: PASS\n";

    // ==================================
    // 阶段7：接收新连接的有效遥测
    // ==================================

    n = ::write(
        master_fd,
        frame.data(),
        frame.size()
    );

    assert(n == 52);

    samples = receive_data(
        serial,
        parser,
        52
    );

    assert(samples.size() == 1);
    assert(parser.buffered_size() == 0);

    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);

    auto telemetry_time =
        reconnect_time + Milliseconds(10);

    manager.on_telemetry(
        telemetry_time,
        (samples.front().flags & 0x08) != 0
    );

    assert(manager.ready());

    std::cout
        << "New telemetry received: PASS\n";

    // ==================================
    // 阶段8：验证历史速度不会恢复
    // ==================================

    cmd = gate.output(
        telemetry_time,
        manager.ready()
    );

    assert(is_zero_command(cmd));

    std::cout
        << "Command after reconnect: "
        << cmd.vx << ", "
        << cmd.wz << '\n';

    // ==================================
    // 阶段9：接收新的速度指令
    // ==================================

    auto command_time =
        reconnect_time + Milliseconds(20);

    accepted = gate.accept(
        0.2,
        -0.3,
        command_time,
        manager.ready()
    );

    assert(accepted);

    cmd = gate.output(
        command_time,
        manager.ready()
    );

    assert(cmd.vx == 0.2);
    assert(cmd.wz == -0.3);

    std::cout
        << "New command: "
        << cmd.vx << ", "
        << cmd.wz << '\n';

    // ==================================
    // 阶段10：释放资源
    // ==================================

    handle_disconnect(
        serial,
        manager,
        gate,
        command_time
    );

    ::close(master_fd);

    assert(!serial.is_open());
    assert(!manager.ready());

    std::cout
        << "test_full_reconnect_integration: PASS\n";
}

int main()
{
    // D34：双向通信
    test_receive_integration();
    test_send_integration();

    // D35：断线重连
    test_reconnect_integration();

    // D35：速度指令安全联动
    test_motor_fault_command_integration();
    test_telemetry_timeout_command_integration();
    test_reconnect_command_integration();

    // D35：五模块完整联合测试
    test_full_reconnect_integration();

    std::cout
        << "All integration tests passed!\n";

    return 0;
}