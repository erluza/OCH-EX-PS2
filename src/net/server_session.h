#ifndef OCH_EX_NET_SERVER_SESSION_H
#define OCH_EX_NET_SERVER_SESSION_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "net/proto47.h"
#include "net/transport.h"

// Per-connection server-side Protocol-47 session. It owns the accepted
// transport, reassembles length-prefixed frames (no compression in H1; the
// host never sends Set Compression), decodes the packets the early login/play
// flow needs and exposes them as InEvents. The host game layer (H2+) owns
// world/player state and calls the frame_* senders.

namespace och::net::srv {

enum class ServerState : std::uint8_t {
    Handshaking = 0,
    Status = 1,
    Login = 2,
    Play = 3,
    Closed = 4,
};

struct InEvent {
    enum Kind : std::uint8_t {
        None = 0,
        Handshake,
        StatusRequest,
        Ping,
        LoginStart,
        KeepAlive,
        Chat,
        Movement,
        ClientSettings,
        ClientStatus,
        Disconnected,
    } kind = None;

    // Handshake
    proto47::HandshakePacket handshake{};

    // Login / chat text (player name or chat message).
    std::string text;

    // Status ping payload.
    std::int64_t ping_id = 0;

    // Play keep-alive id echoed by the client.
    std::int32_t keepalive_id = 0;

    proto47::ClientSettingsPacket settings{};
    proto47::ClientStatusPacket client_status{};

    // C06 movement. `move.y` follows the protocol convention used by the
    // client codecs; the host layer applies feet/eye conversion there.
    proto47::PlayerPosLookPacket move{};
    bool on_ground = false;
};

class ServerSession {
public:
    explicit ServerSession(std::unique_ptr<ITransport> transport);
    ~ServerSession();

    ServerSession(const ServerSession&) = delete;
    ServerSession& operator=(const ServerSession&) = delete;

    // Drains the socket and all complete frames. Non-blocking; call once per
    // server tick/frame. Events are appended to `events` (not cleared).
    void pump(std::vector<InEvent>& events);

    // Sends a complete framed packet (see proto47_server frame_* helpers).
    NetStatus send_frame(const std::vector<std::uint8_t>& frame);

    // High-level replies; they also advance session state where relevant.
    NetStatus send_status_response(const std::string& json);
    NetStatus send_pong(std::int64_t id);
    NetStatus send_login_success(const std::string& uuid, const std::string& name);
    NetStatus send_login_disconnect(const std::string& reason_json);
    NetStatus send_join_game(const proto47::JoinGamePacket& j);
    NetStatus send_spawn_position(const BlockPos& pos);
    NetStatus send_position_look(const proto47::PlayerPosLookPacket& p,
                                 std::uint8_t flags = 0);
    NetStatus send_keep_alive(std::int32_t id);
    NetStatus send_chat(const std::string& json, std::uint8_t position = 0);
    NetStatus send_health(const proto47::UpdateHealthPacket& h);
    NetStatus send_player_info_add(const std::string& uuid, const std::string& name,
                                   std::int32_t gamemode = 0, std::int32_t ping = 0);

    void close() noexcept;

    ServerState state() const noexcept { return state_; }
    bool is_open() const noexcept { return open_; }

private:
    void handle_frame(const std::uint8_t* body, std::size_t len,
                      std::vector<InEvent>& events);
    void mark_closed(std::vector<InEvent>& events);

    std::unique_ptr<ITransport> transport_;
    ServerState state_ = ServerState::Handshaking;
    bool open_ = true;
    bool disconnect_event_sent_ = false;
    std::string rx_;
};

}  // namespace och::net::srv

#endif
