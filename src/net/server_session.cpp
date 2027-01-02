#include "net/server_session.h"

#include <array>
#include <cstring>

#include "net/proto47_server.h"

namespace och::net::srv {

namespace {
constexpr std::size_t kMaxBuffered = 2u * 1024u * 1024u;
}  // namespace

ServerSession::ServerSession(std::unique_ptr<ITransport> transport)
    : transport_(std::move(transport)) {}

ServerSession::~ServerSession() { close(); }

void ServerSession::close() noexcept {
    open_ = false;
    state_ = ServerState::Closed;
    if (transport_) transport_->disconnect();
}

void ServerSession::mark_closed(std::vector<InEvent>& events) {
    open_ = false;
    state_ = ServerState::Closed;
    if (!disconnect_event_sent_) {
        disconnect_event_sent_ = true;
        InEvent e;
        e.kind = InEvent::Disconnected;
        events.push_back(std::move(e));
    }
}

NetStatus ServerSession::send_frame(const std::vector<std::uint8_t>& frame) {
    if (!open_ || !transport_) return NetStatus::disconnected;
    const NetStatus st = transport_->send_all(frame.data(), frame.size());
    if (st != NetStatus::ok) open_ = false;
    return st;
}

NetStatus ServerSession::send_status_response(const std::string& json) {
    return send_frame(frame_status_response(json));
}
NetStatus ServerSession::send_pong(std::int64_t id) {
    return send_frame(frame_pong(id));
}
NetStatus ServerSession::send_login_success(const std::string& uuid,
                                             const std::string& name) {
    const NetStatus st = send_frame(frame_login_success(uuid, name));
    // In Protocol 47 there is no Login-Acknowledged: both sides switch to
    // Play immediately after Login Success.
    if (st == NetStatus::ok) state_ = ServerState::Play;
    return st;
}
NetStatus ServerSession::send_login_disconnect(const std::string& reason_json) {
    const NetStatus st = send_frame(frame_login_disconnect(reason_json));
    close();
    return st;
}
NetStatus ServerSession::send_join_game(const proto47::JoinGamePacket& j) {
    return send_frame(frame_join_game(j));
}
NetStatus ServerSession::send_spawn_position(const BlockPos& pos) {
    return send_frame(frame_spawn_position(pos));
}
NetStatus ServerSession::send_position_look(const proto47::PlayerPosLookPacket& p,
                                            std::uint8_t flags) {
    return send_frame(frame_player_position_look(p, flags));
}
NetStatus ServerSession::send_keep_alive(std::int32_t id) {
    return send_frame(frame_keep_alive(id));
}
NetStatus ServerSession::send_chat(const std::string& json, std::uint8_t position) {
    return send_frame(frame_chat(json, position));
}
NetStatus ServerSession::send_health(const proto47::UpdateHealthPacket& h) {
    return send_frame(frame_update_health(h));
}
NetStatus ServerSession::send_player_info_add(const std::string& uuid,
                                              const std::string& name,
                                              std::int32_t gamemode,
                                              std::int32_t ping) {
    return send_frame(frame_player_info_add(uuid, name, gamemode, ping));
}

void ServerSession::pump(std::vector<InEvent>& events) {
    if (!transport_) { mark_closed(events); return; }

    bool peer_gone = false;
    std::array<std::uint8_t, 16384> buf{};
    while (open_) {
        const RecvResult rr = transport_->recv_some(buf.data(), buf.size());
        if (rr.bytes > 0) {
            rx_.append(reinterpret_cast<const char*>(buf.data()), rr.bytes);
            if (rx_.size() > kMaxBuffered) {
                mark_closed(events);
                return;
            }
            continue;
        }
        if (rr.status == NetStatus::would_block) break;
        // orderly EOF, io error or already disconnected.
        peer_gone = true;
        break;
    }

    // Extract every complete length-prefixed frame.
    while (open_ && !rx_.empty()) {
        const FramePeekResult peek =
            peek_packet_frame(reinterpret_cast<const std::uint8_t*>(rx_.data()),
                              rx_.size());
        if (peek.error != WireError::ok) {
            mark_closed(events);
            return;
        }
        if (!peek.complete) break;

        const std::size_t total = peek.header_bytes + peek.body_bytes;
        const std::size_t body_offset = peek.header_bytes;
        handle_frame(reinterpret_cast<const std::uint8_t*>(rx_.data()) + body_offset,
                     peek.body_bytes, events);
        rx_.erase(0, static_cast<std::size_t>(total));
    }

    if (peer_gone) mark_closed(events);
}

void ServerSession::handle_frame(const std::uint8_t* body, std::size_t len,
                                 std::vector<InEvent>& events) {
    ByteReader r(body, len);
    const auto idr = r.read_varint();
    if (!idr.ok()) return;  // malformed frame payload; ignore this frame
    const std::int32_t id = idr.value;

    InEvent e;

    switch (state_) {
        case ServerState::Handshaking: {
            if (id != static_cast<std::int32_t>(proto47::ServerboundId::handshake))
                return;
            const auto hs = decode_handshake(r);
            if (!hs.ok()) { mark_closed(events); return; }
            e.kind = InEvent::Handshake;
            e.handshake = hs.value;
            if (hs.value.next_state == proto47::ConnState::status)
                state_ = ServerState::Status;
            else if (hs.value.next_state == proto47::ConnState::login)
                state_ = ServerState::Login;
            else
                return;
            events.push_back(std::move(e));
            return;
        }

        case ServerState::Status: {
            if (id == static_cast<std::int32_t>(proto47::ServerboundId::status_request)) {
                e.kind = InEvent::StatusRequest;
                events.push_back(std::move(e));
            } else if (id == static_cast<std::int32_t>(proto47::ServerboundId::status_ping)) {
                const auto ping = r.read_i64();
                if (!ping.ok()) return;
                e.kind = InEvent::Ping;
                e.ping_id = ping.value;
                events.push_back(std::move(e));
            }
            return;
        }

        case ServerState::Login: {
            if (id != static_cast<std::int32_t>(proto47::ServerboundId::login_start))
                return;
            const auto name = r.read_string(16U);
            if (!name.ok()) { mark_closed(events); return; }
            e.kind = InEvent::LoginStart;
            e.text = name.value;
            events.push_back(std::move(e));
            return;
        }

        case ServerState::Play: {
            if (id == static_cast<std::int32_t>(proto47::ServerboundId::play_keep_alive)) {
                const auto k = r.read_varint();
                if (!k.ok()) return;
                e.kind = InEvent::KeepAlive;
                e.keepalive_id = k.value;
                events.push_back(std::move(e));
            } else if (id == static_cast<std::int32_t>(proto47::ServerboundId::play_chat)) {
                const auto c = r.read_string(100U);
                if (!c.ok()) return;
                e.kind = InEvent::Chat;
                e.text = c.value;
                events.push_back(std::move(e));
            } else if (id == static_cast<std::int32_t>(proto47::ServerboundId::play_pos_and_look)) {
                const auto x = r.read_f64();
                const auto y = r.read_f64();
                const auto z = r.read_f64();
                const auto yaw = r.read_f32();
                const auto pitch = r.read_f32();
                const auto ground = r.read_bool();
                if (!x.ok() || !y.ok() || !z.ok() || !yaw.ok() || !pitch.ok() || !ground.ok())
                    return;
                e.kind = InEvent::Movement;
                e.move.x = x.value;
                e.move.y = y.value;
                e.move.z = z.value;
                e.move.yaw = yaw.value;
                e.move.pitch = pitch.value;
                e.on_ground = ground.value;
                events.push_back(std::move(e));
            } else if (id == static_cast<std::int32_t>(proto47::ServerboundId::play_client_settings)) {
                const auto s = decode_client_settings(r);
                if (!s.ok()) return;
                e.kind = InEvent::ClientSettings;
                e.settings = s.value;
                events.push_back(std::move(e));
            } else if (id == static_cast<std::int32_t>(proto47::ServerboundId::play_client_status)) {
                const auto a = r.read_varint();
                if (!a.ok()) return;
                e.kind = InEvent::ClientStatus;
                e.client_status.action = a.value;
                events.push_back(std::move(e));
            }
            // Other play packets (dig/place/click/held/actions/plugin) are
            // safely ignored in H1: the frame is already isolated. H3/H4
            // decode them when the world/inventory layer lands.
            return;
        }

        case ServerState::Closed:
            return;
    }
}

}  // namespace och::net::srv
