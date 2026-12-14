#include "serial_manager.hpp"
#include <iostream>
#include <cassert>
#include <pty.h>
#include <unistd.h>
#include <chrono>
#include <thread>
#include <iomanip>
#include <fcntl.h>
#include <cerrno>
#include <poll.h>

void test_initial_state();
// 1. 测试初始状态
void test_initial_state()
{
    SerialManager serial;

    assert(!serial.is_open());

    std::cout << "test_initial_state: PASS\n";
}

// 2. 测试不存在的设备
void test_nonexistent_port()
{
    SerialManager serial;

    bool result = serial.open_port(
        "/dev/nonexistent_serial");

    assert(!result);
    assert(!serial.is_open());

    std::cout << "test_nonexistent_port: PASS\n";
}

// 3. 测试非串口设备
void test_invalid_device()
{
    SerialManager serial;

    bool result = serial.open_port("/dev/null");

    assert(!result);
    assert(!serial.is_open());

    // 再次尝试打开，验证失败后可以重新进入初始化流程
    result = serial.open_port("/dev/null");

    assert(!result);
    assert(!serial.is_open());

    std::cout << "test_invalid_device: PASS\n";
}

// 4. 测试重复关闭
void test_repeated_close()
{
    SerialManager serial;

    serial.close_port();
    serial.close_port();

    assert(!serial.is_open());

    std::cout << "test_repeated_close: PASS\n";
}

void test_read_when_closed()
{
    SerialManager serial;

    std::vector<uint8_t> data;

    bool result = serial.read(data);

    assert(!result);
    assert(data.empty());
    assert(!serial.is_open());

    std::cout << "test_read_when_closed: PASS\n";
}

void test_read_clear_old_data()
{
    SerialManager serial;

    // 模拟上一次读取后残留的数据
    std::vector<uint8_t> data = {
        0xA5, 0x5A, 0x03, 0x01
    };

    assert(data.size() == 4);

    bool result = serial.read(data);

    assert(!result);
    assert(data.empty());

    std::cout << "test_read_clear_old_data: PASS\n";
}

void test_open_pty()
{
    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

    // 1. 创建一对伪终端
    int result = openpty(
        &master_fd,
        &slave_fd,
        slave_name,
        nullptr,
        nullptr
    );

    assert(result == 0);

    std::cout << "Master fd: "
              << master_fd << '\n';

    std::cout << "Slave fd: "
              << slave_fd << '\n';

    std::cout << "Slave name: "
              << slave_name << '\n';

    // 2. 使用 SerialManager 打开 Slave
    SerialManager serial;

    bool opened = serial.open_port(slave_name);

    assert(opened);
    assert(serial.is_open());

    // 3. 关闭 openpty 创建的 Slave fd
    ::close(slave_fd);

    // 4. 关闭 SerialManager 自己打开的 fd
    serial.close_port();

    assert(!serial.is_open());

    // 5. 释放 Master fd
    ::close(master_fd);

    std::cout << "test_open_pty: PASS\n";
}

void test_read_pty()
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

    // 3. 验证无数据时的读取行为
    std::vector<uint8_t> rx_data;

    bool success = serial.read(rx_data);

    assert(success);
    assert(rx_data.empty());

    std::cout << "No data read: PASS\n";

    // 4. 构造待发送的二进制数据
    const std::vector<uint8_t> tx_data = {
        0xA5, 0x5A, 0x0D, 0x0A,
        0x11, 0x13, 0x00, 0xFF
    };

    // 5. 模拟STM32发送数据
    ssize_t written = ::write(
        master_fd,
        tx_data.data(),
        tx_data.size()
    );

    assert(written ==
           static_cast<ssize_t>(tx_data.size()));

    // 6. 循环读取并累计数据
    std::vector<uint8_t> received;

    for (int i = 0; i < 100; ++i)
    {
        success = serial.read(rx_data);

        assert(success);

        received.insert(
            received.end(),
            rx_data.begin(),
            rx_data.end()
        );

        if (received.size() >= tx_data.size())
        {
            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    // 7. 验证数据完全一致
    assert(received == tx_data);

    std::cout << "Received: ";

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

    // 8. 验证读取完毕后没有残留数据
    success = serial.read(rx_data);

    assert(success);
    assert(rx_data.empty());

    // 9. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout << "test_read_pty: PASS\n";
}

void test_write_when_closed()
{
    SerialManager serial;

    const std::vector<uint8_t> data = {
        0xA5, 0x5A, 0x01, 0x02
    };

    bool result = serial.write(data);

    assert(!result);
    assert(!serial.is_open());

    std::cout << "test_write_when_closed: PASS\n";
}

void test_write_empty()
{
    int master_fd = -1;
    int slave_fd = -1;

    char slave_name[256]{};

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

    // 创建空数据
    const std::vector<uint8_t> data;

    // 发送空数据
    bool success = serial.write(data);

    assert(success);
    assert(serial.is_open());

    serial.close_port();

    ::close(master_fd);

    std::cout << "test_write_empty: PASS\n";
}

void test_write_pty()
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

    // 2. 打开Slave串口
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

    // 4. 构造待发送数据
    const std::vector<uint8_t> tx_data = {
        0xA5, 0x5A, 0x0D, 0x0A,
        0x11, 0x13, 0x00, 0xFF
    };

    // 5. 通过SerialManager发送
    bool success = serial.write(tx_data);

    assert(success);

    // 6. 模拟STM32接收数据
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

        if (received.size() >= tx_data.size())
        {
            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    // 7. 验证数据完全一致
    assert(received == tx_data);

    std::cout << "Master received: ";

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

    std::cout << "test_write_pty: PASS\n";
}

void test_write_timeout()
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

    // 3. 构造1MB数据
    const std::vector<uint8_t> data(
        1024 * 1024,
        0xA5
    );

    // 4. 记录写入开始时间
    const auto start =
        std::chrono::steady_clock::now();

    // 5. 尝试发送全部数据
    // 注意：Master端不读取任何数据
    bool success = serial.write(data);

    // 6. 计算整个写入操作的耗时
    const auto end =
        std::chrono::steady_clock::now();

    const auto elapsed =
        std::chrono::duration_cast<
            std::chrono::milliseconds
        >(end - start).count();

    std::cout << "Write size: "
              << data.size()
              << " bytes\n";

    std::cout << "Write elapsed: "
              << elapsed
              << " ms\n";

    // 7. 验证超时返回
    assert(!success);

    // 允许毫秒取整及系统调度误差
    assert(elapsed >= 19);
    assert(elapsed < 200);

    // 8. 验证资源状态
    assert(serial.is_open());

    // 9. 释放资源
    serial.close_port();

    ::close(master_fd);

    std::cout << "test_write_timeout: PASS\n";
}

void test_read_hangup()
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

    // 3. 验证正常连接时无数据读取
    std::vector<uint8_t> data;

    bool success = serial.read(data);

    assert(success);
    assert(data.empty());

    std::cout
        << "Before hangup: read success\n";

    // 4. 模拟STM32断开连接
    ::close(master_fd);

    master_fd = -1;

    // 5. 检测设备异常
    bool detected = false;

    for (int i = 0; i < 100; ++i)
    {
        success = serial.read(data);

        if (!success)
        {
            detected = true;

            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    assert(detected);
    assert(data.empty());

    std::cout
        << "After hangup: read failed\n";

    // 6. 此时SerialManager仍持有fd
    assert(serial.is_open());

    // 7. 主动释放串口资源
    serial.close_port();

    assert(!serial.is_open());

    std::cout << "test_read_hangup: PASS\n";
}

void test_flush_when_closed()
{
    SerialManager serial;

    assert(!serial.is_open());

    bool success = serial.flush_input();

    assert(!success);

    std::cout
        << "test_flush_when_closed: PASS\n";
}

void test_flush_input()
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

    bool opened = serial.open_port(slave_name);

    assert(opened);

    // 暂时保留slave_fd，
    // 用于确认旧数据已经到达接收缓冲区

    // 2. 模拟旧数据
    const std::vector<uint8_t> old_data = {
        0x11, 0x22, 0x33, 0x44
    };

    ssize_t n = ::write(
        master_fd,
        old_data.data(),
        old_data.size()
    );

    assert(n == 4);

    // 3. 确认旧数据已经到达
    struct pollfd pfd{};

    pfd.fd = slave_fd;
    pfd.events = POLLIN;

    int ret = ::poll(&pfd, 1, 100);

    assert(ret == 1);
    assert(pfd.revents & POLLIN);

    std::cout
        << "Old data available: PASS\n";

    // 4. 清除内核接收缓冲区
    bool success = serial.flush_input();

    assert(success);

    std::vector<uint8_t> data;

    success = serial.read(data);

    assert(success);
    assert(data.empty());

    std::cout
        << "After flush: "
        << data.size()
        << " bytes\n";

    // 5. 模拟新数据
    const std::vector<uint8_t> new_data = {
        0xA5, 0x5A, 0x01, 0x02
    };

    n = ::write(
        master_fd,
        new_data.data(),
        new_data.size()
    );

    assert(n == 4);

    // 6. 接收新数据
    std::vector<uint8_t> received;

    for (int i = 0; i < 100; ++i)
    {
        success = serial.read(data);

        assert(success);

        received.insert(
            received.end(),
            data.begin(),
            data.end()
        );

        if (received.size() >= new_data.size())
        {
            break;
        }

        std::this_thread::sleep_for(
            std::chrono::milliseconds(1)
        );
    }

    // 7. 验证只收到新数据
    assert(received == new_data);

    std::cout
        << "New data received: PASS\n";

    // 8. 释放资源
    serial.close_port();

    ::close(slave_fd);
    ::close(master_fd);

    std::cout << "test_flush_input: PASS\n";
}

int main()
{
    test_initial_state();

    test_nonexistent_port();

    test_invalid_device();

    test_repeated_close();

    test_read_when_closed();

    test_read_clear_old_data();

    test_open_pty();

    test_read_pty();

    test_write_when_closed();

    test_write_empty();

    test_write_pty();

    test_write_timeout();

    // D35：设备挂断测试
    test_read_hangup();

    // D35：接收缓冲区清理测试
    test_flush_when_closed();

    test_flush_input();

    std::cout << "All tests passed!\n";

    return 0;
}