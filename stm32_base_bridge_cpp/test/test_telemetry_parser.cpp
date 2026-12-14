#include <vector>
#include <iostream>
#include <cassert>
#include <random>
#include <algorithm>

#include "protocol.hpp"
#include "telemetry_parser.hpp"
#include "test_fixture.hpp"

void test_all_split_points()
{
    auto frame = fixture_frame();

    for (std::size_t i = 1; i < frame.size(); ++i)
    {
        TelemetryParser parser;
        // 构造第一部分数据
        std::vector<uint8_t> part1(
            frame.begin(),
            frame.begin() + i);

        // 构造第二部分数据
        std::vector<uint8_t> part2(
            frame.begin() + i,
            frame.end());

        auto samples1 = parser.feed(part1);

        assert(samples1.empty());
        assert(parser.buffered_size() == i);

        auto samples2 = parser.feed(part2);

        assert(samples2.size() == 1);
        assert(parser.buffered_size() == 0);

        assert(samples2[0].sequence == 65535);

        std::cout << "Split " << i
                  << ": PASS\n";
    }

    std::cout << "All split points passed!\n";
}
void test_buffer_limit()
{
    TelemetryParser parser;

    auto data = fixture_frame();

    // 在正常帧后面追加8192字节干扰数据
    data.insert(
        data.end(),
        8192,
        0x78);

    assert(data.size() == 8244);

    auto samples = parser.feed(data);

    assert(samples.empty());
    assert(parser.buffered_size() == 0);
    assert(parser.discarded_bytes() == 8244);

    std::cout << "test_buffer_limit: PASS\n";
}
void test_merged_frames()
{
    TelemetryParser parser;

    auto frame = fixture_frame();

    std::vector<uint8_t> data = frame;

    // 追加第二帧
    data.insert(
        data.end(),
        frame.begin(),
        frame.end());

    auto samples = parser.feed(data);

    assert(samples.size() == 2);
    assert(parser.buffered_size() == 0);

    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);
    assert(parser.discarded_bytes() == 0);

    std::cout << "test_merged_frames: PASS\n";
}
// 完整帧与半帧混合测试
void test_mixed_frames()
{
    TelemetryParser parser;

    auto frame = fixture_frame();

    std::vector<uint8_t> data1 = frame;

    data1.insert(
        data1.end(),
        frame.begin(),
        frame.begin() + 20);

    std::vector<uint8_t> data2(
        frame.begin() + 20,
        frame.end());

    auto samples1 = parser.feed(data1);

    assert(samples1.size() == 1);
    assert(parser.buffered_size() == 20);

    auto samples2 = parser.feed(data2);

    assert(samples2.size() == 1);
    assert(parser.buffered_size() == 0);

    std::cout << "test_mixed_frames: PASS\n";
}

// 错误恢复及统计测试
void test_error_recovery()
{
    TelemetryParser parser;

    auto good = fixture_frame();

    auto bad_crc = good;
    bad_crc[22] ^= 0x40;

    auto bad_format = good;
    bad_format[2] = 0x02;

    std::vector<uint8_t> data = {
        0x11, 0x22, 0x33
    };

    data.insert(
        data.end(),
        bad_crc.begin(),
        bad_crc.end());

    data.insert(
        data.end(),
        bad_format.begin(),
        bad_format.end());

    data.insert(
        data.end(),
        good.begin(),
        good.end());

    auto samples = parser.feed(data);

    assert(samples.size() == 1);
    assert(parser.crc_errors() == 1);
    assert(parser.format_errors() == 1);
    assert(parser.discarded_bytes() == 105);
    assert(parser.buffered_size() == 0);

    std::cout << "test_error_recovery: PASS\n";
}

// 大量干扰数据恢复测试
void test_bounded_noise()
{
    TelemetryParser parser;

    std::vector<uint8_t> noise(100000, 0x78);

    noise.push_back(0xA5);

    auto samples1 = parser.feed(noise);

    assert(samples1.empty());
    assert(parser.buffered_size() == 1);
    assert(parser.discarded_bytes() == 100000);

    auto frame = fixture_frame();

    std::vector<uint8_t> remaining(
        frame.begin() + 1,
        frame.end());

    auto samples2 = parser.feed(remaining);

    assert(samples2.size() == 1);
    assert(parser.buffered_size() == 0);

    std::cout << "test_bounded_noise: PASS\n";
}

// 空数据输入边界测试
void test_empty_input()
{
    TelemetryParser parser;

    // 空缓存 + 空输入
    auto samples1 = parser.feed({});

    assert(samples1.empty());
    assert(parser.buffered_size() == 0);

    auto frame = fixture_frame();

    std::vector<uint8_t> part1(
        frame.begin(),
        frame.begin() + 20);

    auto samples2 = parser.feed(part1);

    assert(samples2.empty());
    assert(parser.buffered_size() == 20);

    // 半帧缓存 + 空输入
    auto samples3 = parser.feed({});

    assert(samples3.empty());
    assert(parser.buffered_size() == 20);

    // 补齐剩余数据
    std::vector<uint8_t> part2(
        frame.begin() + 20,
        frame.end());

    auto samples4 = parser.feed(part2);

    assert(samples4.size() == 1);
    assert(parser.buffered_size() == 0);

    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);
    assert(parser.discarded_bytes() == 0);

    std::cout << "test_empty_input: PASS\n";
}
void test_continuous_stream()
{
    TelemetryParser parser;

    auto good = fixture_frame();

    auto bad = good;
    bad[22] ^= 0x40;

    // 模拟连续串口字节流
    std::vector<uint8_t> stream;

    // 两帧正常数据
    stream.insert(
        stream.end(),
        good.begin(),
        good.end());

    stream.insert(
        stream.end(),
        good.begin(),
        good.end());

    // 一帧CRC错误数据
    stream.insert(
        stream.end(),
        bad.begin(),
        bad.end());

    // 再追加两帧正常数据
    stream.insert(
        stream.end(),
        good.begin(),
        good.end());

    stream.insert(
        stream.end(),
        good.begin(),
        good.end());

    // 固定种子的随机数生成器
    std::mt19937 rng(42);

    std::uniform_int_distribution<int> dist(1, 80);

    std::size_t offset = 0;
    std::size_t total_samples = 0;

    while (offset < stream.size())
    {
        // 模拟本次串口读取长度
        std::size_t chunk_size = dist(rng);

        // 防止读取长度超过剩余数据
        chunk_size = std::min(
            chunk_size,
            stream.size() - offset);

        std::vector<uint8_t> chunk(
            stream.begin() + offset,
            stream.begin() + offset + chunk_size);

        auto samples = parser.feed(chunk);

        total_samples += samples.size();

        offset += chunk_size;

        std::cout << "Read: " << chunk_size
                  << ", Samples: " << samples.size()
                  << ", Buffer: " << parser.buffered_size()
                  << '\n';
    }

    assert(total_samples == 4);
    assert(parser.crc_errors() == 1);
    assert(parser.format_errors() == 0);
    assert(parser.discarded_bytes() == 51);
    assert(parser.buffered_size() == 0);

    std::cout << "Total samples: "
              << total_samples << '\n';

    std::cout << "test_continuous_stream: PASS\n";
}

void test_clear_buffer()
{
    TelemetryParser parser;

    auto frame = fixture_frame();

    // 1. 模拟断线前收到20字节半包
    std::vector<uint8_t> partial(
        frame.begin(),
        frame.begin() + 20
    );

    auto samples = parser.feed(partial);

    assert(samples.empty());
    assert(parser.buffered_size() == 20);

    std::cout << "Before clear: "
              << parser.buffered_size()
              << " bytes\n";

    // 2. 模拟重新连接时清除旧缓存
    parser.clear_buffer();

    assert(parser.buffered_size() == 0);

    std::cout << "After clear: "
              << parser.buffered_size()
              << " bytes\n";

    // 3. 模拟新连接收到完整遥测帧
    samples = parser.feed(frame);

    assert(samples.size() == 1);
    assert(parser.buffered_size() == 0);

    assert(parser.crc_errors() == 0);
    assert(parser.format_errors() == 0);

    std::cout << "New frame decoded: PASS\n";

    std::cout << "test_clear_buffer: PASS\n";
}

int main()
{
    test_all_split_points();

    test_merged_frames();

    test_mixed_frames();

    test_error_recovery();

    test_bounded_noise();

    test_buffer_limit();

    test_empty_input();

    // D35 新增：缓存清理测试
    test_clear_buffer();

    std::cout << "All tests passed!\n";

    return 0;
}