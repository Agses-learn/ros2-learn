#include "serial_manager.hpp"
#include <iostream>
#include <cassert>
#include <pty.h>
#include <unistd.h>
#include <chrono>
#include <thread>
#include <iomanip>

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

int main()
{
    // D33 测试
    test_initial_state();
    test_nonexistent_port();
    test_invalid_device();
    test_repeated_close();

    // D34 新增测试
    test_read_when_closed();
    test_read_clear_old_data();

    test_open_pty();
    test_read_pty();

    std::cout << "All tests passed!\n";

    return 0;
}