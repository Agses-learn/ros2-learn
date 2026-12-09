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

int main()
{
    test_receive_integration();

    test_send_integration();
    std::cout << "All integration tests passed!\n";

    return 0;
}