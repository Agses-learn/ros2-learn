#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

#include "protocol.hpp"

class TelemetryParser
{
public:
    std::vector<Sample> feed(
        const std::vector<uint8_t>& data);

    std::size_t buffered_size() const;

    std::size_t crc_errors() const;

    std::size_t format_errors() const;

    std::size_t discarded_bytes() const;

    void print_buffer() const;

    void clear_buffer();

private:
    int find_header() const;

    bool align_header();

    void consume(std::size_t count);

    static constexpr std::size_t MAX_BUFFER_SIZE = 8192;

    std::vector<uint8_t> buffer_;

    std::size_t crc_errors_{0};

    std::size_t format_errors_{0};

    std::size_t discarded_bytes_{0};
};
