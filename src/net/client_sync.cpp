#include "net/client_sync.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

#include "net/block_interact.h"
#include "net/block_remap.h"
#include "net/chunk_writer.h"
#include "net/master_relay_transport.h"
#include "net/master_room.h"
#include "net/transport.h"
#include "platform/dialog.h"
#include "platform/time.h"
#include "world/level/level.h"
#include "world/level/world.h"
#include "world/entity/entity.h"
#include "world/entity/mob.h"
#include "world/entity/player.h"
#include "world/item/item_instance.h"
#include "world/entity/animal/pig.h"
#include "world/entity/animal/cow.h"
#include "world/entity/animal/sheep.h"
#include "world/entity/animal/chicken.h"
#include "world/entity/animal/wolf.h"
#include "world/entity/animal/ozelot.h"
#include "world/entity/animal/mushroom_cow.h"
#include "world/entity/animal/squid.h"
#include "world/entity/animal/snow_man.h"
#include "world/entity/animal/villager_golem.h"
#include "world/entity/monster/zombie.h"
#include "world/entity/monster/skeleton.h"
#include "world/entity/monster/creeper.h"
#include "world/entity/monster/spider.h"
#include "world/entity/monster/enderman.h"
#include "world/entity/monster/slime.h"
#include "world/entity/monster/pig_zombie.h"
#include "world/entity/monster/witch.h"
#include "world/entity/monster/silverfish.h"
#include "world/entity/monster/lava_slime.h"
#include "world/entity/monster/blaze.h"
#include "world/entity/monster/ghast.h"
#include "world/entity/npc/villager.h"
#include "world/entity/entity_types.h"
#include "world/entity/arrow.h"
#include "world/entity/throwable.h"
#include "world/entity/fireball.h"
#include "world/entity/primed_tnt.h"
#include "world/entity/falling_tile.h"
#include "world/entity/item_entity.h"
#include "world/entity/experience_orb.h"

extern bool g_worldBuilt;

namespace och::net {

namespace {

// C06 movement reports are capped to ~20 Hz (one per Java game tick). The
// render loop may run faster (or produce several ticks per frame); time-based
// throttling keeps the rate consistent across PC/PS2/3DS/... .
constexpr unsigned long long kMoveIntervalUs = 50000ULL;

// Room descriptor carried from remote_client_parse_target() (which sees the
// raw "CODE[:PASS]@host:port" text) to remote_client_arm_target() (which
// builds the config). Consumed/cleared on every arm.
std::string g_pending_master_code;
std::string g_pending_master_password;

// "host:port" / "[ipv6]:port" / "host" -> host + port.
void parse_connect_env(const char* value, std::string* host, std::uint16_t* port) {
    if (value == nullptr || *value == '\0') return;
    std::string v(value);

    // Strip a possible [host]:port bracket form minimally.
    if (!v.empty() && v.front() == '[') {
        const std::size_t close = v.find(']');
        if (close != std::string::npos) {
            *host = v.substr(1, close - 1);
            if (close + 1 < v.size() && v[close + 1] == ':') {
                const int p = std::atoi(v.c_str() + close + 2);
                if (p > 0 && p < 65536) *port = static_cast<std::uint16_t>(p);
            }
            return;
        }
    }

    const std::size_t colon = v.rfind(':');
    if (colon == std::string::npos) {
        *host = v;
        return;
    }
    *host = v.substr(0, colon);
    const int p = std::atoi(v.c_str() + colon + 1);
    if (p > 0 && p < 65536) *port = static_cast<std::uint16_t>(p);
}

// Login name precedence:
//   1. OCH_NET_USER (headless/dev override),
//   2. an explicit RemoteClientConfig::username (tests/harnesses),
//   3. the engine profile edited in the UI (g_playerName),
//   4. the historical OCHPlayer fallback.
// Every source is normalised to the offline 1.8 profile alphabet.
std::string resolve_login_username(const RemoteClientConfig& config) {
    char clean[PLAYER_NAME_MAX + 1];

    const char* env_user = std::getenv("OCH_NET_USER");
    if (env_user != nullptr && env_user[0] != '\0') {
        normalizePlayerName(clean, sizeof(clean), env_user);
        return std::string(clean);
    }

    if (!config.username.empty()) {
        normalizePlayerName(clean, sizeof(clean), config.username.c_str());
        return std::string(clean);
    }

    normalizePlayerName(clean, sizeof(clean), g_playerName);
    if (clean[0] != '\0') return std::string(clean);
    return std::string("OCHPlayer");
}

// Wire slot -> engine item. Block items share the block-id space, so ids
// below 256 go through the same Java->engine remap as chunk block states
// (the four swapped slab/rail ids would otherwise render as each other).
ItemInstance remoteSlotToItem(const proto47::SlotData& s) {
    if (s.block_id < 0 || s.count == 0) return ItemInstance();
    int id = s.block_id;
    if (id < 256) id = block_java18_to_och(static_cast<std::uint8_t>(id));
    return ItemInstance(static_cast<short>(id), static_cast<short>(s.count),
                        static_cast<short>(s.damage));
}

}  // namespace

RemoteClient& RemoteClient::instance() {
    static RemoteClient s_instance;
    return s_instance;
}

RemoteClient::RemoteClient() = default;

void RemoteClient::configure_from_env() {
    const char* target = std::getenv("OCH_NET_CONNECT");
    if (target == nullptr || *target == '\0') return;

    RemoteClientConfig cfg;

    // Optional "CODE[:PASS]@host:port" master-relay target in OCH_NET_CONNECT.
    std::string hostpart = target;
    master::RoomTarget mt;
    if (master::classify_target(target, &mt) == master::TargetKind::Master) {
        hostpart = mt.hostport;
        cfg.master_relay = true;
        cfg.master_code = mt.code;
        cfg.master_password = mt.password;
    }
    parse_connect_env(hostpart.c_str(), &cfg.host, &cfg.port);

    // Explicit room overrides for headless/harness runs.
    if (const char* room = std::getenv("OCH_ROOM")) {
        if (*room) {
            cfg.master_relay = true;
            cfg.master_code = master::normalize_code(room);
        }
    }
    if (const char* rp = std::getenv("OCH_ROOM_PASS"))
        if (*rp) cfg.master_password = rp;

    if (const char* user = std::getenv("OCH_NET_USER"))
        if (*user) cfg.username = user;
    if (const char* budget = std::getenv("OCH_NET_CHUNK_BUDGET")) {
        const int b = std::atoi(budget);
        if (b >= 1 && b <= 64) cfg.apply_budget = b;
    }
    configure(cfg);
}

void RemoteClient::configure(const RemoteClientConfig& config) {
    config_ = config;
    configured_ = true;
    stopped_ = false;
    started_ = false;
    suppress_stream_ = false;
    frame_count_ = 0;
    stats_ = RemoteClientStats{};
    stats_.configured = true;
    queue_.clear();
    queue_head_ = 0;
    teleport_dirty_ = false;
    pending_teleport_ = proto47::PlayerPosLookPacket{};
    last_move_us_ = 0;
    enter_requested_ = false;
    chat_queue_.clear();
    pending_health_ = proto47::UpdateHealthPacket{};
    health_dirty_ = false;
    respawn_pending_ = false;
    pending_time_ = proto47::TimeUpdatePacket{};
    time_dirty_ = false;
    pending_xp_ = proto47::SetExperiencePacket{};
    xp_dirty_ = false;
    pending_abilities_ = proto47::PlayerAbilitiesPacket{};
    abilities_dirty_ = false;
    pending_window_items_ = proto47::WindowItemsPacket{};
    window_items_dirty_ = false;
    pending_trade_list_ = proto47::TradeListPacket{};
    trade_list_dirty_ = false;
    transaction_reject_dirty_ = false;
    transaction_reject_window_ = 0;
    slot_queue_.clear();
    pending_held_slot_ = 0;
    held_slot_dirty_ = false;
    pending_game_state_ = proto47::ChangeGameStatePacket{};
    game_state_dirty_ = false;
    open_window_dirty_ = false;
    close_window_dirty_ = false;
    pending_close_window_id_ = 0;
    pending_open_window_ = proto47::OpenWindowPacket{};
    window_property_queue_.clear();
    clear_remote_entities();
    remote_player_names_.clear();
    active_window_id_ = 0;
    active_window_slots_ = 0;
    active_window_type_.clear();
    active_window_title_.clear();
    for (int i = 0; i < 256; ++i) next_action_id_[i] = 1;
}

bool RemoteClient::take_enter_request() {
    const bool requested = enter_requested_;
    enter_requested_ = false;
    return requested;
}

void RemoteClient::shutdown() {
    if (started_) session_.close();
    started_ = false;
    stopped_ = true;
    configured_ = false;
    suppress_stream_ = false;
    enter_requested_ = false;
    teleport_dirty_ = false;
    queue_.clear();
    queue_head_ = 0;
    chat_queue_.clear();
    health_dirty_ = false;
    respawn_pending_ = false;
    time_dirty_ = false;
    xp_dirty_ = false;
    abilities_dirty_ = false;
    window_items_dirty_ = false;
    pending_trade_list_ = proto47::TradeListPacket{};
    trade_list_dirty_ = false;
    transaction_reject_dirty_ = false;
    transaction_reject_window_ = 0;
    slot_queue_.clear();
    held_slot_dirty_ = false;
    pending_held_slot_ = 0;
    open_window_dirty_ = false;
    close_window_dirty_ = false;
    pending_close_window_id_ = 0;
    pending_open_window_ = proto47::OpenWindowPacket{};
    window_property_queue_.clear();
    clear_remote_entities();
    remote_player_names_.clear();
    active_window_id_ = 0;
    active_window_slots_ = 0;
    active_window_type_.clear();
    active_window_title_.clear();
    for (int i = 0; i < 256; ++i) next_action_id_[i] = 1;
    stats_ = RemoteClientStats{};
}

void RemoteClient::try_connect() {
    proto47::SessionConfig sc;
    sc.host = config_.host;
    sc.port = config_.port;
    // Resolve at connect time so a name changed after arming the target is used.
    sc.username = resolve_login_username(config_);
    sc.auto_keep_alive = true;
    sc.auto_echo_position = config_.echo_position;

    // Build the platform TCP transport and optionally wrap it in the
    // master-room relay handshake. The session then speaks plain Protocol 47
    // over whichever transport it is given.
    std::unique_ptr<ITransport> transport = create_default_transport();
    if (config_.master_relay && !config_.master_code.empty()) {
        master::RoomCredentials cred{config_.master_code, config_.master_password};
        transport =
            std::make_unique<master::MasterRelayTransport>(std::move(transport), cred);
    }
    session_.set_transport(std::move(transport));

    ++stats_.connect_attempts;
    const proto47::SessionStatus st = session_.connect(sc);
    if (st == proto47::SessionStatus::ok) {
        started_ = true;
        stats_.last_error.clear();
    } else {
        started_ = false;
        stats_.last_error = session_.last_error();
    }
}

void RemoteClient::enqueue_chunk(ChunkData&& chunk) {
    queue_.push_back(std::move(chunk));
    ++stats_.chunks_decoded;
}

void RemoteClient::handle_event(World* world, const proto47::SessionEvent& ev) {
    switch (ev.kind) {
        case proto47::SessionEventKind::join_game:
            stats_.joined = true;
            stats_.connected = true;
            suppress_stream_ = true;  // server now owns the terrain window
            pending_game_state_.reason = 3;
            pending_game_state_.value = static_cast<float>(ev.join.gamemode & 0x7F);
            game_state_dirty_ = true;
            // Declare client settings (notably a small view distance so the
            // chunk burst fits the 16x16 ring). Safe to send right after Join.
            {
                proto47::ClientSettingsPacket settings;
                settings.view_distance =
                    static_cast<std::int8_t>(config_.view_distance);
                if (session_.send_client_settings(settings) !=
                    proto47::SessionStatus::ok) {
                    stats_.last_error = session_.last_error();
                }
            }
            // Identify as a vanilla-compatible client.
            send_plugin_message_string("MC|Brand", "vanilla");
            break;

        case proto47::SessionEventKind::chat:
            if (!ev.text.empty()) chat_queue_.push_back(ev.text);
            break;

        case proto47::SessionEventKind::update_health:
            pending_health_ = ev.health;
            health_dirty_ = true;
            break;

        case proto47::SessionEventKind::respawn:
            respawn_pending_ = true;
            pending_game_state_.reason = 3;
            pending_game_state_.value = static_cast<float>(ev.respawn.gamemode & 0x7F);
            game_state_dirty_ = true;
            break;

        case proto47::SessionEventKind::time_update:
            pending_time_ = ev.time; time_dirty_ = true; break;
        case proto47::SessionEventKind::set_experience:
            pending_xp_ = ev.xp; xp_dirty_ = true; break;
        case proto47::SessionEventKind::player_abilities:
            pending_abilities_ = ev.abilities; abilities_dirty_ = true; break;
        case proto47::SessionEventKind::window_items:
            pending_window_items_ = ev.windowItems; window_items_dirty_ = true; break;
        case proto47::SessionEventKind::window_property:
            if (window_property_queue_.size() < 256) window_property_queue_.push_back(ev.windowProperty);
            break;
        case proto47::SessionEventKind::confirm_transaction: {
            const proto47::ConfirmTransactionPacket& ct = ev.confirmTransaction;
            // Vanilla 1.8 only apologises for a rejected transaction when the
            // window still exists (0 is the player inventory container). The
            // C0F must carry accepted=true, not the server's false verdict.
            if (!ct.accepted && (ct.window_id == 0 || ct.window_id == active_window_id_)) {
                send_confirm_transaction(ct.window_id, ct.action_id, true);
                ++stats_.transaction_rejections;
                transaction_reject_dirty_ = true;
                transaction_reject_window_ = ct.window_id;
            }
            break;
        }
        case proto47::SessionEventKind::custom_payload:
            if (ev.customPayload.channel == "MC|TrList") {
                ByteReader r(ev.customPayload.data.data(), ev.customPayload.data.size());
                const auto tl = proto47::decode_trade_list(r);
                if (tl.ok()) { pending_trade_list_ = tl.value; trade_list_dirty_ = true; }
            }
            break;
        case proto47::SessionEventKind::set_slot:
            slot_queue_.push_back(ev.slot); break;
        case proto47::SessionEventKind::held_item_change:
            pending_held_slot_ = ev.held.slot; held_slot_dirty_ = true; break;
        case proto47::SessionEventKind::spawn_player:
            handle_spawn_player(world, ev.spawnPlayer); break;
        case proto47::SessionEventKind::spawn_object:
            handle_spawn_object(world, ev.spawnObject); break;
        case proto47::SessionEventKind::spawn_mob:
            handle_spawn_mob(world, ev.spawnMob); break;
        case proto47::SessionEventKind::entity_equipment:
            handle_entity_equipment(ev.entityEquipment); break;
        case proto47::SessionEventKind::animation:
            handle_animation(ev.animation); break;
        case proto47::SessionEventKind::collect_item: {
            proto47::DestroyEntitiesPacket d;
            d.entity_ids.push_back(ev.collectItem.collected_entity_id);
            handle_destroy_entities(d);
            break;
        }
        case proto47::SessionEventKind::entity_velocity:
            handle_entity_velocity(ev.entityVelocity); break;
        case proto47::SessionEventKind::entity_teleport:
            handle_entity_teleport(ev.entityTeleport); break;
        case proto47::SessionEventKind::entity_rel_move:
            handle_entity_rel_move(ev.entityRelMove); break;
        case proto47::SessionEventKind::entity_look:
            handle_entity_look(ev.entityLook); break;
        case proto47::SessionEventKind::entity_look_rel_move:
            handle_entity_look_rel_move(ev.entityLookRelMove); break;
        case proto47::SessionEventKind::entity_head_look:
            handle_entity_head_look(ev.entityHeadLook); break;
        case proto47::SessionEventKind::entity_on_ground: {
            auto it = remote_entities_.find(ev.entityRelMove.entity_id);
            if (it != remote_entities_.end() && it->second)
                it->second->onGround = ev.entityRelMove.on_ground;
            break;
        }
        case proto47::SessionEventKind::entity_status:
            handle_entity_status(ev.entityStatus); break;
        case proto47::SessionEventKind::entity_metadata:
            handle_entity_metadata(ev.entityMetadata); break;
        case proto47::SessionEventKind::destroy_entities:
            handle_destroy_entities(ev.destroyEntities); break;
        case proto47::SessionEventKind::player_list_item:
            handle_player_list_item(ev.playerList); break;
        case proto47::SessionEventKind::open_window:
            active_window_id_ = ev.openWindow.window_id;
            active_window_slots_ = ev.openWindow.slot_count;
            active_window_type_ = ev.openWindow.type;
            active_window_title_ = ev.openWindow.title;
            next_action_id_[active_window_id_] = 1;
            pending_open_window_ = ev.openWindow;
            open_window_dirty_ = true;
            break;
        case proto47::SessionEventKind::close_window:
            pending_close_window_id_ = ev.closeWindow.window_id;
            close_window_dirty_ = true;
            if (ev.closeWindow.window_id == active_window_id_) {
                active_window_id_ = 0;
                active_window_slots_ = 0;
                active_window_type_.clear();
                active_window_title_.clear();
            }
            break;
        case proto47::SessionEventKind::change_game_state:
            pending_game_state_ = ev.gameState; game_state_dirty_ = true; break;

        case proto47::SessionEventKind::player_pos_look:
            stats_.has_anchor = true;
            stats_.anchor_x = ev.posLook.x;
            stats_.anchor_y = ev.posLook.y;
            stats_.anchor_z = ev.posLook.z;
            stats_.anchor_yaw = ev.posLook.yaw;
            stats_.anchor_pitch = ev.posLook.pitch;
            // Coalesce a burst of S08 to the newest; the game hook consumes
            // it once, snaps the LocalPlayer and confirms with C06.
            pending_teleport_ = ev.posLook;
            teleport_dirty_ = true;
            ++stats_.teleports;
            break;

        case proto47::SessionEventKind::chunk_data: {
            ++stats_.chunk_events;
            if (ev.value == 0x21) {
                ChunkData chunk;
                const ChunkDataError e =
                    decode_map_chunk(ev.raw.data(), ev.raw.size(), chunk, true);
                if (e == ChunkDataError::ok) enqueue_chunk(std::move(chunk));
                else ++stats_.chunks_failed;
            } else if (ev.value == 0x26) {
                std::vector<ChunkData> bulk;
                const ChunkDataError e =
                    decode_map_chunk_bulk(ev.raw.data(), ev.raw.size(), bulk);
                if (e == ChunkDataError::ok) {
                    for (ChunkData& c : bulk) enqueue_chunk(std::move(c));
                } else {
                    ++stats_.chunks_failed;
                }
            }
            break;
        }

        case proto47::SessionEventKind::block_change: {
            // S23: apply the server-authoritative single-block change to the
            // live World (remap + light + dirty mesh inside the writer).
            if (world != nullptr) {
                const BlockPos& bp = ev.block.pos;
                const ChunkWriteStatus st = chunk_writer_apply_block_change(
                    world, bp.x, bp.y, bp.z, ev.block.block_state_id);
                if (st == ChunkWriteStatus::ok) ++stats_.block_changes;
                else ++stats_.block_changes_failed;
            }
            break;
        }
        case proto47::SessionEventKind::multi_block_change: {
            if (world != nullptr) {
                for (std::size_t i = 0; i < ev.multiBlock.records.size(); ++i) {
                    const auto& rec = ev.multiBlock.records[i];
                    // chunk_x/z are raw server VarInts: widen before the
                    // multiply (signed overflow is UB) and drop records
                    // outside the vanilla ±30M block border.
                    const long long wx = static_cast<long long>(ev.multiBlock.chunk_x) * 16 +
                                         ((rec.xz >> 4) & 0x0F);
                    const long long wz = static_cast<long long>(ev.multiBlock.chunk_z) * 16 +
                                         (rec.xz & 0x0F);
                    if (wx < -30000000LL || wx > 30000000LL ||
                        wz < -30000000LL || wz > 30000000LL) {
                        ++stats_.block_changes_failed;
                        continue;
                    }
                    const int x = static_cast<int>(wx);
                    const int z = static_cast<int>(wz);
                    const int y = rec.y;
                    const ChunkWriteStatus st = chunk_writer_apply_block_change(world, x, y, z, rec.block_state_id);
                    if (st == ChunkWriteStatus::ok) ++stats_.block_changes;
                    else ++stats_.block_changes_failed;
                }
            }
            break;
        }

        case proto47::SessionEventKind::disconnected:
            stats_.connected = false;
            stats_.joined = false;
            suppress_stream_ = false;
            stopped_ = true;  // v1: no auto-reconnect; restart the game/connect
            stats_.last_error = ev.text;
            break;

        default:
            break;
    }
}

void RemoteClient::apply_pending(World* world) {
    if (world == nullptr) return;

    int budget = config_.apply_budget;
    while (budget-- > 0 && queue_head_ < queue_.size()) {
        ChunkData& chunk = queue_[queue_head_++];
        ChunkWriterStats ws;
        const ChunkWriteStatus st = chunk_writer_apply(world, chunk, {}, &ws);
        if (st == ChunkWriteStatus::ok) ++stats_.chunks_applied;
        else ++stats_.chunks_failed;
    }

    // Compact the consumed prefix occasionally.
    if (queue_head_ >= 32 && queue_head_ * 2 >= queue_.size()) {
        queue_.erase(queue_.begin(), queue_.begin() +
                                   static_cast<std::ptrdiff_t>(queue_head_));
        queue_head_ = 0;
    }

    stats_.chunks_queued = static_cast<int>(queue_.size() - queue_head_);
}

void RemoteClient::frame(World* world) {
    if (!configured_ || stopped_) return;

    ++frame_count_;
    if (!started_) {
        // Retry a missing/refused server at a low cadence instead of every
        // frame (connect() is a blocking TCP attempt on PC).
        if (frame_count_ == 1 || (frame_count_ % 120) == 0) try_connect();
        if (!started_) return;
    }

    const proto47::SessionStatus st = session_.poll();
    (void)st;

    // The engine may have deleted remote copies itself (despawn/death sweep
    // in tickEntities). Drop those map entries by pointer identity against
    // the live entity list only -- never dereference a suspect pointer.
    if (g_worldBuilt && !remote_entities_.empty()) {
        for (auto it = remote_entities_.begin(); it != remote_entities_.end();) {
            bool alive = false;
            for (::Entity* live : g_level.entities) {
                if (live == it->second) { alive = true; break; }
            }
            if (!alive) it = remote_entities_.erase(it);
            else ++it;
        }
    }

    proto47::SessionEvent ev;
    while (session_.pop_event(ev)) handle_event(world, ev);

    // A protocol/transport failure closes the session without a disconnect
    // event in every path; stop pumping rather than spinning.
    if (session_.state() == proto47::ConnState::closed && started_) {
        stats_.connected = false;
        stats_.joined = false;
        suppress_stream_ = false;
        stopped_ = true;
        if (stats_.last_error.empty()) stats_.last_error = session_.last_error();
        return;
    }

    apply_pending(world);
}

bool RemoteClient::anchor(double* x, double* y, double* z,
                          float* yaw, float* pitch) const {
    if (!stats_.has_anchor) return false;
    if (x) *x = stats_.anchor_x;
    if (y) *y = stats_.anchor_y;
    if (z) *z = stats_.anchor_z;
    if (yaw) *yaw = stats_.anchor_yaw;
    if (pitch) *pitch = stats_.anchor_pitch;
    return true;
}

bool RemoteClient::consume_teleport(const MotionPose& current_pose,
                                    bool on_ground, MotionPose* snap) {
    if (!teleport_dirty_) return false;
    teleport_dirty_ = false;

    const proto47::PlayerPosLookPacket raw = pending_teleport_;
    MotionPose target =
        resolve_teleport(raw.x, raw.y, raw.z, raw.yaw, raw.pitch, raw.flags,
                         current_pose);
    // Java float->double serialization can produce values like
    // 3.9999998807907104 for an integer block edge; round to the nearest
    // integer when extremely close so the player doesn't spawn inside the
    // support block and fail collision/ground checks.
    {
        const double ry = std::floor(target.y + 0.5);
        if (std::fabs(target.y - ry) < 0.001) target.y = ry;
    }
    if (snap != nullptr) *snap = target;

    // Confirm the teleport with the resolved ABSOLUTE protocol values. Pitch
    // round-trips through the engine convention (target.pitch is +up).
    proto47::PlayerPosLookPacket confirm;
    confirm.x = target.x;
    confirm.y = target.y;
    confirm.z = target.z;
    confirm.yaw = target.yaw;
    confirm.pitch = engine_pitch_to_proto(target.pitch);
    confirm.on_ground = on_ground;
    if (session_.send_player_position(confirm) ==
        proto47::SessionStatus::ok) {
        ++stats_.position_packets;
        last_move_us_ = sysTimeUs64();
    }
    return true;
}

void RemoteClient::report_movement(const MotionPose& pose, bool on_ground,
                                   bool force) {
    // Do not report a local spawn pose before the server has assigned the
    // player's position (first S08), and do not write to a closed session.
    if (!started_ || stopped_ || !stats_.joined || !stats_.has_anchor) return;

    const unsigned long long now = sysTimeUs64();
    if (!force && last_move_us_ != 0 &&
        now - last_move_us_ < kMoveIntervalUs) {
        return;
    }

    proto47::PlayerPosLookPacket pkt;
    pkt.x = pose.x;
    pkt.y = pose.y;
    pkt.z = pose.z;
    pkt.yaw = pose.yaw;
    pkt.pitch = engine_pitch_to_proto(pose.pitch);
    pkt.on_ground = on_ground;
    if (session_.send_player_position(pkt) == proto47::SessionStatus::ok) {
        ++stats_.position_packets;
        last_move_us_ = now;
    }
}

void RemoteClient::send_digging(proto47::DigStatus status, int x, int y, int z,
                                int engine_face) {
    if (!started_ || stopped_ || !stats_.joined) return;

    proto47::PlayerDiggingPacket pkt;
    pkt.status = status;
    pkt.pos = BlockPos{x, y, z};
    pkt.face = static_cast<std::uint8_t>(engine_face_to_proto(engine_face));
    if (session_.send_player_digging(pkt) == proto47::SessionStatus::ok)
        ++stats_.dig_packets;
}

void RemoteClient::send_placement(int x, int y, int z, int engine_face,
                                  const proto47::SlotData& held,
                                  float cursor_x, float cursor_y,
                                  float cursor_z) {
    if (!started_ || stopped_ || !stats_.joined) return;

    proto47::BlockPlacementPacket pkt;
    pkt.pos = BlockPos{x, y, z};
    pkt.face = static_cast<std::uint8_t>(engine_face_to_proto(engine_face));
    pkt.held = held;
    pkt.cursor_x = cursor_to_proto(cursor_x);
    pkt.cursor_y = cursor_to_proto(cursor_y);
    pkt.cursor_z = cursor_to_proto(cursor_z);
    if (session_.send_block_placement(pkt) == proto47::SessionStatus::ok)
        ++stats_.place_packets;
}

void RemoteClient::send_chat_message(std::string_view message) {
    if (!started_ || stopped_ || !stats_.joined || message.empty()) return;
    if (session_.send_chat(message) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_respawn_request() {
    if (!started_ || stopped_ || !stats_.joined) return;
    proto47::ClientStatusPacket status;
    status.action = 0;  // Perform respawn in Protocol 47.
    if (session_.send_client_status(status) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_held_item_change(std::int16_t slot) {
    if (!started_ || stopped_ || !stats_.joined) return;
    if (session_.send_framed(proto47::encode_held_item_change(slot)) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_confirm_transaction(std::uint8_t window_id, std::int16_t action_id, bool accepted) {
    if (!started_ || stopped_ || !stats_.joined) return;
    proto47::ConfirmTransactionPacket pkt;
    pkt.window_id = window_id;
    pkt.action_id = action_id;
    pkt.accepted = accepted;
    if (session_.send_framed(proto47::encode_confirm_transaction(pkt)) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_close_window(std::uint8_t window_id) {
    if (!started_ || stopped_ || !stats_.joined) return;
    if (session_.send_framed(proto47::encode_close_window(window_id)) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_click_window(std::uint8_t window_id, std::int16_t slot,
                                     std::uint8_t button, std::uint8_t mode,
                                     const proto47::SlotData& clicked) {
    if (!started_ || stopped_ || !stats_.joined) return;
    proto47::ClickWindowPacket pkt;
    pkt.window_id = window_id;
    pkt.slot = slot;
    pkt.button = button;
    std::uint16_t& action_id = next_action_id_[window_id];
    if (action_id == 0) action_id = 1;
    pkt.action_id = static_cast<std::int16_t>(action_id);
    ++action_id;  // unsigned wrap is well defined and matches the short counter
    pkt.mode = mode;
    pkt.clicked = clicked;
    if (session_.send_framed(proto47::encode_click_window(pkt)) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

void RemoteClient::send_enchant_item(std::uint8_t window_id, std::uint8_t option) {
    if (!started_ || stopped_ || !stats_.joined) return;
    if (option > 2) return;
    if (session_.send_framed(proto47::encode_enchant_item(window_id, option)) !=
        proto47::SessionStatus::ok) {
        stats_.last_error = session_.last_error();
    }
}

void RemoteClient::send_plugin_message_string(std::string_view channel,
                                              std::string_view value) {
    if (!started_ || stopped_ || !stats_.joined || channel.empty()) return;
    if (session_.send_framed(proto47::encode_plugin_message_string(channel, value)) !=
        proto47::SessionStatus::ok) {
        stats_.last_error = session_.last_error();
    }
}

void RemoteClient::send_anvil_item_name(std::string_view name) {
    // Protocol 47 has no dedicated Name Item packet; the anvil screen sends
    // MC|ItemName as a string plugin message on every edit/confirmation.
    send_plugin_message_string("MC|ItemName", name);
}

void RemoteClient::send_beacon_effects(std::int32_t primary,
                                       std::int32_t secondary) {
    // 1.8 beacon selection uses the MC|Beacon plugin channel with two ints.
    if (!started_ || stopped_ || !stats_.joined) return;
    if (session_.send_framed(proto47::encode_plugin_message_two_ints("MC|Beacon", primary, secondary)) !=
        proto47::SessionStatus::ok) {
        stats_.last_error = session_.last_error();
    }
}

void RemoteClient::send_select_trade(std::int32_t trade_index) {
    // 1.8 villager trade selection uses the MC|TrSel plugin channel.
    if (!started_ || stopped_ || !stats_.joined || trade_index < 0) return;
    if (session_.send_framed(proto47::encode_plugin_message_int("MC|TrSel", trade_index)) !=
        proto47::SessionStatus::ok) {
        stats_.last_error = session_.last_error();
    }
}

void RemoteClient::send_entity_action(std::int32_t action, std::int32_t aux_data) {
    if (!started_ || stopped_ || !stats_.joined) return;
    if (session_.send_framed(proto47::encode_entity_action(session_.entity_id(), action, aux_data)) != proto47::SessionStatus::ok)
        stats_.last_error = session_.last_error();
}

bool RemoteClient::pop_chat(std::string* out) {
    if (chat_queue_.empty()) return false;
    if (out != nullptr) *out = std::move(chat_queue_.front());
    chat_queue_.erase(chat_queue_.begin());
    return true;
}

bool RemoteClient::take_health(proto47::UpdateHealthPacket* out) {
    if (!health_dirty_) return false;
    health_dirty_ = false;
    if (out != nullptr) *out = pending_health_;
    return true;
}

bool RemoteClient::take_respawn() {
    const bool pending = respawn_pending_;
    respawn_pending_ = false;
    return pending;
}

bool RemoteClient::take_transaction_reject(std::uint8_t* window_id) {
    if (!transaction_reject_dirty_) return false;
    transaction_reject_dirty_ = false;
    if (window_id) *window_id = transaction_reject_window_;
    return true;
}

bool RemoteClient::take_time(proto47::TimeUpdatePacket* out) {
    if (!time_dirty_) return false;
    time_dirty_ = false;
    if (out) *out = pending_time_;
    return true;
}
bool RemoteClient::take_experience(proto47::SetExperiencePacket* out) {
    if (!xp_dirty_) return false;
    xp_dirty_ = false;
    if (out) *out = pending_xp_;
    return true;
}
bool RemoteClient::take_abilities(proto47::PlayerAbilitiesPacket* out) {
    if (!abilities_dirty_) return false;
    abilities_dirty_ = false;
    if (out) *out = pending_abilities_;
    return true;
}
bool RemoteClient::take_window_items(proto47::WindowItemsPacket* out) {
    if (!window_items_dirty_) return false;
    window_items_dirty_ = false;
    if (out) *out = std::move(pending_window_items_);
    return true;
}
bool RemoteClient::take_trade_list(proto47::TradeListPacket* out) {
    if (!trade_list_dirty_) return false;
    trade_list_dirty_ = false;
    if (out) *out = std::move(pending_trade_list_);
    return true;
}
bool RemoteClient::pop_set_slot(proto47::SetSlotPacket* out) {
    if (slot_queue_.empty()) return false;
    if (out) *out = std::move(slot_queue_.front());
    slot_queue_.erase(slot_queue_.begin());
    return true;
}

bool RemoteClient::take_held_item_change(std::uint8_t* out) {
    if (!held_slot_dirty_) return false;
    held_slot_dirty_ = false;
    if (out) *out = pending_held_slot_;
    return true;
}

bool RemoteClient::take_game_state(proto47::ChangeGameStatePacket* out) {
    if (!game_state_dirty_) return false;
    game_state_dirty_ = false;
    if (out) *out = pending_game_state_;
    return true;
}

bool RemoteClient::take_open_window(proto47::OpenWindowPacket* out) {
    if (!open_window_dirty_) return false;
    open_window_dirty_ = false;
    if (out) *out = pending_open_window_;
    return true;
}

bool RemoteClient::take_close_window(std::uint8_t* window_id) {
    if (!close_window_dirty_) return false;
    close_window_dirty_ = false;
    if (window_id) *window_id = pending_close_window_id_;
    return true;
}

bool RemoteClient::pop_window_property(proto47::WindowPropertyPacket* out) {
    if (window_property_queue_.empty()) return false;
    if (out) *out = window_property_queue_.front();
    window_property_queue_.erase(window_property_queue_.begin());
    return true;
}

void RemoteClient::clear_remote_entities() {
    for (auto& kv : remote_entities_) {
        ::Entity* e = kv.second;
        if (!e) continue;
        // removeEntityNow() already unlinks AND deletes the entity; an
        // additional delete here would be a double free.
        if (g_worldBuilt) g_level.removeEntityNow(e);
        else delete e;
    }
    remote_entities_.clear();
}

void RemoteClient::handle_spawn_object(World* world, const proto47::SpawnObjectPacket& pkt) {
    if (!world || !g_worldBuilt) return;
    auto dup = remote_entities_.find(pkt.entity_id);
    if (dup != remote_entities_.end() && dup->second) {
        dup->second->setPos(static_cast<float>(pkt.x),
                            static_cast<float>(pkt.y + dup->second->heightOffset),
                            static_cast<float>(pkt.z));
        return;
    }

    // Types whose state is fully described by this packet (position +
    // optional velocity), plus item/XP-orbs whose stack/value arrives in
    // the Entity Metadata packet the server sends right after spawning.
    // Item-frame orientation and armor-stand pose are metadata-only too
    // but have no simple engine counterpart here, so 19/30 stay unspawned.
    ::Entity* e = nullptr;
    switch (pkt.type) {
        case 1: e = new ItemEntity(&g_level); break;
        case 2: e = new ExperienceOrb(&g_level); break;
        case 10: e = new Arrow(&g_level); break;
        case 11: e = new Throwable(&g_level, EntityTypes::IdSnowball); break;
        case 12: e = new Throwable(&g_level, EntityTypes::IdThrownEgg); break;
        case 13: e = new Fireball(&g_level); break;
        case 14: e = new SmallFireball(&g_level); break;
        case 15: e = new Throwable(&g_level, EntityTypes::IdThrownEnderpearl); break;
        case 17: e = new Throwable(&g_level, EntityTypes::IdThrownPotion); break;
        case 18: e = new Throwable(&g_level, EntityTypes::IdThrownExpBottle); break;
        case 21: e = new PrimedTnt(&g_level); break;
        case 22: e = new FallingTile(&g_level, static_cast<float>(pkt.x),
                                     static_cast<float>(pkt.y), static_cast<float>(pkt.z),
                                     pkt.data, 0); break;
        default: break;
    }
    if (!e) return;

    if (pkt.type != 22) {  // FallingTile's ctor already placed it at block pos
        e->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + e->heightOffset),
                  static_cast<float>(pkt.z));
    }
    const float yaw = (static_cast<int>(pkt.yaw) * 360.0f) / 256.0f;
    const float pitch = (static_cast<int>(pkt.pitch) * 360.0f) / 256.0f;
    e->yRot = e->yRotO = yaw;
    e->xRot = e->xRotO = pitch;
    if (pkt.data != 0) {
        e->lerpMotion(static_cast<float>(pkt.vel_x) / 8000.0f,
                      static_cast<float>(pkt.vel_y) / 8000.0f,
                      static_cast<float>(pkt.vel_z) / 8000.0f);
    }
    g_level.addEntity(e);
    // addEntity may have consumed the entity instead of listing it
    // (drops::take merges ItemEntity drops under pool pressure and
    // deletes them). Only track entities that are actually live;
    // pointer-identity scan only, never dereference `e` here.
    for (::Entity* live : g_level.entities) {
        if (live == e) {
            remote_entities_[pkt.entity_id] = e;
            break;
        }
    }
}

void RemoteClient::handle_spawn_player(World* world, const proto47::SpawnPlayerPacket& pkt) {
    if (!world || !g_worldBuilt) return;
    if (pkt.entity_id == session_.entity_id()) return;
    auto it = remote_entities_.find(pkt.entity_id);
    if (it != remote_entities_.end() && it->second) {
        ::Entity* e = it->second;
        e->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + e->heightOffset), static_cast<float>(pkt.z));
        const float dyaw = (static_cast<int>(pkt.yaw) * 360.0f) / 256.0f;
        const float dpitch = (static_cast<int>(pkt.pitch) * 360.0f) / 256.0f;
        e->yRot = e->yRotO = dyaw;
        e->xRot = e->xRotO = dpitch;
        return;
    }
    Player* p = new Player(&g_level);
    p->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + p->heightOffset), static_cast<float>(pkt.z));
    const float yaw = (static_cast<int>(pkt.yaw) * 360.0f) / 256.0f;
    const float pitch = (static_cast<int>(pkt.pitch) * 360.0f) / 256.0f;
    p->yRot = yaw; p->yRotO = yaw; p->xRot = pitch; p->xRotO = pitch;
    g_level.addEntity(p);
    remote_entities_[pkt.entity_id] = p;
}

void RemoteClient::handle_animation(const proto47::AnimationPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second || !it->second->isMob()) return;
    ::Mob* m = static_cast<::Mob*>(it->second);
    if (pkt.animation == 0) { // swing arm
        m->swinging = true;
        m->swingTime = -1;
    }
}

void RemoteClient::handle_entity_equipment(const proto47::EntityEquipmentPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second || !it->second->isMob()) return;
    ::Mob* m = static_cast<::Mob*>(it->second);
    if (pkt.slot < 0 || pkt.slot > 4) return;
    if (pkt.item.block_id < 0 || pkt.item.count == 0) {
        ItemInstance empty;
        m->setGear(static_cast<int>(pkt.slot), empty);
        return;
    }
    ItemInstance item(static_cast<short>(pkt.item.block_id), static_cast<short>(pkt.item.count), static_cast<short>(pkt.item.damage));
    m->setGear(static_cast<int>(pkt.slot), item);
}

void RemoteClient::handle_spawn_mob(World* world, const proto47::SpawnMobPacket& pkt) {
    if (!world || !g_worldBuilt) return;
    if (auto dup = remote_entities_.find(pkt.entity_id);
        dup != remote_entities_.end() && dup->second) {
        ::Entity* e = dup->second;  // re-spawn of a known id: refresh pose
        e->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + e->heightOffset), static_cast<float>(pkt.z));
        const float dyaw = (static_cast<int>(pkt.yaw) * 360.0f) / 256.0f;
        const float dpitch = (static_cast<int>(pkt.pitch) * 360.0f) / 256.0f;
        e->yRot = e->yRotO = dyaw;
        e->xRot = e->xRotO = dpitch;
        return;
    }

    ::Mob* m = nullptr;
    switch (pkt.type) {
        case 53: m = new Zombie(&g_level); break;  // Giant: zombie-class fallback
        case 50: m = new Creeper(&g_level); break;
        case 51: m = new Skeleton(&g_level); break;
        case 52: m = new Spider(&g_level); break;
        case 54: m = new Zombie(&g_level); break;
        case 55: m = new Slime(&g_level); break;
        case 56: m = new Ghast(&g_level); break;
        case 57: m = new PigZombie(&g_level); break;
        case 58: m = new Enderman(&g_level); break;
        case 59: m = new Spider(&g_level); break; // Cave spider fallback
        case 60: m = new Silverfish(&g_level); break;
        case 61: m = new Blaze(&g_level); break;
        case 62: m = new LavaSlime(&g_level); break;
        case 66: m = new Witch(&g_level); break;
        case 90: m = new Pig(&g_level); break;
        case 91: m = new Sheep(&g_level); break;
        case 92: m = new Cow(&g_level); break;
        case 93: m = new Chicken(&g_level); break;
        case 94: m = new Squid(&g_level); break;
        case 95: m = new Wolf(&g_level); break;
        case 96: m = new MushroomCow(&g_level); break;
        case 97: m = new SnowMan(&g_level); break;
        case 98: m = new Ozelot(&g_level); break;
        case 99: m = new VillagerGolem(&g_level); break;
        case 120: m = new Villager(&g_level); break;
        default: break;
    }
    if (!m) return;

    m->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + m->heightOffset), static_cast<float>(pkt.z));
    const float yaw = (static_cast<int>(pkt.yaw) * 360.0f) / 256.0f;
    const float pitch = (static_cast<int>(pkt.pitch) * 360.0f) / 256.0f;
    m->yRot = yaw; m->yRotO = yaw; m->xRot = pitch; m->xRotO = pitch;
    m->yHeadRot = (static_cast<int>(pkt.head_pitch) * 360.0f) / 256.0f;
    g_level.addEntity(m);
    remote_entities_[pkt.entity_id] = m;
}

static float protoYawToDeg(std::int8_t yaw) { return (static_cast<int>(yaw) * 360.0f) / 256.0f; }
static float protoPitchToDeg(std::int8_t pitch) { return (static_cast<int>(pitch) * 360.0f) / 256.0f; }

void RemoteClient::handle_entity_velocity(const proto47::EntityVelocityPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    e->lerpMotion(static_cast<float>(pkt.vel_x) / 8000.0f,
                  static_cast<float>(pkt.vel_y) / 8000.0f,
                  static_cast<float>(pkt.vel_z) / 8000.0f);
}

void RemoteClient::handle_entity_teleport(const proto47::EntityTeleportPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    e->setPos(static_cast<float>(pkt.x), static_cast<float>(pkt.y + e->heightOffset), static_cast<float>(pkt.z));
    e->yRot = protoYawToDeg(pkt.yaw); e->xRot = protoPitchToDeg(pkt.pitch);
    e->onGround = pkt.on_ground;
}

void RemoteClient::handle_entity_rel_move(const proto47::EntityRelMovePacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    const double dx = static_cast<double>(pkt.dx) / 32.0;
    const double dy = static_cast<double>(pkt.dy) / 32.0;
    const double dz = static_cast<double>(pkt.dz) / 32.0;
    e->setPos(e->x + static_cast<float>(dx), e->y + static_cast<float>(dy), e->z + static_cast<float>(dz));
    e->onGround = pkt.on_ground;
}

void RemoteClient::handle_entity_look(const proto47::EntityLookPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    e->yRot = protoYawToDeg(pkt.yaw); e->xRot = protoPitchToDeg(pkt.pitch);
    e->onGround = pkt.on_ground;
}

void RemoteClient::handle_entity_look_rel_move(const proto47::EntityLookRelMovePacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    const double dx = static_cast<double>(pkt.dx) / 32.0;
    const double dy = static_cast<double>(pkt.dy) / 32.0;
    const double dz = static_cast<double>(pkt.dz) / 32.0;
    e->setPos(e->x + static_cast<float>(dx), e->y + static_cast<float>(dy), e->z + static_cast<float>(dz));
    e->yRot = protoYawToDeg(pkt.yaw); e->xRot = protoPitchToDeg(pkt.pitch);
    e->onGround = pkt.on_ground;
}

void RemoteClient::handle_entity_head_look(const proto47::EntityHeadLookPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    if (!e->isMob()) return;
    // Head look turns the head only, not the body (yHeadRot is a Mob field).
    static_cast<::Mob*>(e)->yHeadRot = protoYawToDeg(pkt.yaw);
}

void RemoteClient::handle_entity_metadata(const proto47::EntityMetadataPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    // The entity may have been deleted by the engine since it was mapped
    // (drops::take on a just-spawned ItemEntity happens inside
    // addEntity, before this packet is processed). Identity-check
    // against the live list before dereferencing.
    bool alive = false;
    for (::Entity* live : g_level.entities) {
        if (live == e) { alive = true; break; }
    }
    if (!alive) {
        remote_entities_.erase(it);
        return;
    }

    const int typeId = e->getEntityTypeId();
    for (const proto47::MetadataEntry& entry : pkt.entries) {
        // Index 0 is the shared Entity flags byte (1.8): bit0 burning,
        // bit1 crouched, bit3 sprinting. Invisibility is a potion effect,
        // not a flag, so it is intentionally not mapped here.
        if (entry.index == 0 && entry.type == 0) {
            const int flags = entry.int_value & 0xFF;
            e->onFire = (flags & 0x01) ? 10000 : 0;
            e->sneaking = (flags & 0x02) != 0;
            continue;
        }
        // 1.8 DataWatcher layout: ItemEntity stack at index 10 (Slot),
        // XPOrb value at index 7 (int).
        if (typeId == EntityTypes::IdItemEntity &&
            entry.index == 10 && entry.type == 5) {
            static_cast<ItemEntity*>(e)->item = remoteSlotToItem(entry.slot_value);
        } else if (typeId == EntityTypes::IdExperienceOrb &&
                   entry.index == 7 && entry.type == 2) {
            static_cast<ExperienceOrb*>(e)->setValue(entry.int_value);
        }
    }
}

void RemoteClient::handle_entity_status(const proto47::EntityStatusPacket& pkt) {
    auto it = remote_entities_.find(pkt.entity_id);
    if (it == remote_entities_.end() || !it->second) return;
    ::Entity* e = it->second;
    // remote_entities_ also holds projectiles/objects now; the Mob-only
    // fields below are only valid for Player/Mob entries.
    if (!e->isMob()) return;
    ::Mob* m = static_cast<::Mob*>(e);
    if (pkt.status == 2) { // hurt
        m->hurtTime = 10;
        m->hurtDuration = 10;
    } else if (pkt.status == 3) { // dead
        m->hurtTime = 10;
        m->deathTime = 1;
    }
}

void RemoteClient::handle_player_list_item(const proto47::PlayerListItemPacket& pkt) {
    if (pkt.action == 0) { // add
        for (std::size_t i = 0; i < pkt.entries.size(); ++i) {
            if (!pkt.entries[i].name.empty())
                remote_player_names_[pkt.entries[i].uuid] = pkt.entries[i].name;
        }
    } else if (pkt.action == 4) { // remove
        for (std::size_t i = 0; i < pkt.entries.size(); ++i)
            remote_player_names_.erase(pkt.entries[i].uuid);
    }
}

void RemoteClient::handle_destroy_entities(const proto47::DestroyEntitiesPacket& pkt) {
    for (std::size_t i = 0; i < pkt.entity_ids.size(); ++i) {
        auto it = remote_entities_.find(pkt.entity_ids[i]);
        if (it == remote_entities_.end()) continue;
        ::Entity* e = it->second;
        if (e) {
            // removeEntityNow() deletes the entity itself.
            if (g_worldBuilt) g_level.removeEntityNow(e);
            else delete e;
        }
        remote_entities_.erase(it);
    }
}

void RemoteClient::disconnect() {
    if (started_) session_.close();
    started_ = false;
    suppress_stream_ = false;
    stats_.connected = false;
    stats_.joined = false;
}

bool remote_client_suppresses_stream() {
    return RemoteClient::instance().suppress_local_stream();
}

bool remote_client_parse_target(const char* text, char* host_out, int host_cap,
                                int* port_out) {
    if (host_out == nullptr || host_cap <= 0) return false;
    host_out[0] = '\0';
    if (port_out != nullptr) *port_out = 25565;

    g_pending_master_code.clear();
    g_pending_master_password.clear();

    std::string host;
    std::uint16_t port = 25565;

    // "CODE[:PASS]@host:port" arms the master relay; anything else keeps the
    // legacy host:port parsing. A malformed '@' target is rejected.
    master::RoomTarget mt;
    const master::TargetKind kind = master::classify_target(text, &mt);
    if (kind == master::TargetKind::Invalid) return false;
    if (kind == master::TargetKind::Master) {
        g_pending_master_code = mt.code;
        g_pending_master_password = mt.password;
        parse_connect_env(mt.hostport.c_str(), &host, &port);
    } else {
        parse_connect_env(text, &host, &port);
    }
    if (host.empty()) return false;
    // Never silently truncate: a cut host could connect to a different
    // server than the user typed. Report it as malformed instead.
    if (host.size() >= static_cast<std::size_t>(host_cap)) return false;

    std::strncpy(host_out, host.c_str(), static_cast<std::size_t>(host_cap - 1));
    host_out[host_cap - 1] = '\0';
    if (port_out != nullptr) *port_out = static_cast<int>(port);
    return true;
}

void remote_client_arm_target(const char* host, int port) {
    RemoteClientConfig cfg;
    cfg.host = (host != nullptr && host[0] != '\0') ? host : "127.0.0.1";
    cfg.port = (port > 0 && port < 65536) ? static_cast<std::uint16_t>(port) : 25565;
    if (!g_pending_master_code.empty()) {
        cfg.master_relay = true;
        cfg.master_code = g_pending_master_code;
        cfg.master_password = g_pending_master_password;
        g_pending_master_code.clear();
        g_pending_master_password.clear();
    }
    if (const char* user = std::getenv("OCH_NET_USER"))
        if (*user) cfg.username = user;
    RemoteClient::instance().configure(cfg);
}

void remote_client_clear_pending_room() {
    g_pending_master_code.clear();
    g_pending_master_password.clear();
}

void remote_client_request_enter() {
    RemoteClient::instance().request_enter();
}

bool remote_client_take_enter_request() {
    return RemoteClient::instance().take_enter_request();
}

void remote_client_cancel_enter() {
    RemoteClient::instance().shutdown();
}

void remote_client_world_released() {
    RemoteClient::instance().shutdown();
}

}  // namespace och::net
