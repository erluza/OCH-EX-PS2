#include "net/proto47_session.h"

#include <zlib.h>

#include <cstring>
#include <utility>

namespace och::net::proto47 {

namespace {

// zlib (RFC1950) compression used by Protocol 47 once S03 Set Compression
// has been received. Uses the streaming API instead of the one-shot
// compress2/uncompress helpers: nxdk's zlib is built Z_SOLO without
// compress.c, so compress2/compressBound/uncompress do not exist on Xbox.
// Returns false on corruption / budget violation.
bool zlib_inflate(const std::uint8_t* src, std::size_t src_len,
                  std::size_t expected_len, std::vector<std::uint8_t>& out) {
    if (expected_len == 0U) {
        out.clear();
        return true;
    }
    out.resize(expected_len);
    z_stream strm{};
    strm.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(src));
    strm.avail_in = static_cast<uInt>(src_len);
    strm.next_out = out.data();
    strm.avail_out = static_cast<uInt>(expected_len);
    if (::inflateInit(&strm) != Z_OK) {
        out.clear();
        return false;
    }
    const int z = ::inflate(&strm, Z_FINISH);
    const unsigned long total = strm.total_out;
    ::inflateEnd(&strm);
    if (z != Z_STREAM_END && z != Z_OK) {
        out.clear();
        return false;
    }
    out.resize(static_cast<std::size_t>(total));
    return true;
}

bool zlib_deflate(const std::uint8_t* src, std::size_t src_len,
                  std::vector<std::uint8_t>& out) {
    z_stream strm{};
    if (::deflateInit(&strm, Z_DEFAULT_COMPRESSION) != Z_OK) {
        out.clear();
        return false;
    }
    const uLong bound = ::deflateBound(&strm, static_cast<uLong>(src_len));
    out.resize(static_cast<std::size_t>(bound));
    strm.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(src));
    strm.avail_in = static_cast<uInt>(src_len);
    strm.next_out = out.data();
    strm.avail_out = static_cast<uInt>(bound);
    const int z = ::deflate(&strm, Z_FINISH);
    const unsigned long total = strm.total_out;
    ::deflateEnd(&strm);
    if (z != Z_STREAM_END) {
        out.clear();
        return false;
    }
    out.resize(static_cast<std::size_t>(total));
    return true;
}

}  // namespace

Proto47Session::Proto47Session() = default;

Proto47Session::Proto47Session(std::unique_ptr<ITransport> transport)
    : transport_(std::move(transport)) {}

Proto47Session::~Proto47Session() {
    if (transport_) transport_->disconnect();
}

void Proto47Session::set_transport(std::unique_ptr<ITransport> transport) {
    if (state_ != ConnState::closed) return;  // cannot swap mid-session
    transport_ = std::move(transport);
}

void Proto47Session::reset_protocol_state() noexcept {
    state_ = ConnState::closed;
    compression_threshold_ = -1;
    entity_id_ = 0;
    unknown_count_ = 0;
    last_error_.clear();
    rx_.clear();
    rx_head_ = 0;
    events_.clear();
    event_head_ = 0;
}

SessionStatus Proto47Session::fail(SessionStatus status, std::string message) {
    last_error_ = std::move(message);
    state_ = ConnState::closed;
    if (transport_) transport_->disconnect();
    return status;
}

bool Proto47Session::is_connected() const noexcept {
    return state_ != ConnState::closed && transport_ && transport_->is_connected();
}

void Proto47Session::close() noexcept {
    if (transport_) transport_->disconnect();
    reset_protocol_state();
}

void Proto47Session::push_event(SessionEvent event) {
    if (event_head_ == events_.size()) {
        events_.clear();
        event_head_ = 0;
    }
    events_.push_back(std::move(event));
}

bool Proto47Session::pop_event(SessionEvent& out) noexcept {
    if (event_head_ >= events_.size()) return false;
    out = std::move(events_[event_head_++]);
    if (event_head_ == events_.size()) {
        events_.clear();
        event_head_ = 0;
    }
    return true;
}

SessionStatus Proto47Session::connect(const SessionConfig& config) {
    config_ = config;
    if (!transport_) transport_ = create_default_transport();
    if (!transport_) return SessionStatus::no_transport;

    reset_protocol_state();

    const NetStatus connected = transport_->connect(config_.host, config_.port);
    if (connected != NetStatus::ok) {
        return fail(SessionStatus::connect_failed, "transport connect failed");
    }

    state_ = ConnState::handshaking;

    HandshakePacket handshake{};
    handshake.protocol_version = k_protocol_version;
    handshake.server_address = config_.host;
    handshake.server_port = config_.port;
    handshake.next_state = ConnState::login;
    SessionStatus st = send_framed(encode_handshake(handshake));
    if (st != SessionStatus::ok) return st;

    state_ = ConnState::login;
    st = send_framed(encode_login_start(config_.username));
    if (st != SessionStatus::ok) return st;

    return SessionStatus::ok;
}

SessionStatus Proto47Session::send_framed(const std::vector<std::uint8_t>& framed) {
    if (framed.empty()) return SessionStatus::protocol_error;
    const FramePeekResult peek = peek_packet_frame(framed.data(), framed.size());
    if (peek.error != WireError::ok || !peek.complete) {
        return SessionStatus::protocol_error;
    }
    return send_body(framed.data() + peek.header_bytes, peek.body_bytes);
}

SessionStatus Proto47Session::send_body(const std::uint8_t* body,
                                        std::size_t body_len) {
    if (!transport_ || !transport_->is_connected() || state_ == ConnState::closed) {
        return SessionStatus::not_connected;
    }
    if (body == nullptr || body_len == 0U) return SessionStatus::protocol_error;

    std::vector<std::uint8_t> frame;

    if (compression_threshold_ < 0) {
        // Compression not negotiated yet: plain length-prefixed body.
        ByteWriter writer(body_len + k_max_varint_bytes);
        writer.write_varint(static_cast<std::int32_t>(body_len));
        writer.write_bytes(body, body_len);
        frame = writer.buffer();
    } else if (body_len < static_cast<std::size_t>(compression_threshold_)) {
        // Under threshold: data length 0 means the body follows uncompressed.
        ByteWriter writer(body_len + 2U * k_max_varint_bytes);
        writer.write_varint(static_cast<std::int32_t>(body_len + 1U));
        writer.write_varint(0);
        writer.write_bytes(body, body_len);
        frame = writer.buffer();
    } else {
        std::vector<std::uint8_t> compressed;
        if (!zlib_deflate(body, body_len, compressed)) {
            return SessionStatus::compression_error;
        }
        ByteWriter inner(body_len + compressed.size() + k_max_varint_bytes);
        inner.write_varint(static_cast<std::int32_t>(body_len));
        inner.write_bytes(compressed.data(), compressed.size());

        ByteWriter writer(inner.size() + k_max_varint_bytes);
        writer.write_varint(static_cast<std::int32_t>(inner.size()));
        writer.write_bytes(inner.data(), inner.size());
        frame = writer.buffer();
    }

    const NetStatus sent = transport_->send_all(frame.data(), frame.size());
    if (sent != NetStatus::ok) {
        return fail(SessionStatus::send_failed, "transport send failed");
    }
    return SessionStatus::ok;
}

SessionStatus Proto47Session::send_keep_alive(std::int32_t keep_alive_id) {
    return send_framed(encode_keep_alive(keep_alive_id));
}

SessionStatus Proto47Session::send_chat(std::string_view message) {
    return send_framed(encode_chat(message));
}

SessionStatus Proto47Session::send_player_position(const PlayerPosLookPacket& packet) {
    return send_framed(encode_player_pos_look(packet));
}

SessionStatus Proto47Session::send_client_settings(const ClientSettingsPacket& packet) {
    return send_framed(encode_client_settings(packet));
}

SessionStatus Proto47Session::send_client_status(const ClientStatusPacket& packet) {
    return send_framed(encode_client_status(packet));
}

SessionStatus Proto47Session::send_player_digging(const PlayerDiggingPacket& packet) {
    return send_framed(encode_player_digging(packet));
}

SessionStatus Proto47Session::send_block_placement(const BlockPlacementPacket& packet) {
    return send_framed(encode_block_placement(packet));
}

SessionStatus Proto47Session::poll() {
    if (!transport_) return SessionStatus::no_transport;
    if (state_ == ConnState::closed) return SessionStatus::not_connected;

    // 1) Non-blocking read drain.
    std::uint8_t recv_buf[16384];
    for (;;) {
        const RecvResult rr = transport_->recv_some(recv_buf, sizeof(recv_buf));
        if (rr.status == NetStatus::would_block) break;
        if (rr.status == NetStatus::ok) {
            if (rr.bytes == 0U) break;
            rx_.insert(rx_.end(), recv_buf, recv_buf + rr.bytes);
            continue;
        }
        if (rr.status == NetStatus::disconnected) {
            SessionEvent ev;
            ev.kind = SessionEventKind::disconnected;
            ev.text = "connection closed by peer";
            push_event(std::move(ev));
            return fail(SessionStatus::closed, "peer disconnected");
        }
        return fail(SessionStatus::recv_failed, "transport recv failed");
    }

    // 2) Reassemble and dispatch every complete frame.
    for (;;) {
        const std::uint8_t* stream = rx_.data() + rx_head_;
        const std::size_t available = rx_.size() - rx_head_;
        const FramePeekResult peek = peek_packet_frame(stream, available);

        if (peek.error != WireError::ok) {
            return fail(SessionStatus::protocol_error, "bad frame length varint");
        }
        if (peek.body_bytes > config_.max_frame_bytes) {
            return fail(SessionStatus::frame_too_large, "frame exceeds max_frame_bytes");
        }
        if (!peek.complete) break;  // wait for the rest on the next poll()

        const std::size_t frame_total = peek.header_bytes + peek.body_bytes;
        const SessionStatus st = handle_frame(stream + peek.header_bytes, peek.body_bytes);
        rx_head_ += frame_total;

        if (st != SessionStatus::ok) {
            // handle_frame already closed the transport for terminal cases;
            // make sure the protocol state is marked closed either way.
            if (state_ != ConnState::closed) (void)fail(st, last_error_);
            return st;
        }
    }

    // 3) Reclaim the consumed prefix so rx_ does not grow without bound.
    if (rx_head_ > 0U) {
        if (rx_head_ == rx_.size()) {
            rx_.clear();
            rx_head_ = 0;
        } else if (rx_head_ > 32768U) {
            rx_.erase(rx_.begin(), rx_.begin() + static_cast<std::ptrdiff_t>(rx_head_));
            rx_head_ = 0;
        }
    }

    return SessionStatus::ok;
}

SessionStatus Proto47Session::handle_frame(const std::uint8_t* frame,
                                           std::size_t frame_len) {
    const std::uint8_t* body = frame;
    std::size_t body_len = frame_len;
    std::vector<std::uint8_t> inflated;

    // Compression is active only AFTER the S03 frame that negotiates it, so
    // the S03 frame itself always arrives uncompressed.
    if (compression_threshold_ >= 0) {
        ByteReader zr(frame, frame_len);
        const auto data_len_res = zr.read_varint();
        if (!data_len_res.ok() || data_len_res.value < 0) {
            last_error_ = "bad compression data length";
            return SessionStatus::compression_error;
        }
        const std::size_t data_len = static_cast<std::size_t>(data_len_res.value);
        if (data_len == 0U) {
            body = frame + zr.position();
            body_len = frame_len - zr.position();
        } else {
            if (data_len > config_.max_frame_bytes) {
                last_error_ = "decompressed frame too large";
                return SessionStatus::frame_too_large;
            }
            if (!zlib_inflate(frame + zr.position(), frame_len - zr.position(),
                              data_len, inflated)) {
                last_error_ = "zlib inflate failed";
                return SessionStatus::compression_error;
            }
            body = inflated.data();
            body_len = inflated.size();
        }
    }

    ByteReader reader(body, body_len);
    const auto id_res = reader.read_varint();
    if (!id_res.ok()) {
        last_error_ = "frame missing packet id";
        return SessionStatus::protocol_error;
    }
    const std::int32_t packet_id = id_res.value;

    if (state_ == ConnState::login) return dispatch_login(packet_id, reader);
    if (state_ == ConnState::play) return dispatch_play(packet_id, reader);

    last_error_ = "packet in unexpected connection state";
    return SessionStatus::protocol_error;
}

SessionStatus Proto47Session::dispatch_login(std::int32_t packet_id,
                                             ByteReader& reader) {
    switch (packet_id) {
        case 0x00: {  // Login Disconnect
            const auto reason = reader.read_string();
            SessionEvent ev;
            ev.kind = SessionEventKind::disconnected;
            ev.text = reason.ok() ? reason.value : std::string{"login disconnected"};
            push_event(std::move(ev));
            state_ = ConnState::closed;
            if (transport_) transport_->disconnect();
            return SessionStatus::closed;
        }
        case 0x02: {  // Login Success (1.8: UUID string + username)
            const auto success = decode_login_success(reader);
            if (!success.ok()) {
                last_error_ = "bad login success";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::login_success;
            ev.login = success.value;
            ev.text = success.value.username;
            push_event(std::move(ev));
            state_ = ConnState::play;  // no Login Acknowledged in Protocol 47
            return SessionStatus::ok;
        }
        case 0x03: {  // Set Compression
            const auto threshold = decode_set_compression(reader);
            if (!threshold.ok()) {
                last_error_ = "bad set compression";
                return SessionStatus::protocol_error;
            }
            compression_threshold_ = threshold.value;
            SessionEvent ev;
            ev.kind = SessionEventKind::set_compression;
            ev.value = threshold.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x01:  // Encryption Request: online-mode only, out of V1 scope
        default:
            last_error_ = "unsupported login packet (encryption/online-mode?)";
            return SessionStatus::protocol_error;
    }
}

SessionStatus Proto47Session::dispatch_play(std::int32_t packet_id,
                                            ByteReader& reader) {
    switch (packet_id) {
        case 0x00: {  // Keep Alive (VarInt id in Protocol 47)
            const auto keep = decode_keep_alive(reader);
            if (!keep.ok()) {
                last_error_ = "bad keep alive";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::keep_alive;
            ev.value = keep.value;
            push_event(std::move(ev));
            if (config_.auto_keep_alive) {
                const SessionStatus st = send_keep_alive(keep.value);
                if (st != SessionStatus::ok) return st;
            }
            return SessionStatus::ok;
        }
        case 0x01: {  // Join Game
            const auto join = decode_join_game(reader);
            if (!join.ok()) {
                last_error_ = "bad join game";
                return SessionStatus::protocol_error;
            }
            entity_id_ = join.value.entity_id;
            SessionEvent ev;
            ev.kind = SessionEventKind::join_game;
            ev.join = join.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x02: {  // Chat Message (JSON + position byte; trailing ignored)
            const auto chat = decode_chat(reader);
            if (!chat.ok()) {
                last_error_ = "bad chat";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::chat;
            ev.text = chat_json_to_plain(chat.value);
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x06: {  // Update Health
            const auto health = decode_update_health(reader);
            if (!health.ok()) {
                last_error_ = "bad update health";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::update_health;
            ev.health = health.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x07: {  // Respawn
            const auto respawn = decode_respawn(reader);
            if (!respawn.ok()) {
                last_error_ = "bad respawn";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::respawn;
            ev.respawn = respawn.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x05: {  // Spawn Position
            const auto pos = decode_spawn_position(reader);
            if (!pos.ok()) {
                last_error_ = "bad spawn position";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::spawn_position;
            ev.blockPos = pos.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x08: {  // Player Position & Look (server-bound force position)
            const auto pos = decode_clientbound_pos_look(reader);
            if (!pos.ok()) {
                last_error_ = "bad player position/look";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::player_pos_look;
            ev.posLook = pos.value;
            push_event(std::move(ev));
            if (config_.auto_echo_position) {
                PlayerPosLookPacket echo = pos.value;
                echo.on_ground = true;
                if (send_player_position(echo) != SessionStatus::ok) {
                    return SessionStatus::send_failed;
                }
            }
            return SessionStatus::ok;
        }
        case 0x22: { // Multi Block Change
            const auto mb = decode_multi_block_change(reader);
            if (!mb.ok()) { last_error_ = "bad multi block change"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::multi_block_change; ev.multiBlock = std::move(mb.value); push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x23: {  // Block Change
            const auto block = decode_block_change(reader);
            if (!block.ok()) {
                last_error_ = "bad block change";
                return SessionStatus::protocol_error;
            }
            SessionEvent ev;
            ev.kind = SessionEventKind::block_change;
            ev.block = block.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x03: {  // Time Update
            const auto t = decode_time_update(reader);
            if (!t.ok()) { last_error_ = "bad time update"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::time_update; ev.time = t.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x04: { // Entity Equipment
            const auto eq = decode_entity_equipment(reader);
            if (!eq.ok()) { last_error_ = "bad entity equipment"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_equipment; ev.entityEquipment = eq.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x0B: { // Animation
            const auto a = decode_animation(reader);
            if (!a.ok()) { last_error_ = "bad animation"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::animation; ev.animation = a.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x0D: { // Collect Item
            const auto c = decode_collect_item(reader);
            if (!c.ok()) { last_error_ = "bad collect item"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::collect_item; ev.collectItem = c.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x1A: { // Entity Status
            const auto s = decode_entity_status(reader);
            if (!s.ok()) { last_error_ = "bad entity status"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_status; ev.entityStatus = s.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x09: {  // Held Item Change
            const auto h = decode_held_item_change(reader);
            if (!h.ok()) { last_error_ = "bad held item change"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::held_item_change; ev.held = h.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x1F: {  // Set Experience
            const auto xp = decode_set_experience(reader);
            if (!xp.ok()) { last_error_ = "bad set experience"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::set_experience; ev.xp = xp.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x2F: {  // Set Slot
            const auto s = decode_set_slot(reader);
            if (!s.ok()) { last_error_ = "bad set slot"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::set_slot; ev.slot = s.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x30: {  // Window Items
            const auto w = decode_window_items(reader);
            if (!w.ok()) { last_error_ = "bad window items"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::window_items; ev.windowItems = std::move(w.value); push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x31: {  // Window Property
            const auto wp = decode_window_property(reader);
            if (!wp.ok()) { last_error_ = "bad window property"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::window_property; ev.windowProperty = wp.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x2D: { // Open Window
            const auto w = decode_open_window(reader);
            if (!w.ok()) { last_error_ = "bad open window"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::open_window; ev.openWindow = w.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x2E: { // Close Window
            const auto w = decode_close_window(reader);
            if (!w.ok()) { last_error_ = "bad close window"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::close_window; ev.closeWindow = w.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x32: {  // Confirm Transaction (server -> client). The owner
                      // applies the 1.8 rejection policy (C0F accepted=true);
                      // the session only decodes/queues the verdict.
            const auto c = decode_confirm_transaction(reader);
            if (!c.ok()) { last_error_ = "bad confirm transaction"; return SessionStatus::protocol_error; }
            SessionEvent ev;
            ev.kind = SessionEventKind::confirm_transaction;
            ev.confirmTransaction = c.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x3F: { // Plugin Message (Custom Payload)
            const auto p = decode_custom_payload(reader);
            if (!p.ok()) { last_error_ = "bad custom payload"; return SessionStatus::protocol_error; }
            SessionEvent ev;
            ev.kind = SessionEventKind::custom_payload;
            ev.customPayload = p.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x2B: { // Change Game State
            const auto g = decode_change_game_state(reader);
            if (!g.ok()) { last_error_ = "bad change game state"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::change_game_state; ev.gameState = g.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x38: { // Player List Item
            const auto p = decode_player_list_item(reader);
            if (!p.ok()) { last_error_ = "bad player list item"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::player_list_item; ev.playerList = std::move(p.value); push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x39: {  // Player Abilities
            const auto a = decode_player_abilities(reader);
            if (!a.ok()) { last_error_ = "bad player abilities"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::player_abilities; ev.abilities = a.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x0C: { // Spawn Player
            const auto p = decode_spawn_player(reader);
            if (!p.ok()) { last_error_ = "bad spawn player"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::spawn_player; ev.spawnPlayer = p.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x0E: { // Spawn Object
            const auto o = decode_spawn_object(reader);
            if (!o.ok()) { last_error_ = "bad spawn object"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::spawn_object; ev.spawnObject = o.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x0F: { // Spawn Mob
            const auto m = decode_spawn_mob(reader);
            if (!m.ok()) { last_error_ = "bad spawn mob"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::spawn_mob; ev.spawnMob = m.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x12: { // Entity Velocity
            const auto v = decode_entity_velocity(reader);
            if (!v.ok()) { last_error_ = "bad entity velocity"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_velocity; ev.entityVelocity = v.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x13: { // Destroy Entities
            const auto d = decode_destroy_entities(reader);
            if (!d.ok()) { last_error_ = "bad destroy entities"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::destroy_entities; ev.destroyEntities = std::move(d.value); push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x14: { // Entity (onGround only). Reuses the rel-move payload
                     // with zero deltas; only entity_id/on_ground are set.
            const auto id = reader.read_varint(); if (!id.ok()) { last_error_ = "bad entity"; return SessionStatus::protocol_error; }
            const auto og = reader.read_bool(); if (!og.ok()) { last_error_ = "bad entity"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_on_ground;
            ev.entityRelMove.entity_id = id.value;
            ev.entityRelMove.on_ground = og.value;
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x15: { // Entity Relative Move
            const auto m = decode_entity_rel_move(reader);
            if (!m.ok()) { last_error_ = "bad entity rel move"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_rel_move; ev.entityRelMove = m.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x16: { // Entity Look
            const auto m = decode_entity_look(reader);
            if (!m.ok()) { last_error_ = "bad entity look"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_look; ev.entityLook = m.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x17: { // Entity Look and Relative Move
            const auto m = decode_entity_look_rel_move(reader);
            if (!m.ok()) { last_error_ = "bad entity look rel move"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_look_rel_move; ev.entityLookRelMove = m.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x18: { // Entity Teleport
            const auto t = decode_entity_teleport(reader);
            if (!t.ok()) { last_error_ = "bad entity teleport"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_teleport; ev.entityTeleport = t.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x19: { // Entity Head Look
            const auto h = decode_entity_head_look(reader);
            if (!h.ok()) { last_error_ = "bad entity head look"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_head_look; ev.entityHeadLook = h.value; push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x1C: { // Entity Metadata (stored for client-sync application)
            const auto md = decode_entity_metadata(reader);
            if (!md.ok()) { last_error_ = "bad entity metadata"; return SessionStatus::protocol_error; }
            SessionEvent ev; ev.kind = SessionEventKind::entity_metadata; ev.entityMetadata = std::move(md.value); push_event(std::move(ev));
            return SessionStatus::ok;
        }
        case 0x40: {  // Disconnect (play)
            const auto reason = decode_chat(reader);
            SessionEvent ev;
            ev.kind = SessionEventKind::disconnected;
            ev.text = reason.ok() ? chat_json_to_plain(reason.value) : std::string("Disconnected");
            push_event(std::move(ev));
            last_error_ = ev.text;
            state_ = ConnState::closed;
            return SessionStatus::closed;
        }
        case 0x21:  // Map Chunk
        case 0x26: {  // Map Chunk Bulk
            // The session stays world-independent: hand the raw payload to the
            // client-sync layer (chunk_data decoder + chunk_writer).
            SessionEvent ev;
            ev.kind = SessionEventKind::chunk_data;
            ev.value = packet_id;
            ev.raw.resize(reader.remaining());
            if (reader.read_bytes(ev.raw.data(), ev.raw.size()) != WireError::ok) {
                last_error_ = "bad chunk payload";
                return SessionStatus::protocol_error;
            }
            push_event(std::move(ev));
            return SessionStatus::ok;
        }
        default:
            // Packets not yet decoded by the client-sync layer are safely
            // skipped: the frame is already fully buffered. The counter is
            // exposed via unknown_packet_count() for diagnostics.
            ++unknown_count_;
            return SessionStatus::ok;
    }
}

}  // namespace och::net::proto47
