#ifndef STM32_BASE_BRIDGE_SERIAL_MANAGER_HPP
#define STM32_BASE_BRIDGE_SERIAL_MANAGER_HPP

#include <string>
#include <vector>
#include <cstdint>

class SerialManager
{
public:
    SerialManager() = default;

    ~SerialManager();

    // 禁止复制
    SerialManager(const SerialManager&) = delete;

    SerialManager& operator=(
        const SerialManager&) = delete;

    bool open_port(const std::string& port);

    void close_port();

    bool is_open() const;

    bool read(std::vector<uint8_t>& data);

    bool write(const std::vector<uint8_t>& data);

    bool flush_input();

private:
    bool configure_port();

    int fd_{-1};
};

#endif