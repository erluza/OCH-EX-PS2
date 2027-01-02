#ifndef OCH_EX_NET_PROTO47_SESSION_H
#define OCH_EX_NET_PROTO47_SESSION_H

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "net/proto47.h"
#include "net/transport.h"
#include "net/wire_codec.h"

namespace och::net::proto47 {

// Result of session operations. The session never throws and never uses
// RTTI; every failure is reported through this enum + last_error().
enum class SessionStatus : std::uint8_t {
    ok = 0,
    no_transport,
    not_connected,
    connect_failed,
    send_failed,
    recv_failed,
    protocol_error,
    frame_too_large,
    compression_error,
    closed,
};

enum class SessionEventKind : std::uint8_t {
    none = 0,
    login_success,
    join_game,
    chat,
    update_health,
    respawn,
    spawn_position,
    player_pos_look,
    block_change,
    multi_block_change,
    keep_alive,
    set_compression,
    chunk_data,
    time_update,
    set_experience,
    player_abilities,
    window_items,
    set_slot,
    held_item_change,
    spawn_player,
    spawn_object,
    spawn_mob,
    entity_equipment,
    animation,
    collect_item,
    entity_velocity,
    entity_teleport,
    entity_rel_move,
    entity_look,
    entity_look_rel_move,
    entity_head_look,
    entity_status,
    destroy_entities,
    player_list_item,
    open_window,
    close_window,
    window_property,
    confirm_transaction,
    custom_payload,
    change_game_state,
    disconnected,
    entity_on_ground,
    entity_metadata,
};

struct SessionEvent {
    SessionEventKind kind{SessionEventKind::none};

    // Scalar payload: keep-alive id, compression threshold, ...
    std::int32_t value{0};

    // Chat JSON or login-disconnect reason JSON.
    std::string text;

    // For kind == chunk_data: the raw packet payload after its id, ready to
    // pass to decode_map_chunk()/decode_map_chunk_bulk() + chunk_writer_apply().
    std::vector<std::uint8_t> raw;

    // Exactly one of these is populated according to `kind`.
    LoginSuccessPacket login{};
    JoinGamePacket join{};
    UpdateHealthPacket health{};
    RespawnPacket respawn{};
    PlayerPosLookPacket posLook{};
    BlockChangePacket block{};
    MultiBlockChangePacket multiBlock{};
    BlockPos blockPos{};
    TimeUpdatePacket time{};
    SetExperiencePacket xp{};
    PlayerAbilitiesPacket abilities{};
    WindowItemsPacket windowItems{};
    SetSlotPacket slot{};
    HeldItemChangePacket held{};
    SpawnPlayerPacket spawnPlayer{};
    SpawnObjectPacket spawnObject{};
    SpawnMobPacket spawnMob{};
    EntityEquipmentPacket entityEquipment{};
    AnimationPacket animation{};
    CollectItemPacket collectItem{};
    EntityVelocityPacket entityVelocity{};
    EntityTeleportPacket entityTeleport{};
    EntityRelMovePacket entityRelMove{};
    EntityLookPacket entityLook{};
    EntityLookRelMovePacket entityLookRelMove{};
    EntityHeadLookPacket entityHeadLook{};
    EntityStatusPacket entityStatus{};
    DestroyEntitiesPacket destroyEntities{};
    PlayerListItemPacket playerList{};
    OpenWindowPacket openWindow{};
    CloseWindowPacket closeWindow{};
    WindowPropertyPacket windowProperty{};
    ConfirmTransactionPacket confirmTransaction{};
    CustomPayloadPacket customPayload{};
    ChangeGameStatePacket gameState{};
    EntityMetadataPacket entityMetadata{};
};

struct SessionConfig {
    std::string host{"127.0.0.1"};
    std::uint16_t port{25565};
    std::string username{"OCHPlayer"};

    // Automatically answer S00 Keep Alive with C00 (required or the server
    // kicks the connection after its keep-alive timeout).
    bool auto_keep_alive{true};

    // Echo S08 Player Position & Look straight back as C06. Handy for a
    // headless login/framing smoke test; the real client-sync phase owns
    // the player position and should leave this off.
    bool auto_echo_position{false};

    // Largest single frame the session will buffer/decompress.
    std::size_t max_frame_bytes{k_max_packet_bytes};
};

// Drives a Protocol 47 (Minecraft Java 1.8.x) connection on top of an
// ITransport: non-blocking receive + frame reassembly, the
// handshaking/login/play state machine, optional zlib compression and the
// essential play packets.
//
// Threading: intended to be polled once per game tick from a single thread.
// poll() never blocks on reads; the underlying send_all() may still block
// briefly on a full kernel send buffer (tiny packets on LAN).
class Proto47Session {
public:
    Proto47Session();
    explicit Proto47Session(std::unique_ptr<ITransport> transport);
    ~Proto47Session();

    Proto47Session(const Proto47Session&) = delete;
    Proto47Session& operator=(const Proto47Session&) = delete;

    // Replaces the transport. Only valid before connect(); an injected
    // transport is used as-is (tests / custom backends).
    void set_transport(std::unique_ptr<ITransport> transport);

    // Opens the transport (creating the default one if none was injected),
    // sends Handshake(next=login) + Login Start and enters the login state.
    // Login completion arrives as login_success/join_game events on poll().
    SessionStatus connect(const SessionConfig& config);

    // Drains available bytes, reassembles length-prefixed (and optionally
    // compressed) frames and dispatches every complete packet. Never blocks
    // waiting for data.
    SessionStatus poll();

    // Drops the transport and all protocol state/events.
    void close() noexcept;

    bool is_connected() const noexcept;
    ConnState state() const noexcept { return state_; }
    std::int32_t entity_id() const noexcept { return entity_id_; }
    std::int32_t compression_threshold() const noexcept { return compression_threshold_; }
    std::uint32_t unknown_packet_count() const noexcept { return unknown_count_; }
    const std::string& last_error() const noexcept { return last_error_; }

    // Event queue: poll() appends, the owner pops until false.
    bool pop_event(SessionEvent& out) noexcept;
    std::size_t pending_events() const noexcept { return events_.size() - event_head_; }

    // ---- Outgoing packets (framed + compressed as negotiated) ----------
    SessionStatus send_keep_alive(std::int32_t keep_alive_id);
    SessionStatus send_chat(std::string_view message);
    SessionStatus send_player_position(const PlayerPosLookPacket& packet);
    SessionStatus send_client_status(const ClientStatusPacket& packet);
    SessionStatus send_client_settings(const ClientSettingsPacket& packet);
    SessionStatus send_player_digging(const PlayerDiggingPacket& packet);
    SessionStatus send_block_placement(const BlockPlacementPacket& packet);

    // Re-frames an existing *uncompressed* encoder result (the encode_*
    // helpers in proto47.h) through the current compression state.
    SessionStatus send_framed(const std::vector<std::uint8_t>& uncompressed_framed);

    // Builds a frame from a raw packet body [VarInt id][payload].
    SessionStatus send_body(const std::uint8_t* body, std::size_t body_len);

private:
    SessionStatus handle_frame(const std::uint8_t* frame, std::size_t frame_len);
    SessionStatus dispatch_login(std::int32_t packet_id, ByteReader& reader);
    SessionStatus dispatch_play(std::int32_t packet_id, ByteReader& reader);
    SessionStatus fail(SessionStatus status, std::string message);
    void push_event(SessionEvent event);
    void reset_protocol_state() noexcept;

    std::unique_ptr<ITransport> transport_;
    SessionConfig config_{};

    ConnState state_{ConnState::closed};
    std::int32_t compression_threshold_{-1};  // -1 = compression not negotiated
    std::int32_t entity_id_{0};
    std::uint32_t unknown_count_{0};
    std::string last_error_{};

    // Accumulation buffer with a consumed-prefix head (compacted in poll()).
    std::vector<std::uint8_t> rx_{};
    std::size_t rx_head_{0};

    std::vector<SessionEvent> events_{};
    std::size_t event_head_{0};
};

}  // namespace och::net::proto47

#endif  // OCH_EX_NET_PROTO47_SESSION_H
