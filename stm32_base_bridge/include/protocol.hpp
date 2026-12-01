#ifndef PROTOCOL_HPP
#define PROTOCOL_HPP

struct Sample
{
public:
    uint16_t sequence;
    uint32_t timestamp_ms;
    uint8_t flags;

    double x;
    double y;
    double yaw;

    double vx;
    double vy;
    double wz;

    std::array<double, 3> accel;
    std::array<double, 3> gyro;

    double temperature;
};

std::vector<uint8_t> encode_command(uint16_t sequence, double linear_x, double angular_z);
Sample decode_telemetry(const std::vector<uint8_t> &frame);
std::vector<uint8_t> fixture_frame();

uint16_t read_u16_le(const uint8_t* data);
uint32_t read_u32_le(const uint8_t* data);
int16_t read_i16_le(const uint8_t* data);
int32_t read_i32_le(const uint8_t* data);
uint16_t crc16(const uint8_t* data, std::size_t length);

#endif
