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
    play_held_item_change = 0x09,
    play_entity_action = 0x0B,
    play_click_window = 0x0E,
    play_close_window = 0x0D,
    play_confirm_transaction = 0x0F,
    play_enchant_item = 0x11,
    play_client_settings = 0x15,
    play_client_status = 0x16,
    play_custom_payload = 0x17,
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
    play_confirm_transaction = 0x32,
    play_set_slot = 0x2F,
    play_window_items = 0x30,
    play_player_list_item = 0x38,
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

// C0E Click Window.
struct ClickWindowPacket {
    std::uint8_t window_id{0};
    std::int16_t slot{-999};
    std::uint8_t button{0};
    std::int16_t action_id{0};
    std::uint8_t mode{0};
    SlotData clicked{};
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

struct MultiBlockChangePacket {
    std::int32_t chunk_x{0};
    std::int32_t chunk_z{0};
    struct Record {
        std::uint8_t xz{0};
        std::uint8_t y{0};
        std::int32_t block_state_id{0};
    };
    std::vector<Record> records;
};

// S03 Time Update.
struct TimeUpdatePacket {
    std::int64_t world_age{0};
    std::int64_t time_of_day{0};
};

// S1F Set Experience.
struct SetExperiencePacket {
    float bar{0.0F};
    std::int32_t level{0};
    std::int32_t total{0};
};

// S2B Change Game State.
struct ChangeGameStatePacket {
    std::uint8_t reason{0};
    float value{0.0F};
};

// S30 Window Items (window 0 = player inventory).
struct WindowItemsPacket {
    std::uint8_t window_id{0};
    std::vector<SlotData> slots;
};

// S2F Set Slot.
struct SetSlotPacket {
    std::uint8_t window_id{0};
    std::int16_t slot{-1};
    SlotData data{};
};

// S39 Player Abilities.
struct PlayerAbilitiesPacket {
    std::uint8_t flags{0};
    float fly_speed{0.05F};
    float walk_speed{0.1F};

    bool invulnerable() const noexcept { return (flags & 0x01U) != 0; }
    bool flying() const noexcept { return (flags & 0x02U) != 0; }
    bool may_fly() const noexcept { return (flags & 0x04U) != 0; }
    bool creative_mode() const noexcept { return (flags & 0x08U) != 0; }
};

// S09 Held Item Change.
struct HeldItemChangePacket {
    std::uint8_t slot{0};
};

// S0C Spawn Player.
struct SpawnPlayerPacket {
    std::int32_t entity_id{0};
    std::string uuid;
    std::string name;
    double x{0.0};
    double y{0.0};
    double z{0.0};
    std::int8_t yaw{0};
    std::int8_t pitch{0};
    std::int16_t current_item{0};
};

// S0E Spawn Object.
struct SpawnObjectPacket {
    std::int32_t entity_id{0};
    std::uint8_t type{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    std::int8_t pitch{0};
    std::int8_t yaw{0};
    std::int32_t data{0};
    std::int16_t vel_x{0};
    std::int16_t vel_y{0};
    std::int16_t vel_z{0};
};

// S0F Spawn Mob.
struct SpawnMobPacket {
    std::int32_t entity_id{0};
    std::uint8_t type{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    std::int8_t yaw{0};
    std::int8_t pitch{0};
    std::int8_t head_pitch{0};
    std::int16_t vel_x{0};
    std::int16_t vel_y{0};
    std::int16_t vel_z{0};
};

// S18 Entity Teleport.
struct EntityTeleportPacket {
    std::int32_t entity_id{0};
    double x{0.0};
    double y{0.0};
    double z{0.0};
    std::int8_t yaw{0};
    std::int8_t pitch{0};
    bool on_ground{false};
};

// S14 Entity (relative move).
struct EntityRelMovePacket {
    std::int32_t entity_id{0};
    std::int8_t dx{0};
    std::int8_t dy{0};
    std::int8_t dz{0};
    bool on_ground{false};
};

// S16 Entity Look.
struct EntityLookPacket {
    std::int32_t entity_id{0};
    std::int8_t yaw{0};
    std::int8_t pitch{0};
    bool on_ground{false};
};

// S17 Entity Look + Rel Move.
struct EntityLookRelMovePacket {
    std::int32_t entity_id{0};
    std::int8_t dx{0};
    std::int8_t dy{0};
    std::int8_t dz{0};
    std::int8_t yaw{0};
    std::int8_t pitch{0};
    bool on_ground{false};
};

// S12 Entity Velocity.
struct EntityVelocityPacket {
    std::int32_t entity_id{0};
    std::int16_t vel_x{0};
    std::int16_t vel_y{0};
    std::int16_t vel_z{0};
};

// S19 Entity Head Look.
struct EntityHeadLookPacket {
    std::int32_t entity_id{0};
    std::int8_t yaw{0};
};

// S04 Entity Equipment.
struct EntityEquipmentPacket {
    std::int32_t entity_id{0};
    std::int16_t slot{0};
    SlotData item{};
};

// S0B Animation.
struct AnimationPacket {
    std::int32_t entity_id{0};
    std::uint8_t animation{0};
};

// S1A Entity Status.
struct EntityStatusPacket {
    std::int32_t entity_id{0};
    std::uint8_t status{0};
};

// One Protocol-47 entity-metadata entry (S1C). Type ids: 0 byte, 1 short,
// 2 int, 3 float, 4 string, 5 slot, 6 position (3 ints), 7 rotation
// (3 floats). Only the field matching `type` is populated.
struct MetadataEntry {
    std::uint8_t index{0};
    std::uint8_t type{0};
    std::int32_t int_value{0};
    float float_value{0.0F};
    std::string string_value;
    SlotData slot_value{};
    std::int32_t vec3i[3]{0, 0, 0};
    float vec3f[3]{0.0F, 0.0F, 0.0F};
};

// S1C Entity Metadata.
struct EntityMetadataPacket {
    std::int32_t entity_id{0};
    std::vector<MetadataEntry> entries;
};

// S0D Collect Item.
struct CollectItemPacket {
    std::int32_t collected_entity_id{0};
    std::int32_t collector_entity_id{0};
};

// S13 Destroy Entities.
struct DestroyEntitiesPacket {
    std::vector<std::int32_t> entity_ids;
};

// S38 Player List Item (minimal).
struct PlayerListItemPacket {
    struct Entry {
        std::string uuid;
        std::string name;
    };
    std::int32_t action{0}; // 0 add, 4 remove
    std::vector<Entry> entries;
};

struct ConfirmTransactionPacket {
    std::uint8_t window_id{0};
    std::int16_t action_id{0};
    bool accepted{false};
};

struct CustomPayloadPacket {
    std::string channel;
    std::vector<std::uint8_t> data;
};

struct TradeOffer {
    SlotData input1{};
    SlotData output{};
    bool has_second{false};
    SlotData input2{};
    bool disabled{false};
    std::int32_t uses{0};
    std::int32_t max_uses{0};
};

struct TradeListPacket {
    std::int32_t window_id{0};
    std::vector<TradeOffer> trades;
};

// S2D Open Window (minimal).
struct OpenWindowPacket {
    std::uint8_t window_id{0};
    std::string type;
    std::string title;
    std::uint8_t slot_count{0};
};

// S2E Close Window.
struct CloseWindowPacket {
    std::uint8_t window_id{0};
};

// S31 Window Property.
struct WindowPropertyPacket {
    std::uint8_t window_id{0};
    std::int16_t property{0};
    std::int16_t value{0};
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
std::vector<std::uint8_t> encode_held_item_change(std::int16_t slot);
std::vector<std::uint8_t> encode_close_window(std::uint8_t window_id);
std::vector<std::uint8_t> encode_confirm_transaction(const ConfirmTransactionPacket& pkt);
std::vector<std::uint8_t> encode_click_window(const ClickWindowPacket& pkt);
std::vector<std::uint8_t> encode_enchant_item(std::uint8_t window_id, std::uint8_t option);
std::vector<std::uint8_t> encode_custom_payload(std::string_view channel,
                                                const std::vector<std::uint8_t>& data);
std::vector<std::uint8_t> encode_plugin_message_string(std::string_view channel,
                                                       std::string_view value);
std::vector<std::uint8_t> encode_plugin_message_two_ints(std::string_view channel,
                                                         std::int32_t a,
                                                         std::int32_t b);
std::vector<std::uint8_t> encode_plugin_message_int(std::string_view channel,
                                                    std::int32_t value);
std::vector<std::uint8_t> encode_entity_action(std::int32_t entity_id, std::int32_t action, std::int32_t aux_data = 0);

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
ReadResult<MultiBlockChangePacket> decode_multi_block_change(ByteReader& r) noexcept;
ReadResult<TimeUpdatePacket> decode_time_update(ByteReader& r) noexcept;
ReadResult<SetExperiencePacket> decode_set_experience(ByteReader& r) noexcept;
ReadResult<ChangeGameStatePacket> decode_change_game_state(ByteReader& r) noexcept;
ReadResult<WindowItemsPacket> decode_window_items(ByteReader& r) noexcept;
ReadResult<SetSlotPacket> decode_set_slot(ByteReader& r) noexcept;
ReadResult<PlayerAbilitiesPacket> decode_player_abilities(ByteReader& r) noexcept;
ReadResult<ConfirmTransactionPacket> decode_confirm_transaction(ByteReader& r) noexcept;
ReadResult<CustomPayloadPacket> decode_custom_payload(ByteReader& r) noexcept;
ReadResult<TradeListPacket> decode_trade_list(ByteReader& r) noexcept;
ReadResult<OpenWindowPacket> decode_open_window(ByteReader& r) noexcept;
ReadResult<CloseWindowPacket> decode_close_window(ByteReader& r) noexcept;
ReadResult<WindowPropertyPacket> decode_window_property(ByteReader& r) noexcept;
ReadResult<HeldItemChangePacket> decode_held_item_change(ByteReader& r) noexcept;
ReadResult<SpawnPlayerPacket> decode_spawn_player(ByteReader& r) noexcept;
ReadResult<SpawnObjectPacket> decode_spawn_object(ByteReader& r) noexcept;
ReadResult<SpawnMobPacket> decode_spawn_mob(ByteReader& r) noexcept;
ReadResult<EntityVelocityPacket> decode_entity_velocity(ByteReader& r) noexcept;
ReadResult<EntityTeleportPacket> decode_entity_teleport(ByteReader& r) noexcept;
ReadResult<EntityRelMovePacket> decode_entity_rel_move(ByteReader& r) noexcept;
ReadResult<EntityLookPacket> decode_entity_look(ByteReader& r) noexcept;
ReadResult<EntityLookRelMovePacket> decode_entity_look_rel_move(ByteReader& r) noexcept;
ReadResult<EntityHeadLookPacket> decode_entity_head_look(ByteReader& r) noexcept;
ReadResult<DestroyEntitiesPacket> decode_destroy_entities(ByteReader& r) noexcept;
ReadResult<EntityEquipmentPacket> decode_entity_equipment(ByteReader& r) noexcept;
ReadResult<AnimationPacket> decode_animation(ByteReader& r) noexcept;
ReadResult<CollectItemPacket> decode_collect_item(ByteReader& r) noexcept;
ReadResult<EntityStatusPacket> decode_entity_status(ByteReader& r) noexcept;
ReadResult<PlayerListItemPacket> decode_player_list_item(ByteReader& r) noexcept;
WireError decode_entity_metadata_skip(ByteReader& r) noexcept;
ReadResult<EntityMetadataPacket> decode_entity_metadata(ByteReader& r) noexcept;
ReadResult<SlotData> decode_slot(ByteReader& r) noexcept;

// Converts a 1.8 JSON chat component into the plain one-line text used by the
// engine HUD. Player chat uses translate=chat.type.text with two `with` args;
// literal system messages use text/extra. Unknown translation components fall
// back to their visible arguments instead of showing raw JSON.
std::string chat_json_to_plain(std::string_view json) noexcept;

}  // namespace och::net::proto47

#endif  // OCH_EX_NET_PROTO47_H
