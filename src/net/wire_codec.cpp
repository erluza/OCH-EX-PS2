#include "net/wire_codec.h"

#include <cstring>

namespace och::net {

namespace {

constexpr std::uint64_t k_pos_x_mask = (1ULL << 26U) - 1ULL;
constexpr std::uint64_t k_pos_y_mask = (1ULL << 12U) - 1ULL;
constexpr std::uint64_t k_pos_z_mask = (1ULL << 26U) - 1ULL;

constexpr std::int32_t sign_extend_26(std::uint64_t v) noexcept {
    if ((v & (1ULL << 25U)) != 0ULL) {
        return static_cast<std::int32_t>(v | ~k_pos_x_mask);
    }
    return static_cast<std::int32_t>(v);
}

constexpr std::int32_t sign_extend_12(std::uint64_t v) noexcept {
    if ((v & (1ULL << 11U)) != 0ULL) {
        return static_cast<std::int32_t>(v | ~k_pos_y_mask);
    }
    return static_cast<std::int32_t>(v);
}

}  // namespace

WireError ByteReader::read_bytes(std::uint8_t* dst, std::size_t count) noexcept {
    if (count == 0U) {
        return WireError::ok;
    }
    if (dst == nullptr || data_ == nullptr || remaining() < count) {
        return WireError::truncated;
    }
    std::memcpy(dst, data_ + pos_, count);
    pos_ += count;
    return WireError::ok;
}

ReadResult<std::uint8_t> ByteReader::read_u8() noexcept {
    if (data_ == nullptr || remaining() < 1U) {
        return {0U, WireError::truncated};
    }
    const std::uint8_t val = data_[pos_];
    ++pos_;
    return {val, WireError::ok};
}

ReadResult<std::int8_t> ByteReader::read_i8() noexcept {
    const auto r = read_u8();
    return {static_cast<std::int8_t>(r.value), r.error};
}

ReadResult<bool> ByteReader::read_bool() noexcept {
    const auto r = read_u8();
    return {r.value != 0U, r.error};
}

ReadResult<std::uint16_t> ByteReader::read_u16() noexcept {
    if (data_ == nullptr || remaining() < 2U) {
        return {0U, WireError::truncated};
    }
    const std::uint16_t val = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(data_[pos_]) << 8U) |
        static_cast<std::uint16_t>(data_[pos_ + 1U]));
    pos_ += 2U;
    return {val, WireError::ok};
}

ReadResult<std::int16_t> ByteReader::read_i16() noexcept {
    const auto r = read_u16();
    return {static_cast<std::int16_t>(r.value), r.error};
}

ReadResult<std::int32_t> ByteReader::read_i32() noexcept {
    if (data_ == nullptr || remaining() < 4U) {
        return {0, WireError::truncated};
    }
    const std::uint32_t val =
        (static_cast<std::uint32_t>(data_[pos_]) << 24U) |
        (static_cast<std::uint32_t>(data_[pos_ + 1U]) << 16U) |
        (static_cast<std::uint32_t>(data_[pos_ + 2U]) << 8U) |
        static_cast<std::uint32_t>(data_[pos_ + 3U]);
    pos_ += 4U;
    return {static_cast<std::int32_t>(val), WireError::ok};
}

ReadResult<std::int64_t> ByteReader::read_i64() noexcept {
    if (data_ == nullptr || remaining() < 8U) {
        return {0, WireError::truncated};
    }
    std::uint64_t val = 0ULL;
    for (std::size_t i = 0U; i < 8U; ++i) {
        val = (val << 8U) | static_cast<std::uint64_t>(data_[pos_ + i]);
    }
    pos_ += 8U;
    return {static_cast<std::int64_t>(val), WireError::ok};
}

ReadResult<float> ByteReader::read_f32() noexcept {
    const auto r = read_i32();
    if (!r.ok()) {
        return {0.0F, r.error};
    }
    float out = 0.0F;
    const std::uint32_t bits = static_cast<std::uint32_t>(r.value);
    std::memcpy(&out, &bits, sizeof(out));
    return {out, WireError::ok};
}

ReadResult<double> ByteReader::read_f64() noexcept {
    const auto r = read_i64();
    if (!r.ok()) {
        return {0.0, r.error};
    }
    double out = 0.0;
    const std::uint64_t bits = static_cast<std::uint64_t>(r.value);
    std::memcpy(&out, &bits, sizeof(out));
    return {out, WireError::ok};
}

ReadResult<std::int32_t> ByteReader::read_varint() noexcept {
    std::uint32_t result = 0U;
    std::int32_t shift = 0;

    for (std::int32_t i = 0; i < k_max_varint_bytes; ++i) {
        const auto byte_res = read_u8();
        if (!byte_res.ok()) {
            return {0, byte_res.error};
        }
        const std::uint8_t b = byte_res.value;
        result |= static_cast<std::uint32_t>(b & 0x7FU) << static_cast<std::uint32_t>(shift);
        if ((b & 0x80U) == 0U) {
            return {static_cast<std::int32_t>(result), WireError::ok};
        }
        shift += 7;
    }

    return {0, WireError::varint_too_long};
}

ReadResult<std::int64_t> ByteReader::read_varlong() noexcept {
    std::uint64_t result = 0ULL;
    std::int32_t shift = 0;

    for (std::int32_t i = 0; i < k_max_varlong_bytes; ++i) {
        const auto byte_res = read_u8();
        if (!byte_res.ok()) {
            return {0, byte_res.error};
        }
        const std::uint8_t b = byte_res.value;
        result |= static_cast<std::uint64_t>(b & 0x7FU) << static_cast<std::uint64_t>(shift);
        if ((b & 0x80U) == 0U) {
            return {static_cast<std::int64_t>(result), WireError::ok};
        }
        shift += 7;
    }

    return {0, WireError::varint_too_long};
}

ReadResult<std::string> ByteReader::read_string(std::size_t max_bytes) noexcept {
    const auto len_res = read_varint();
    if (!len_res.ok()) {
        return {std::string{}, len_res.error};
    }
    if (len_res.value < 0) {
        return {std::string{}, WireError::invalid_length};
    }
    const auto len = static_cast<std::size_t>(len_res.value);
    if (len > max_bytes) {
        return {std::string{}, WireError::string_too_long};
    }
    if (data_ == nullptr || remaining() < len) {
        return {std::string{}, WireError::truncated};
    }
    std::string out(reinterpret_cast<const char*>(data_ + pos_), len);
    pos_ += len;
    return {std::move(out), WireError::ok};
}

ReadResult<BlockPos> ByteReader::read_block_pos() noexcept {
    const auto raw = read_i64();
    if (!raw.ok()) {
        return {BlockPos{}, raw.error};
    }
    const std::uint64_t v = static_cast<std::uint64_t>(raw.value);
    BlockPos pos{};
    pos.x = sign_extend_26((v >> 38U) & k_pos_x_mask);
    pos.y = sign_extend_12((v >> 26U) & k_pos_y_mask);
    pos.z = sign_extend_26(v & k_pos_z_mask);
    return {pos, WireError::ok};
}

void ByteWriter::write_u8(std::uint8_t value) {
    buf_.push_back(value);
}

void ByteWriter::write_i8(std::int8_t value) {
    buf_.push_back(static_cast<std::uint8_t>(value));
}

void ByteWriter::write_bool(bool value) {
    buf_.push_back(value ? 1U : 0U);
}

void ByteWriter::write_u16(std::uint16_t value) {
    buf_.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    buf_.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void ByteWriter::write_i16(std::int16_t value) {
    write_u16(static_cast<std::uint16_t>(value));
}

void ByteWriter::write_i32(std::int32_t value) {
    const auto v = static_cast<std::uint32_t>(value);
    buf_.push_back(static_cast<std::uint8_t>((v >> 24U) & 0xFFU));
    buf_.push_back(static_cast<std::uint8_t>((v >> 16U) & 0xFFU));
    buf_.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
    buf_.push_back(static_cast<std::uint8_t>(v & 0xFFU));
}

void ByteWriter::write_i64(std::int64_t value) {
    const auto v = static_cast<std::uint64_t>(value);
    for (int shift = 56; shift >= 0; shift -= 8) {
        buf_.push_back(static_cast<std::uint8_t>((v >> static_cast<std::uint64_t>(shift)) & 0xFFU));
    }
}

void ByteWriter::write_f32(float value) {
    std::uint32_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    write_i32(static_cast<std::int32_t>(bits));
}

void ByteWriter::write_f64(double value) {
    std::uint64_t bits = 0ULL;
    std::memcpy(&bits, &value, sizeof(bits));
    write_i64(static_cast<std::int64_t>(bits));
}

void ByteWriter::write_varint(std::int32_t value) {
    auto v = static_cast<std::uint32_t>(value);
    do {
        auto temp = static_cast<std::uint8_t>(v & 0x7FU);
        v >>= 7U;
        if (v != 0U) {
            temp |= 0x80U;
        }
        buf_.push_back(temp);
    } while (v != 0U);
}

void ByteWriter::write_varlong(std::int64_t value) {
    auto v = static_cast<std::uint64_t>(value);
    do {
        auto temp = static_cast<std::uint8_t>(v & 0x7FU);
        v >>= 7U;
        if (v != 0ULL) {
            temp |= 0x80U;
        }
        buf_.push_back(temp);
    } while (v != 0ULL);
}

WireError ByteWriter::write_string(std::string_view value, std::size_t max_bytes) {
    if (value.size() > max_bytes) {
        return WireError::string_too_long;
    }
    write_varint(static_cast<std::int32_t>(value.size()));
    write_bytes(reinterpret_cast<const std::uint8_t*>(value.data()), value.size());
    return WireError::ok;
}

void ByteWriter::write_block_pos(const BlockPos& pos) {
    const std::uint64_t x = static_cast<std::uint64_t>(pos.x) & k_pos_x_mask;
    const std::uint64_t y = static_cast<std::uint64_t>(pos.y) & k_pos_y_mask;
    const std::uint64_t z = static_cast<std::uint64_t>(pos.z) & k_pos_z_mask;
    const std::uint64_t packed = (x << 38U) | (y << 26U) | z;
    write_i64(static_cast<std::int64_t>(packed));
}

void ByteWriter::write_bytes(const std::uint8_t* src, std::size_t count) {
    if (count == 0U || src == nullptr) {
        return;
    }
    buf_.insert(buf_.end(), src, src + count);
}

std::vector<std::uint8_t> frame_packet(std::int32_t packet_id, const ByteWriter& payload) {
    ByteWriter body(payload.size() + static_cast<std::size_t>(k_max_varint_bytes));
    body.write_varint(packet_id);
    body.write_bytes(payload.data(), payload.size());

    ByteWriter framed(body.size() + static_cast<std::size_t>(k_max_varint_bytes));
    framed.write_varint(static_cast<std::int32_t>(body.size()));
    framed.write_bytes(body.data(), body.size());
    return framed.buffer();
}

FramePeekResult peek_packet_frame(const std::uint8_t* data, std::size_t available) noexcept {
    if (data == nullptr || available == 0U) {
        return {0U, 0U, false, WireError::ok};
    }

    ByteReader reader(data, available);
    const auto len_res = reader.read_varint();
    if (!len_res.ok()) {
        if (len_res.error == WireError::truncated) {
            return {0U, 0U, false, WireError::ok};
        }
        return {0U, 0U, false, len_res.error};
    }
    if (len_res.value < 0 || static_cast<std::size_t>(len_res.value) > k_max_packet_bytes) {
        return {0U, 0U, false, WireError::invalid_length};
    }

    const std::size_t header_bytes = reader.position();
    const auto body_bytes = static_cast<std::size_t>(len_res.value);
    const bool complete = (available - header_bytes) >= body_bytes;
    return {header_bytes, body_bytes, complete, WireError::ok};
}

}  // namespace och::net
