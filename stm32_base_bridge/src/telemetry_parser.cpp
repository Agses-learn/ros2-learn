#include "telemetry_parser.hpp"

#include <iostream>
#include <iomanip>
#include <stdexcept>

std::vector<Sample> TelemetryParser::feed(
    const std::vector<uint8_t>& data)
{
    buffer_.insert(
        buffer_.end(),
        data.begin(),
        data.end());

    if (buffer_.size() > MAX_BUFFER_SIZE)
    {
        std::size_t excess =
            buffer_.size() - MAX_BUFFER_SIZE;

        discarded_bytes_ += excess;
        consume(excess);
    }

    std::vector<Sample> samples;

    while (true)
    {
        if (!align_header())
        {
            break;
        }

        if (buffer_.size() < 7)
        {
            break;
        }

        if (buffer_[2] != 0x03 ||
            buffer_[3] != 0x01 ||
            buffer_[6] != 43)
        {
            ++format_errors_;

            consume(1);
            continue;
        }

        if (buffer_.size() < 52)
        {
            break;
        }

        std::vector<uint8_t> frame(
            buffer_.begin(),
            buffer_.begin() + 52);

        try
        {
            Sample sample = decode_telemetry(frame);

            samples.push_back(sample);
        }
        catch (const std::invalid_argument&)
        {
            ++crc_errors_;

            consume(1);
            continue;
        }

        consume(52);
    }

    return samples;
}

int TelemetryParser::find_header() const
{
    for (std::size_t i = 0;
         i + 1 < buffer_.size();
         ++i)
    {
        if (buffer_[i] == 0xA5 &&
            buffer_[i + 1] == 0x5A)
        {
            return static_cast<int>(i);
        }
    }

    return -1;
}

bool TelemetryParser::align_header()
{
    int start = find_header();

    if (start == -1)
    {
        if (!buffer_.empty() &&
            buffer_.back() == 0xA5)
        {
            discarded_bytes_ += buffer_.size() - 1;

            consume(buffer_.size() - 1);
        }
        else
        {
            discarded_bytes_ += buffer_.size();

            buffer_.clear();
        }

        return false;
    }

    discarded_bytes_ += static_cast<std::size_t>(start);

    consume(static_cast<std::size_t>(start));

    return true;
}

void TelemetryParser::consume(std::size_t count)
{
    if (count > buffer_.size())
    {
        return;
    }

    buffer_.erase(
        buffer_.begin(),
        buffer_.begin() + count);
}

std::size_t TelemetryParser::buffered_size() const
{
    return buffer_.size();
}

std::size_t TelemetryParser::crc_errors() const
{
    return crc_errors_;
}

std::size_t TelemetryParser::format_errors() const
{
    return format_errors_;
}

std::size_t TelemetryParser::discarded_bytes() const
{
    return discarded_bytes_;
}

void TelemetryParser::print_buffer() const
{
    for (uint8_t byte : buffer_)
    {
        std::cout << std::hex
                  << std::setw(2)
                  << std::setfill('0')
                  << static_cast<int>(byte)
                  << ' ';
    }

    std::cout << std::dec << '\n';
}

void TelemetryParser::clear_buffer()
{
    buffer_.clear();
}
