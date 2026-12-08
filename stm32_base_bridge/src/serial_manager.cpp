#include "serial_manager.hpp"

#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <iostream>
#include <cerrno>
#include <cstring>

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
