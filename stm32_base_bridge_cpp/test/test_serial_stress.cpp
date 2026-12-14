#include "serial_manager.hpp"
#include "telemetry_parser.hpp"
#include "protocol.hpp"
#include "test_fixture.hpp"

#include <pty.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>

#include <cassert>
#include <iostream>
#include <iomanip>
#include <thread>
#include <chrono>
#include <vector>
#include <cstdint>
#include <cerrno>
#include <atomic>

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

constexpr std::size_t FRAME_COUNT = 10000;

constexpr std::size_t FRAME_SIZE = 52;

std::vector<uint8_t> make_stress_frame(
    uint16_t sequence)
{
    auto frame = fixture_frame();

    assert(frame.size() == FRAME_SIZE);

    // 修改序列号，小端字节序
    frame[4] = static_cast<uint8_t>(
        sequence & 0xFF
    );

    frame[5] = static_cast<uint8_t>(
        (sequence >> 8) & 0xFF
    );

    // 重新计算CRC
    uint16_t crc = crc16(
        frame.data() + 2,
        48
    );

    frame[50] = static_cast<uint8_t>(
        crc & 0xFF
    );

    frame[51] = static_cast<uint8_t>(
        (crc >> 8) & 0xFF
    );

    return frame;
}

bool write_all(
    int fd,
    const std::vector<uint8_t>& data)
{
    std::size_t offset = 0;

    const auto deadline =
        Clock::now() + Milliseconds(1000);

    while (offset < data.size())
    {
        if (Clock::now() >= deadline)
        {
            return false;
        }

        ssize_t n = ::write(
            fd,
            data.data() + offset,
            data.size() - offset
        );

        if (n > 0)
        {
            offset += static_cast<std::size_t>(n);

            continue;
        }

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n < 0 &&
            errno != EAGAIN &&
            errno != EWOULDBLOCK)
        {
            return false;
        }

        struct pollfd pfd{};

        pfd.fd = fd;
        pfd.events = POLLOUT;

        int ret = ::poll(&pfd, 1, 10);

        if (ret < 0 && errno != EINTR)
        {
            return false;
        }

        if (ret > 0 &&
            (pfd.revents &
             (POLLERR | POLLHUP | POLLNVAL)))
        {
            return false;
        }
    }

    return true;
}

void test_serial_receive_stress()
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

    SerialManager serial;
    TelemetryParser parser;

    bool opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 2. 设置Master为非阻塞模式
    int flags = ::fcntl(master_fd, F_GETFL);

    assert(flags >= 0);

    result = ::fcntl(
        master_fd,
        F_SETFL,
        flags | O_NONBLOCK
    );

    assert(result == 0);

    // 3. 线程之间共享的状态变量
    std::atomic<bool> sender_done{false};
    std::atomic<bool> sender_failed{false};
    std::atomic<std::size_t> sent_count{0};

    auto start = Clock::now();

    // 4. 创建发送线程
    std::thread sender([&]()
    {
        for (std::size_t i = 0;
             i < FRAME_COUNT;
             ++i)
        {
            auto frame = make_stress_frame(
                static_cast<uint16_t>(i)
            );

            if (!write_all(master_fd, frame))
            {
                sender_failed = true;

                break;
            }

            ++sent_count;
        }

        sender_done = true;
    });

    // 5. 主线程持续接收数据
    std::size_t received_count = 0;
    std::size_t sequence_errors = 0;

    std::vector<uint8_t> data;

    bool read_failed = false;

    const auto deadline =
        start + std::chrono::seconds(10);

    while (Clock::now() < deadline)
    {
        if (!serial.read(data))
        {
            read_failed = true;

            break;
        }

        auto samples = parser.feed(data);

        for (const auto& sample : samples)
        {
            // 检查遥测序列号是否连续
            if (sample.sequence != received_count)
            {
                ++sequence_errors;
            }

            ++received_count;
        }

        if (sender_done &&
            received_count >= sent_count)
        {
            break;
        }

        // 暂时无数据时避免CPU空转
        if (data.empty())
        {
            std::this_thread::sleep_for(
                std::chrono::microseconds(100)
            );
        }
    }

    // 6. 等待发送线程退出
    sender.join();

    auto end = Clock::now();

    double elapsed =
        std::chrono::duration<double>(
            end - start
        ).count();

    // 7. 输出统计信息
    std::cout << std::fixed
              << std::setprecision(3);

    std::cout << "Sent frames: "
              << sent_count.load() << '\n';

    std::cout << "Received frames: "
              << received_count << '\n';

    std::cout << "Sequence errors: "
              << sequence_errors << '\n';

    std::cout << "CRC errors: "
              << parser.crc_errors() << '\n';

    std::cout << "Format errors: "
              << parser.format_errors() << '\n';

    std::cout << "Discarded bytes: "
              << parser.discarded_bytes() << '\n';

    std::cout << "Remaining buffer: "
              << parser.buffered_size() << '\n';

    std::cout << "Elapsed: "
              << elapsed << " s\n";

    std::cout << "Throughput: "
              << received_count / elapsed
              << " frames/s\n";

    // 8. 验收
    assert(!sender_failed);
    assert(!read_failed);

    assert(sent_count == FRAME_COUNT);
    assert(received_count == FRAME_COUNT);

    assert(sequence_errors == 0);
    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);
    assert(parser.discarded_bytes() == 0);
    assert(parser.buffered_size() == 0);

    // 9. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout
        << "test_serial_receive_stress: PASS\n";
}

void test_serial_send_stress()
{
    constexpr std::size_t COMMAND_SIZE = 13;

    constexpr std::size_t EXPECTED_BYTES =
        FRAME_COUNT * COMMAND_SIZE;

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

    SerialManager serial;

    bool opened = serial.open_port(slave_name);

    assert(opened);

    ::close(slave_fd);

    // 2. 设置Master为非阻塞模式
    int flags = ::fcntl(master_fd, F_GETFL);

    assert(flags >= 0);

    result = ::fcntl(
        master_fd,
        F_SETFL,
        flags | O_NONBLOCK
    );

    assert(result == 0);

    // 3. 提前生成预期数据流
    std::vector<uint8_t> expected;

    expected.reserve(EXPECTED_BYTES);

    for (std::size_t i = 0;
         i < FRAME_COUNT;
         ++i)
    {
        auto frame = encode_command(
            static_cast<uint16_t>(i),
            -0.2,
            0.3
        );

        assert(frame.size() == COMMAND_SIZE);

        expected.insert(
            expected.end(),
            frame.begin(),
            frame.end()
        );
    }

    // 4. 接收端容器及线程状态
    std::vector<uint8_t> received;

    received.reserve(EXPECTED_BYTES);

    std::atomic<bool> sender_done{false};
    std::atomic<bool> receiver_failed{false};

    auto start = Clock::now();

    // 5. 创建接收线程，模拟STM32
    std::thread receiver([&]()
    {
        uint8_t buffer[4096];

        auto deadline =
            start + std::chrono::seconds(10);

        while (Clock::now() < deadline)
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

                if (received.size() >
                    EXPECTED_BYTES)
                {
                    receiver_failed = true;

                    break;
                }
            }
            else if (n < 0 &&
                     errno != EAGAIN &&
                     errno != EWOULDBLOCK &&
                     errno != EINTR)
            {
                receiver_failed = true;

                break;
            }

            if (sender_done &&
                received.size() == EXPECTED_BYTES)
            {
                break;
            }

            if (n <= 0)
            {
                std::this_thread::sleep_for(
                    std::chrono::microseconds(100)
                );
            }
        }

        if (received.size() != EXPECTED_BYTES)
        {
            receiver_failed = true;
        }
    });

    // 6. 主线程持续发送控制指令
    std::size_t sent_count = 0;

    bool send_failed = false;

    for (std::size_t i = 0;
         i < FRAME_COUNT;
         ++i)
    {
        if (receiver_failed ||
            Clock::now() - start >=
                std::chrono::seconds(10))
        {
            send_failed = true;

            break;
        }

        auto frame = encode_command(
            static_cast<uint16_t>(i),
            -0.2,
            0.3
        );

        if (!serial.write(frame))
        {
            send_failed = true;

            break;
        }

        ++sent_count;
    }

    sender_done = true;

    // 7. 等待接收线程退出
    receiver.join();

    auto end = Clock::now();

    double elapsed =
        std::chrono::duration<double>(
            end - start
        ).count();

    // 8. 比较实际接收数据与预期数据
    bool data_match = received == expected;

    std::cout << std::fixed
              << std::setprecision(3);

    std::cout << "Sent command frames: "
              << sent_count << '\n';

    std::cout << "Expected bytes: "
              << expected.size() << '\n';

    std::cout << "Received bytes: "
              << received.size() << '\n';

    std::cout << "Received command frames: "
              << received.size() / COMMAND_SIZE
              << '\n';

    std::cout << "Data match: "
              << (data_match ? "PASS" : "FAIL")
              << '\n';

    std::cout << "Elapsed: "
              << elapsed << " s\n";

    std::cout << "Throughput: "
              << sent_count / elapsed
              << " frames/s\n";

    // 9. 验收
    assert(!send_failed);
    assert(!receiver_failed);

    assert(sent_count == FRAME_COUNT);

    assert(received.size() == EXPECTED_BYTES);

    assert(data_match);

    // 10. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout
        << "test_serial_send_stress: PASS\n";
}

int main()
{
    // 遥测数据接收压力测试
    test_serial_receive_stress();

    // 控制指令发送压力测试
    test_serial_send_stress();

    std::cout
        << "All stress tests passed!\n";

    return 0;
}