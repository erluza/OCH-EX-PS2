#ifndef OCH_EX_NET_WIRE_CODEC_H
#define OCH_EX_NET_WIRE_CODEC_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace och::net {

constexpr std::int32_t k_max_varint_bytes = 5;
constexpr std::int32_t k_max_varlong_bytes = 10;
constexpr std::size_t k_max_string_bytes = 32767U * 4U;
constexpr std::size_t k_max_packet_bytes = 2U * 1024U * 1024U;

enum class WireError : std::uint8_t {
    ok = 0,
    truncated,
    varint_too_long,
    string_too_long,
    buffer_overflow,
    invalid_length,
};

struct BlockPos {
    std::int32_t x{0};
    std::int32_t y{0};
    std::int32_t z{0};

    constexpr bool operator==(const BlockPos& other) const noexcept {
        return x == other.x && y == other.y && z == other.z;
    }

    constexpr bool operator!=(const BlockPos& other) const noexcept {
        return !(*this == other);
    }
};

template <typename T>
struct ReadResult {
    T value{};
    WireError error{WireError::ok};

    constexpr bool ok() const noexcept { return error == WireError::ok; }
};

class ByteReader {
public:
    ByteReader(const std::uint8_t* data, std::size_t size) noexcept
        : data_(data), size_(size), pos_(0) {}

    std::size_t position() const noexcept { return pos_; }
    std::size_t remaining() const noexcept { return size_ - pos_; }
    bool at_end() const noexcept { return pos_ >= size_; }

    ReadResult<bool> read_bool() noexcept;
    ReadResult<std::int8_t> read_i8() noexcept;
    ReadResult<std::uint8_t> read_u8() noexcept;
    ReadResult<std::int16_t> read_i16() noexcept;
    ReadResult<std::uint16_t> read_u16() noexcept;
    ReadResult<std::int32_t> read_i32() noexcept;
    ReadResult<std::int64_t> read_i64() noexcept;
    ReadResult<float> read_f32() noexcept;
    ReadResult<double> read_f64() noexcept;
    ReadResult<std::int32_t> read_varint() noexcept;
    ReadResult<std::int64_t> read_varlong() noexcept;
    ReadResult<std::string> read_string(std::size_t max_bytes = k_max_string_bytes) noexcept;
    ReadResult<BlockPos> read_block_pos() noexcept;
    WireError read_bytes(std::uint8_t* dst, std::size_t count) noexcept;

private:
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_;
};

class ByteWriter {
public:
    ByteWriter() = default;
    explicit ByteWriter(std::size_t reserve_bytes) { buf_.reserve(reserve_bytes); }

    const std::vector<std::uint8_t>& buffer() const noexcept { return buf_; }
    const std::uint8_t* data() const noexcept { return buf_.data(); }
    std::size_t size() const noexcept { return buf_.size(); }
    void clear() noexcept { buf_.clear(); }

    void write_bool(bool value);
    void write_i8(std::int8_t value);
    void write_u8(std::uint8_t value);
    void write_i16(std::int16_t value);
    void write_u16(std::uint16_t value);
    void write_i32(std::int32_t value);
    void write_i64(std::int64_t value);
    void write_f32(float value);
    void write_f64(double value);
    void write_varint(std::int32_t value);
    void write_varlong(std::int64_t value);
    WireError write_string(std::string_view value, std::size_t max_bytes = k_max_string_bytes);
    void write_block_pos(const BlockPos& pos);
    void write_bytes(const std::uint8_t* src, std::size_t count);

private:
    std::vector<std::uint8_t> buf_;
};

// Wraps an uncompressed packet body [VarInt packet_id][payload] with a leading VarInt length.
std::vector<std::uint8_t> frame_packet(std::int32_t packet_id, const ByteWriter& payload);

struct FramePeekResult {
    std::size_t header_bytes{0};
    std::size_t body_bytes{0};
    bool complete{false};
    WireError error{WireError::ok};
};

// Peeks the leading VarInt length of an incoming stream buffer without consuming it.
FramePeekResult peek_packet_frame(const std::uint8_t* data, std::size_t available) noexcept;

}  // namespace och::net

#endif  // OCH_EX_NET_WIRE_CODEC_H
