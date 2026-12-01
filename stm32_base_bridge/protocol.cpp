#include <cstdint>
#include <vector>
#include <cmath>
#include <stdexcept>
#include <iostream>
#include <iomanip>
#include <limits>

#include "protocol.hpp"

constexpr double accel_scale = 9.80665 / 16384.0;
constexpr double pi = 3.141592653589793;
constexpr double gyro_scale = pi / (16.4 * 180.0);

uint16_t read_u16_le(const uint8_t* data)
{
    return static_cast<uint16_t>(
        data[0] |
        (static_cast<uint16_t>(data[1]) << 8));
}

uint32_t read_u32_le(const uint8_t* data)
{
    return static_cast<uint32_t>(data[0]) |
          (static_cast<uint32_t>(data[1]) << 8) |
          (static_cast<uint32_t>(data[2]) << 16) |
          (static_cast<uint32_t>(data[3]) << 24);
}

int16_t read_i16_le(const uint8_t* data)
{
    return static_cast<int16_t>(
        read_u16_le(data));
}

int32_t read_i32_le(const uint8_t* data)
{
    return static_cast<int32_t>(
        read_u32_le(data));
}

uint16_t crc16(const uint8_t* data, std::size_t length)
{
    uint16_t crc = 0xFFFF;

    for (std::size_t i = 0; i < length; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]) << 8;

        for (int bit = 0; bit < 8; ++bit)
        {
            if (crc & 0x8000)
            {
                crc = static_cast<uint16_t>(
                    (crc << 1) ^ 0x1021);
            }
            else
            {
                crc = static_cast<uint16_t>(
                    crc << 1);
            }
        }
    }

    return crc;
}

std::vector<uint8_t> fixture_frame()
{
    std::vector<uint8_t> frame = {
        0xA5, 0x5A,             // Header
        0x03, 0x01,             // Version, Type
        0xFF, 0xFF,             // sequence = 65535
        0x2B,                   // payload length = 43

        0x40, 0xE2, 0x01, 0x00, // timestamp = 123456
        0x12,                   // flags

        0xD2, 0x04, 0x00, 0x00, // x = 1234
        0x3C, 0xF6, 0xFF, 0xFF, // y = -2500
        0x23, 0x06, 0x00, 0x00, // yaw = 1571
        0xC8, 0x00, 0x00, 0x00, // vx = 200
        0x00, 0x00, 0x00, 0x00, // vy = 0
        0xD4, 0xFE, 0xFF, 0xFF, // wz = -300

        0x00, 0x40,             // accel_x = 16384
        0x00, 0xC0,             // accel_y = -16384
        0x00, 0x20,             // accel_z = 8192

        0xA4, 0x00,             // gyro_x = 164
        0xB8, 0xFE,             // gyro_y = -328
        0x00, 0x00,             // gyro_z = 0

        0xE6, 0x09              // temperature = 2534
    };

    uint16_t crc = crc16(frame.data() + 2, 48);

    frame.push_back(crc & 0xFF);
    frame.push_back((crc >> 8) & 0xFF);

    return frame;
}

std::vector<uint8_t> encode_command(uint16_t sequence, double linear_x, double angular_z)
{
    if (!std::isfinite(linear_x) || !std::isfinite(angular_z))
    {
        throw std::invalid_argument("Non-finite command");
    }

    if (std::abs(linear_x) > 0.5 || std::abs(angular_z) > 3.0)
    {
        throw std::invalid_argument("Command exceeds limits");
    }

    int16_t linear = static_cast<int16_t>(std::round(linear_x * 1000.0));

    int16_t angular = static_cast<int16_t>(std::round(angular_z * 1000.0));

    std::vector<uint8_t> frame;

    frame.push_back(0xA5);
    frame.push_back(0x5A);
    frame.push_back(0x01);
    frame.push_back(0x02);
    frame.push_back(sequence & 0xFF);
    frame.push_back((sequence >> 8) & 0xFF);
    frame.push_back(0x04);
    frame.push_back(linear & 0xFF);
    frame.push_back((linear >> 8) & 0xFF);
    frame.push_back(angular & 0xFF);
    frame.push_back((angular >> 8) & 0xFF);

    uint16_t crc = crc16(frame.data() + 2, 9);
    // CRC按小端追加
    frame.push_back(crc & 0xFF);
    frame.push_back((crc >> 8) & 0xFF);

    return frame;
}

Sample decode_telemetry(const std::vector<uint8_t> &frame)
{
    if(frame.size() != 52 || frame[0] != 0xA5 || frame[1] != 0x5A || frame[2] != 0x03 || frame[3] != 0x01 || frame[6] != 43)
    {
    	throw std::invalid_argument("Unsupported telemetry frame");
    }

    uint16_t calculate_crc = crc16(frame.data() + 2, 48);
    uint16_t read_crc = read_u16_le(frame.data() + 50);
    if(calculate_crc != read_crc)
    {
        throw std::invalid_argument("Bad telemetry CRC");
    }

    Sample sample{};
    sample.sequence = read_u16_le(frame.data() + 4);
    sample.timestamp_ms = read_u32_le(frame.data() + 7);
    sample.flags = frame[11];
    sample.x = read_i32_le(frame.data() + 12) / 1000.0;
    sample.y = read_i32_le(frame.data() + 16) / 1000.0;
    sample.yaw = read_i32_le(frame.data() + 20) / 1000.0;
    sample.vx = read_i32_le(frame.data() + 24) / 1000.0;
    sample.vy = read_i32_le(frame.data() + 28) / 1000.0;
    sample.wz = read_i32_le(frame.data() + 32) / 1000.0;

    for (int i = 0; i < 3; ++i)
    {
        sample.accel[i] = read_i16_le(frame.data() + 36 + i * 2) * accel_scale;
    }
    for (int i = 0; i < 3; ++i)
    {
        sample.gyro[i] = read_i16_le(frame.data() + 42 + i * 2) * gyro_scale;
    }
    sample.temperature = read_i16_le(frame.data() + 48) / 100.0;

    return sample;
}

