#ifndef OCH_EX_NET_CLIENT_SYNC_H
#define OCH_EX_NET_CLIENT_SYNC_H

// Client-sync frame controller: the thin layer that ties the world-independent
// Protocol-47 session to the engine World.
//
// The session receives raw 0x21/0x26 chunk payloads; this controller decodes
// them with chunk_data, queues the result and applies a bounded number per
// frame through chunk_writer so the render thread is not hit by a whole chunk
// burst at once. It is platform-neutral common code (sockets live behind
// ITransport), so the same loop runs on PC today and on PS2/3DS/... once their
// transport backend exists.
//
// It deliberately does NOT depend on LocalPlayer/Level: the game layer reads
// the latest server position through anchor() and moves its own player/camera.

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "net/chunk_data.h"
#include "net/movement_math.h"
#include "net/proto47_session.h"

struct World;
class Entity;

namespace och::net {

struct RemoteClientConfig {
    std::string host{"127.0.0.1"};
    std::uint16_t port{25565};

    // Empty means "use the engine profile name" (g_playerName), falling back to
    // OCHPlayer. Tests/headless tools may set an explicit Protocol-47 name.
    std::string username;

    // Chunks written into the World per frame. The initial spawn burst is
    // ~17x17 columns; 2-4 keeps frame hitches small. The rest stay queued.
    int apply_budget{2};

    // Render distance advertised in C15 Client Settings. Keep <=7 so the
    // server burst fits the engine's 16x16 chunk ring without modulo aliasing.
    int view_distance{6};

    // Let the session auto-echo S08 as C06. The real game hook owns movement
    // and teleport confirmation, so this stays off; tests/headless framing can
    // re-enable it. Keep-alive is always auto-answered by the session.
    bool echo_position{false};

    // Master-server relay. When true, host/port address the master's raw TCP
    // relay listener (NOT a Paper server) and the transport is wrapped to
    // perform the OCHM1 room greeting with master_code/master_password. The
    // resulting byte stream is ordinary Protocol 47.
    bool master_relay{false};
    std::string master_code;
    std::string master_password;
};

struct RemoteClientStats {
    bool configured{false};
    bool connected{false};
    bool joined{false};
    int connect_attempts{0};
    int chunk_events{0};
    int chunks_decoded{0};
    int chunks_applied{0};
    int chunks_failed{0};
    int chunks_queued{0};
    int teleports{0};          // S08 packets received
    int position_packets{0};   // C06 packets successfully sent
    int block_changes{0};      // S23 applied to the World
    int block_changes_failed{0};
    int dig_packets{0};        // C07 sent
    int place_packets{0};      // C08 sent
    int transaction_rejections{0}; // S32 accepted=false for a known window
    bool has_anchor{false};
    double anchor_x{0.0};  // Protocol-47 position: feet coordinates.
    double anchor_y{0.0};
    double anchor_z{0.0};
    float anchor_yaw{0.0F};
    float anchor_pitch{0.0F};
    std::string last_error;
};

class RemoteClient {
public:
    static RemoteClient& instance();

    // Reads OCH_NET_CONNECT ("host:port" or "host"), OCH_NET_USER and
    // OCH_NET_CHUNK_BUDGET. Unset OCH_NET_CONNECT leaves the client inert, so
    // normal single-player behaviour is unchanged.
    void configure_from_env();
    void configure(const RemoteClientConfig& config);

    // UI asks for a direct join. The main loop consumes this once and performs
    // the in-memory remote-world bootstrap (no local save/create-world step).
    void request_enter() { enter_requested_ = true; }
    bool take_enter_request();

    // Closes the socket and forgets the target. Used when leaving a remote
    // world or cancelling the join confirmation before the game loop starts.
    void shutdown();

    bool configured() const { return configured_; }
    bool active() const { return configured_ && !stopped_; }

    // True only while a remote session is in play and owns chunk streaming.
    // The renderer uses this to skip the local worldStream/generator driver so
    // it cannot evict or overwrite server chunks.
    bool suppress_local_stream() const { return suppress_stream_; }

    // Pumps the session, decodes chunks, and applies up to apply_budget chunks
    // to `world`. Call once per frame/tick from the game loop. `world` may be
    // null before the World is allocated (network still pumps).
    void frame(World* world);

    // Latest server position (feet, protocol pitch). Returns false before the
    // first S08. Kept for headless diagnostics; the game hook uses
    // consume_teleport()/report_movement() for real movement.
    bool anchor(double* x, double* y, double* z, float* yaw, float* pitch) const;

    // If an S08 teleport is pending, resolves its (possibly relative) flags
    // against `current_pose` (feet + engine rotations), immediately sends the
    // C06 confirmation with the resolved absolute protocol values, and fills
    // `snap` with the absolute ENGINE pose the game must assign to its player
    // (feet; convert to eye Y with heightOffset). Coalesces bursts to the
    // newest S08. Returns false when there is no pending teleport.
    bool consume_teleport(const MotionPose& current_pose, bool on_ground,
                          MotionPose* snap);

    // Sends the real LocalPlayer pose as C06 Player Position & Look, throttled
    // to roughly 20 Hz. `pose` uses feet coordinates and ENGINE pitch (+up);
    // the protocol sign conversion happens here. No-op until joined + first
    // S08 so a pre-spawn local position is never reported. force bypasses the
    // throttle (used by tests; teleport confirmation already sends directly).
    void report_movement(const MotionPose& pose, bool on_ground, bool force = false);

    // Sends C07 Player Digging for a block at absolute coords. `engine_face`
    // is the engine F_* face from BlockHit.face (converted internally).
    void send_digging(proto47::DigStatus status, int x, int y, int z,
                      int engine_face);

    // Sends C08 Block Placement against the clicked face. cursor_* is the 0..1
    // hit point inside the block (BlockHit.clickX/Y/Z); it is quantised to the
    // 1.8 byte cursor. `held` describes the hand stack (empty by default).
    void send_placement(int x, int y, int z, int engine_face,
                        const proto47::SlotData& held = {},
                        float cursor_x = 0.5F, float cursor_y = 0.5F,
                        float cursor_z = 0.5F);

    // Sends a player chat message or slash command (Protocol 47 C01).
    void send_chat_message(std::string_view message);

    // Sends C16 Client Status action 0 (Perform Respawn). The server answers
    // with S07 Respawn followed by a fresh S08 position/look.
    void send_respawn_request();

    // Sends C09 Held Item Change (hotbar slot 0-8).
    void send_held_item_change(std::int16_t slot);

    // Sends C0F Confirm Transaction (server S32 reply).
    void send_confirm_transaction(std::uint8_t window_id, std::int16_t action_id, bool accepted);

    // Sends C0D Close Window.
    void send_close_window(std::uint8_t window_id);

    // Sends C0E Click Window. action_id is auto-incremented.
    void send_click_window(std::uint8_t window_id, std::int16_t slot,
                           std::uint8_t button, std::uint8_t mode,
                           const proto47::SlotData& clicked = {});

    // Sends C11 Enchant Item (option 0..2) for an open enchanting table.
    void send_enchant_item(std::uint8_t window_id, std::uint8_t option);

    // Sends a C17 string plugin message (used by 1.8 MC|ItemName).
    void send_plugin_message_string(std::string_view channel, std::string_view value);

    // Sends the 1.8 anvil rename through the MC|ItemName plugin channel.
    void send_anvil_item_name(std::string_view name);

    // Sends the 1.8 beacon effect selection through MC|Beacon.
    void send_beacon_effects(std::int32_t primary, std::int32_t secondary);

    // Sends the 1.8 villager trade selection through MC|TrSel.
    void send_select_trade(std::int32_t trade_index);

    // Sends C0B Entity Action.
    void send_entity_action(std::int32_t action, std::int32_t aux_data = 0);

    // Pops one plain-text chat line, one newest health update, or one respawn
    // boundary observed since the previous frame.
    bool pop_chat(std::string* out);
    bool take_health(proto47::UpdateHealthPacket* out);
    bool take_respawn();
    bool take_transaction_reject(std::uint8_t* window_id = nullptr);
    bool take_time(proto47::TimeUpdatePacket* out);
    bool take_experience(proto47::SetExperiencePacket* out);
    bool take_abilities(proto47::PlayerAbilitiesPacket* out);
    bool take_window_items(proto47::WindowItemsPacket* out);
    bool pop_set_slot(proto47::SetSlotPacket* out);
    bool take_held_item_change(std::uint8_t* out);
    bool take_game_state(proto47::ChangeGameStatePacket* out);
    bool take_open_window(proto47::OpenWindowPacket* out);
    bool take_close_window(std::uint8_t* window_id);
    bool pop_window_property(proto47::WindowPropertyPacket* out);
    bool take_trade_list(proto47::TradeListPacket* out);

    std::uint8_t active_window_id() const { return active_window_id_; }
    std::uint8_t active_window_slots() const { return active_window_slots_; }
    const char* active_window_type() const { return active_window_type_.c_str(); }
    const char* active_window_title() const { return active_window_title_.c_str(); }
    const RemoteClientStats& stats() const { return stats_; }

    void disconnect();

private:
    RemoteClient();

    void try_connect();
    void handle_event(World* world, const proto47::SessionEvent& event);
    void enqueue_chunk(ChunkData&& chunk);
    void apply_pending(World* world);

    RemoteClientConfig config_{};
    RemoteClientStats stats_{};
    proto47::Proto47Session session_;

    bool configured_{false};
    bool started_{false};
    bool stopped_{false};
    bool suppress_stream_{false};
    bool enter_requested_{false};
    int frame_count_{0};

    std::vector<ChunkData> queue_;
    std::size_t queue_head_{0};

    // Newest unconsumed S08 (coalesced); movement report throttle timestamp.
    proto47::PlayerPosLookPacket pending_teleport_{};
    bool teleport_dirty_{false};
    unsigned long long last_move_us_{0};

    // UI-facing event queues. Chat can arrive in bursts; health is coalesced
    // to the newest value because only the current vitals matter.
    std::vector<std::string> chat_queue_{};
    proto47::UpdateHealthPacket pending_health_{};
    bool health_dirty_{false};
    bool respawn_pending_{false};
    bool transaction_reject_dirty_{false};
    std::uint8_t transaction_reject_window_{0};
    proto47::TimeUpdatePacket pending_time_{};
    bool time_dirty_{false};
    proto47::SetExperiencePacket pending_xp_{};
    bool xp_dirty_{false};
    proto47::PlayerAbilitiesPacket pending_abilities_{};
    bool abilities_dirty_{false};
    proto47::WindowItemsPacket pending_window_items_{};
    bool window_items_dirty_{false};
    proto47::TradeListPacket pending_trade_list_{};
    bool trade_list_dirty_{false};
    std::vector<proto47::SetSlotPacket> slot_queue_{};
    std::uint8_t pending_held_slot_{0};
    bool held_slot_dirty_{false};
    proto47::ChangeGameStatePacket pending_game_state_{};
    bool game_state_dirty_{false};
    proto47::OpenWindowPacket pending_open_window_{};
    bool open_window_dirty_{false};
    std::uint8_t pending_close_window_id_{0};
    bool close_window_dirty_{false};
    std::vector<proto47::WindowPropertyPacket> window_property_queue_{};

    std::unordered_map<std::int32_t, ::Entity*> remote_entities_{};
    std::unordered_map<std::string, std::string> remote_player_names_{};
    std::uint8_t active_window_id_{0};
    std::uint8_t active_window_slots_{0};
    std::string active_window_type_{};
    std::string active_window_title_{};
    // Protocol 47 keeps an independent click-transaction counter per window.
    // Index is the unsigned wire window id (0..255); 0 means "not used yet"
    // and the first generated action id is 1. The wire field is a signed short,
    // but the counter itself wraps as an unsigned 16-bit value.
    std::uint16_t next_action_id_[256]{};
    void clear_remote_entities();
    void handle_spawn_player(World* world, const proto47::SpawnPlayerPacket& pkt);
    void handle_spawn_object(World* world, const proto47::SpawnObjectPacket& pkt);
    void handle_spawn_mob(World* world, const proto47::SpawnMobPacket& pkt);
    void handle_entity_equipment(const proto47::EntityEquipmentPacket& pkt);
    void handle_animation(const proto47::AnimationPacket& pkt);
    void handle_entity_velocity(const proto47::EntityVelocityPacket& pkt);
    void handle_entity_teleport(const proto47::EntityTeleportPacket& pkt);
    void handle_entity_rel_move(const proto47::EntityRelMovePacket& pkt);
    void handle_entity_look(const proto47::EntityLookPacket& pkt);
    void handle_entity_look_rel_move(const proto47::EntityLookRelMovePacket& pkt);
    void handle_entity_head_look(const proto47::EntityHeadLookPacket& pkt);
    void handle_entity_status(const proto47::EntityStatusPacket& pkt);
    void handle_entity_metadata(const proto47::EntityMetadataPacket& pkt);
    void handle_destroy_entities(const proto47::DestroyEntitiesPacket& pkt);
    void handle_player_list_item(const proto47::PlayerListItemPacket& pkt);
};

// C-friendly guard for render/translation units that should not include the
// whole controller header.
bool remote_client_suppresses_stream();

// UI-facing helpers (implemented in client_sync.cpp; safe to forward-declare
// from a screen without pulling the whole session header).
//
// Parses "host", "host:port" or "[ipv6]:port". A missing port defaults to
// 25565. Writes a NUL-terminated host (up to host_cap bytes) and the port.
// Returns false on an empty/malformed target.
bool remote_client_parse_target(const char* text, char* host_out, int host_cap,
                                int* port_out);

// Configures the singleton to connect to the chosen server once the game loop
// pumps it (i.e. after entering a world). Overrides any OCH_NET_CONNECT target.
void remote_client_arm_target(const char* host, int port);

// Drops any "CODE[:PASS]@" room descriptor left by a parse_target() call that
// is NOT followed by arm_target() (e.g. saving a server to the list). Prevents
// a stale room code from being applied to a later saved-server join.
void remote_client_clear_pending_room();

// Direct-join request consumed by the main loop, and lifecycle hooks used by
// the engine's world teardown / join cancellation paths.
void remote_client_request_enter();
bool remote_client_take_enter_request();
void remote_client_cancel_enter();
void remote_client_world_released();

}  // namespace och::net

#endif  // OCH_EX_NET_CLIENT_SYNC_H
