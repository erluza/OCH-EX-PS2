#include "net/proto47_server.h"

#include <cctype>
#include <cstdint>
#include <cstring>

namespace och::net::srv {

namespace {

// Two independent 64-bit FNV-1a hashes give a stable 128-bit value without a
// crypto dependency. Only used for the opaque UUID string the OCH client
// carries; see the header note about vanilla MD5 offline UUIDs.
std::uint64_t fnv1a64(std::string_view s, std::uint64_t seed) {
    std::uint64_t h = seed;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

void append_hex8(std::string& out, std::uint8_t b) {
    static const char* kHex = "0123456789abcdef";
    out.push_back(kHex[b >> 4]);
    out.push_back(kHex[b & 0x0F]);
}

}  // namespace

std::string deterministic_player_uuid(std::string_view name) {
    std::uint8_t bytes[16];
    const std::uint64_t a = fnv1a64(name, 1469598103934665603ULL);
    const std::uint64_t b = fnv1a64(name, 0x9E3779B97F4A7C15ULL);
    for (int i = 0; i < 8; ++i) bytes[i] = static_cast<std::uint8_t>(a >> (56 - 8 * i));
    for (int i = 0; i < 8; ++i) bytes[8 + i] = static_cast<std::uint8_t>(b >> (56 - 8 * i));
    bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0F) | 0x30);  // version 3
    bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3F) | 0x80);  // RFC variant

    std::string u;
    u.reserve(36);
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) u.push_back('-');
        append_hex8(u, bytes[i]);
    }
    return u;
}

bool uuid_string_to_bytes(std::string_view uuid, std::uint8_t out[16]) {
    int nibble = -1;
    int byte = 0;
    for (char c : uuid) {
        if (c == '-') continue;
        int v;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else return false;
        if (nibble < 0) {
            nibble = v;
        } else {
            if (byte >= 16) return false;
            out[byte++] = static_cast<std::uint8_t>((nibble << 4) | v);
            nibble = -1;
        }
    }
    return byte == 16 && nibble < 0;
}

std::vector<std::uint8_t> frame_status_response(std::string_view json) {
    ByteWriter p;
    p.write_string(json);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::status_response), p);
}

std::vector<std::uint8_t> frame_pong(std::int64_t payload) {
    ByteWriter p;
    p.write_i64(payload);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::status_pong), p);
}

std::vector<std::uint8_t> frame_login_success(std::string_view uuid,
                                              std::string_view name) {
    ByteWriter p;
    p.write_string(uuid);
    p.write_string(name);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::login_success), p);
}

std::vector<std::uint8_t> frame_login_disconnect(std::string_view reason_json) {
    ByteWriter p;
    p.write_string(reason_json);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::login_disconnect), p);
}

std::vector<std::uint8_t> frame_join_game(const proto47::JoinGamePacket& j) {
    ByteWriter p;
    p.write_i32(j.entity_id);
    p.write_u8(j.gamemode);
    p.write_i8(j.dimension);
    p.write_u8(j.difficulty);
    p.write_u8(j.max_players);
    p.write_string(j.level_type);
    p.write_bool(j.reduced_debug_info);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_join_game), p);
}

std::vector<std::uint8_t> frame_spawn_position(const BlockPos& pos) {
    ByteWriter p;
    p.write_block_pos(pos);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_spawn_position), p);
}

std::vector<std::uint8_t> frame_player_position_look(
    const proto47::PlayerPosLookPacket& pl, std::uint8_t flags) {
    ByteWriter p;
    p.write_f64(pl.x);
    p.write_f64(pl.y);
    p.write_f64(pl.z);
    p.write_f32(pl.yaw);
    p.write_f32(pl.pitch);
    p.write_u8(flags);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_pos_and_look), p);
}

std::vector<std::uint8_t> frame_keep_alive(std::int32_t id) {
    ByteWriter p;
    p.write_varint(id);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_keep_alive), p);
}

std::vector<std::uint8_t> frame_chat(std::string_view json, std::uint8_t position) {
    ByteWriter p;
    p.write_string(json);
    p.write_u8(position);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_chat), p);
}

std::vector<std::uint8_t> frame_update_health(const proto47::UpdateHealthPacket& h) {
    ByteWriter p;
    p.write_f32(h.health);
    p.write_varint(h.food);
    p.write_f32(h.saturation);
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_update_health), p);
}

std::vector<std::uint8_t> frame_player_info_add(std::string_view uuid,
                                                std::string_view name,
                                                std::int32_t gamemode,
                                                std::int32_t ping) {
    std::uint8_t raw_uuid[16] = {};
    uuid_string_to_bytes(uuid, raw_uuid);

    ByteWriter p;
    p.write_varint(0);  // action: ADD_PLAYER
    p.write_varint(1);  // one entry
    p.write_bytes(raw_uuid, 16);
    p.write_string(name);
    p.write_varint(0);  // no properties
    p.write_varint(gamemode);
    p.write_varint(ping);
    p.write_bool(false);  // no display name
    return frame_packet(static_cast<std::int32_t>(proto47::ClientboundId::play_player_list_item), p);
}

ReadResult<proto47::HandshakePacket> decode_handshake(ByteReader& r) {
    proto47::HandshakePacket h{};
    const auto ver = r.read_varint();
    if (!ver.ok()) return {h, ver.error};
    const auto addr = r.read_string(255U);
    if (!addr.ok()) return {h, addr.error};
    const auto port = r.read_u16();
    if (!port.ok()) return {h, port.error};
    const auto next = r.read_varint();
    if (!next.ok()) return {h, next.error};
    h.protocol_version = ver.value;
    h.server_address = addr.value;
    h.server_port = port.value;
    h.next_state = static_cast<proto47::ConnState>(next.value);
    return {h, WireError::ok};
}

ReadResult<proto47::ClientSettingsPacket> decode_client_settings(ByteReader& r) {
    proto47::ClientSettingsPacket s{};
    const auto locale = r.read_string(16U);
    if (!locale.ok()) return {s, locale.error};
    const auto view = r.read_i8();
    if (!view.ok()) return {s, view.error};
    const auto chat = r.read_i8();
    if (!chat.ok()) return {s, chat.error};
    const auto colors = r.read_bool();
    if (!colors.ok()) return {s, colors.error};
    const auto skin = r.read_u8();
    if (!skin.ok()) return {s, skin.error};
    s.locale = locale.value;
    s.view_distance = view.value;
    s.chat_mode = chat.value;
    s.chat_colors = colors.value;
    s.displayed_skin_parts = skin.value;
    return {s, WireError::ok};
}

}  // namespace och::net::srv
