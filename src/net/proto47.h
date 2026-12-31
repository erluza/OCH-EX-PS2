#ifndef OCH_EX_NET_PROTO47_H
#define OCH_EX_NET_PROTO47_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "net/wire_codec.h"

namespace och::net::proto47 {

constexpr std::int32_t k_protocol_version = 47;  // Minecraft Java Edition 1.8.x

enum class ConnState : std::uint8_t {
    handshaking = 0,
    status = 1,
    login = 2,
    play = 3,
    closed = 4,
};

enum class ServerboundId : std::int32_t {
    handshake = 0x00,
    status_request = 0x00,
    status_ping = 0x01,
    login_start = 0x00,
    play_keep_alive = 0x00,
    play_chat = 0x01,
    play_pos_and_look = 0x06,
    play_player_digging = 0x07,
    play_block_placement = 0x08,
    play_client_status = 0x16,
    play_client_settings = 0x15,
};

enum class ClientboundId : std::int32_t {
    status_response = 0x00,
    status_pong = 0x01,
    login_disconnect = 0x00,
    login_success = 0x02,
    login_set_compression = 0x03,
    play_keep_alive = 0x00,
    play_join_game = 0x01,
    play_chat = 0x02,
    play_update_health = 0x06,
    play_respawn = 0x07,
    play_spawn_position = 0x05,
    play_pos_and_look = 0x08,
    play_block_change = 0x23,
};

struct HandshakePacket {
    std::int32_t protocol_version{k_protocol_version};
    std::string server_address;
    std::uint16_t server_port{25565};
    ConnState next_state{ConnState::login};
};

struct LoginSuccessPacket {
    std::string uuid;
    std::string username;
};

struct JoinGamePacket {
    std::int32_t entity_id{0};
    std::uint8_t gamemode{0};
    std::int8_t dimension{0};
    std::uint8_t difficulty{0};
    std::uint8_t max_players{20};
    std::string level_type;
    bool reduced_debug_info{false};
};

struct PlayerPosLookPacket {
    double x{0.0};
    double y{0.0};
    double z{0.0};
    float yaw{0.0F};
    float pitch{0.0F};
    std::uint8_t flags{0};  // Serverbound uses on_ground (bit 0) via helper below
    bool on_ground{false};
};

// S06 Update Health. Health is a float in Protocol 47, although this engine's
// Mob health is integer; the game layer rounds before assigning it.
struct UpdateHealthPacket {
    float health{20.0F};
    std::int32_t food{20};
    float saturation{5.0F};
};

// S07 Respawn. The server sends this after C16 action 0 and then usually sends
// a fresh S08 position/look. The local World is reused for remote sessions.
struct RespawnPacket {
    std::int32_t dimension{0};
    std::uint8_t difficulty{0};
    std::uint8_t gamemode{0};
    std::string level_type;
};

// C16 Client Status. Action 0 asks the server to respawn the dead player.
struct ClientStatusPacket {
    std::int32_t action{0};
};

// C15 Client Settings (serverbound, Protocol 47). Exactly five fields in 1.8:
// locale, view distance (chunks), chat mode, chat colours, skin-parts bitmask.
struct ClientSettingsPacket {
    std::string locale{"en_US"};
    std::int8_t view_distance{6};  // <=7 keeps the burst inside the 16x16 ring
    std::int8_t chat_mode{0};      // 0 enabled, 1 commands only, 2 hidden
    bool chat_colors{true};
    std::uint8_t displayed_skin_parts{0x7F};  // all seven overlay layers
};

// C07 Player Digging status ordinals (EnumPlayerDigType), sent as VarInt.
enum class DigStatus : std::int32_t {
    started_destroy = 0,
    cancelled_destroy = 1,
    finished_destroy = 2,
    drop_item_stack = 3,
    drop_item = 4,
    release_use_item = 5,
};

struct PlayerDiggingPacket {
    DigStatus status{DigStatus::started_destroy};
    BlockPos pos{};
    std::uint8_t face{0};  // protocol EnumDirection index 0..5
};

// 1.8 Slot (item stack). block_id < 0 encodes an empty hand (just i16 -1).
// A present simple item is i16 id, u8 count, i16 damage, u8 0 (no NBT tag).
struct SlotData {
    std::int16_t block_id{-1};
    std::uint8_t count{1};
    std::uint16_t damage{0};
};

// C08 Player Block Placement. The three cursor bytes are the hit position on
// the clicked face on a 0..16 scale; block placement itself only needs pos +
// face + held slot.
struct BlockPlacementPacket {
    BlockPos pos{};
    std::uint8_t face{0};  // protocol EnumDirection index 0..5
    SlotData held{};
    std::uint8_t cursor_x{0};
    std::uint8_t cursor_y{0};
    std::uint8_t cursor_z{0};
};

struct BlockChangePacket {
    BlockPos pos{};
    std::int32_t block_state_id{0};  // (block_id << 4) | (metadata & 0xF)

    constexpr std::uint8_t block_id() const noexcept {
        return static_cast<std::uint8_t>((block_state_id >> 4) & 0xFF);
    }

    constexpr std::uint8_t metadata() const noexcept {
        return static_cast<std::uint8_t>(block_state_id & 0x0F);
    }
};

// Encoders (produce complete framed packets ready for ITransport::send_all)
std::vector<std::uint8_t> encode_handshake(const HandshakePacket& pkt);
std::vector<std::uint8_t> encode_status_request();
std::vector<std::uint8_t> encode_status_ping(std::int64_t payload);
std::vector<std::uint8_t> encode_login_start(std::string_view username);
std::vector<std::uint8_t> encode_keep_alive(std::int32_t keep_alive_id);
std::vector<std::uint8_t> encode_chat(std::string_view message);
std::vector<std::uint8_t> encode_player_pos_look(const PlayerPosLookPacket& pkt);
std::vector<std::uint8_t> encode_client_status(const ClientStatusPacket& pkt);
std::vector<std::uint8_t> encode_client_settings(const ClientSettingsPacket& pkt);
std::vector<std::uint8_t> encode_player_digging(const PlayerDiggingPacket& pkt);
std::vector<std::uint8_t> encode_block_placement(const BlockPlacementPacket& pkt);

// Decoders (operate on packet payload AFTER VarInt length and VarInt packet_id)
ReadResult<std::string> decode_status_response(ByteReader& r) noexcept;
ReadResult<std::int64_t> decode_status_pong(ByteReader& r) noexcept;
ReadResult<LoginSuccessPacket> decode_login_success(ByteReader& r) noexcept;
ReadResult<std::int32_t> decode_set_compression(ByteReader& r) noexcept;
ReadResult<std::int32_t> decode_keep_alive(ByteReader& r) noexcept;
ReadResult<JoinGamePacket> decode_join_game(ByteReader& r) noexcept;
ReadResult<std::string> decode_chat(ByteReader& r) noexcept;
ReadResult<UpdateHealthPacket> decode_update_health(ByteReader& r) noexcept;
ReadResult<RespawnPacket> decode_respawn(ByteReader& r) noexcept;
ReadResult<BlockPos> decode_spawn_position(ByteReader& r) noexcept;
ReadResult<PlayerPosLookPacket> decode_clientbound_pos_look(ByteReader& r) noexcept;
ReadResult<BlockChangePacket> decode_block_change(ByteReader& r) noexcept;

// Converts a 1.8 JSON chat component into the plain one-line text used by the
// engine HUD. Player chat uses translate=chat.type.text with two `with` args;
// literal system messages use text/extra. Unknown translation components fall
// back to their visible arguments instead of showing raw JSON.
std::string chat_json_to_plain(std::string_view json) noexcept;

}  // namespace och::net::proto47

#endif  // OCH_EX_NET_PROTO47_H
