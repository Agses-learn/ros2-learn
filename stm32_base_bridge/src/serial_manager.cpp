#include "serial_manager.hpp"

#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <iostream>
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <chrono>

SerialManager::~SerialManager()
{
    close_port();
}

bool SerialManager::is_open() const
{
    return fd_ >= 0;
}

void SerialManager::close_port()
{
    if (fd_ >= 0)
    {
        ::close(fd_);

        fd_ = -1;
    }
}

bool SerialManager::open_port(const std::string& port)
{
    // 已经打开设备，不允许重复打开
    if (is_open())
    {
        return false;
    }

    // 打开串口设备
    fd_ = ::open(
        port.c_str(),
        O_RDWR | O_NOCTTY | O_NONBLOCK);

    if (fd_ < 0)
    {
        std::cerr << "Open failed: "
                  << std::strerror(errno)
                  << '\n';

        return false;
    }

    // 配置串口参数
    if (!configure_port())
    {
        close_port();

        return false;
    }

    return true;
}

bool SerialManager::configure_port()
{
    struct termios tty{};

    // 获取当前配置
    if (tcgetattr(fd_, &tty) < 0)
    {
        std::cerr << "tcgetattr failed: "
                  << std::strerror(errno)
                  << '\n';

        return false;
    }

    // 原始模式
    cfmakeraw(&tty);

    // 设置波特率
    if (cfsetispeed(&tty, B115200) < 0 ||
        cfsetospeed(&tty, B115200) < 0)
    {
        std::cerr << "Set baudrate failed: "
                  << std::strerror(errno)
                  << '\n';

        return false;
    }

    // 8个数据位
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;

    // 无奇偶校验
    tty.c_cflag &= ~PARENB;

    // 1个停止位
    tty.c_cflag &= ~CSTOPB;

    // 启用接收，忽略调制解调器控制线
    tty.c_cflag |= CREAD | CLOCAL;

    // 禁用硬件流控
    tty.c_cflag &= ~CRTSCTS;

    // 禁用软件流控
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);

    // 非规范模式读取参数
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    // 应用配置
    if (tcsetattr(fd_, TCSANOW, &tty) < 0)
    {
        std::cerr << "tcsetattr failed: "
                  << std::strerror(errno)
                  << '\n';

        return false;
    }

    return true;
}

bool SerialManager::read(std::vector<uint8_t>& data)
{
    // 1. 清除上一次读取结果
    data.clear();

    // 2. 检查串口状态
    if (!is_open())
    {
        return false;
    }

    // 检查串口事件
    struct pollfd pfd{};

    pfd.fd = fd_;
    pfd.events = POLLIN;

    int ret = ::poll(&pfd, 1, 0);

    // 1. poll系统调用失败
    if (ret < 0)
    {
        if (errno == EINTR)
        {
            return true;
        }

        std::cerr << "Serial read poll failed: "
                << std::strerror(errno)
                << '\n';

        return false;
    }

    // 2. 当前没有任何事件
    if (ret == 0)
    {
        return true;
    }

    // 3. 检查设备异常
    if (pfd.revents &
        (POLLERR | POLLHUP | POLLNVAL))
    {
        std::cerr << "Serial read device error\n";

        return false;
    }

    // 4. 当前没有可读事件
    if (!(pfd.revents & POLLIN))
    {
        return true;
    }

    // 3. 创建临时接收缓存
    uint8_t buffer[4096];

    // 4. 读取串口数据
    ssize_t n = ::read(
        fd_,
        buffer,
        sizeof(buffer));

    // 5. 成功读取数据
    if (n > 0)
    {
        data.assign(buffer, buffer + n);

        return true;
    }

    // 6. 当前没有数据
    if (n == 0)
    {
        return true;
    }

    // 7. 暂时没有可读数据
    if (errno == EAGAIN ||
        errno == EWOULDBLOCK)
    {
        return true;
    }

    // 8. 系统调用被中断
    if (errno == EINTR)
    {
        return true;
    }

    // 9. 其他I/O错误
    std::cerr << "Serial read failed: "
              << std::strerror(errno)
              << '\n';

    return false;
}

bool SerialManager::write(
    const std::vector<uint8_t>& data)
{
    // 1. 检查串口状态
    if (!is_open())
    {
        return false;
    }

    // 2. 设置整个写入操作的截止时间
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(20);

    // 3. 记录累计写入的字节数
    std::size_t offset = 0;

    while (offset < data.size())
    {
        // 4. 检查是否超过总时间限制
        if (std::chrono::steady_clock::now() >= deadline)
        {
            std::cerr << "Serial write timeout\n";

            return false;
        }

        // 5. 尝试写入剩余数据
        ssize_t n = ::write(
            fd_,
            data.data() + offset,
            data.size() - offset
        );

        // 6. 成功写入部分或全部数据
        if (n > 0)
        {
            offset += static_cast<std::size_t>(n);

            continue;
        }

        // 7. 系统调用被信号中断
        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        // 8. 判断是否发生严重写入错误
        if (n < 0 &&
            errno != EAGAIN &&
            errno != EWOULDBLOCK)
        {
            std::cerr << "Serial write failed: "
                      << std::strerror(errno)
                      << '\n';

            return false;
        }

        // 9. 暂时无法写入，计算剩余时间
        const auto now =
            std::chrono::steady_clock::now();

        if (now >= deadline)
        {
            std::cerr << "Serial write timeout\n";

            return false;
        }

        const auto remaining =
            std::chrono::ceil<std::chrono::milliseconds>(
                deadline - now
            ).count();

        // 10. 等待串口恢复可写
        struct pollfd pfd{};

        pfd.fd = fd_;
        pfd.events = POLLOUT;

        int ret = ::poll(
            &pfd,
            1,
            static_cast<int>(remaining)
        );

        // 11. poll等待超时
        if (ret == 0)
        {
            std::cerr << "Serial write timeout\n";

            return false;
        }

        // 12. poll系统调用失败
        if (ret < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            std::cerr << "Serial poll failed: "
                      << std::strerror(errno)
                      << '\n';

            return false;
        }

        // 13. 检查设备异常事件
        if (pfd.revents &
            (POLLERR | POLLHUP | POLLNVAL))
        {
            std::cerr << "Serial poll device error\n";

            return false;
        }

        // 14. 检查可写事件
        if (!(pfd.revents & POLLOUT))
        {
            return false;
        }

        // 串口可写，进入下一轮循环
    }

    // 15. 所有数据均已写入
    return true;
}

bool SerialManager::flush_input()
{
    if (!is_open())
    {
        return false;
    }

    if (::tcflush(fd_, TCIFLUSH) < 0)
    {
        std::cerr << "Serial flush input failed: "
                  << std::strerror(errno)
                  << '\n';

        return false;
    }

    return true;
}
