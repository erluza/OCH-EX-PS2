#include "server/integrated_server.h"

#if OCH_ENABLE_INTEGRATED_HOST

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "net/proto47.h"
#include "net/proto47_server.h"
#include "net/server_session.h"
#include "net/transport.h"
#include "net/wire_codec.h"

namespace och::server {

namespace {
std::int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool set_nonblocking(int fd) {
    const int fl = ::fcntl(fd, F_GETFL, 0);
    if (fl < 0) return false;
    return ::fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0;
}

// Binds an IPv4 wildcard listener, trying preferred then preferred+1..+5.
int create_listener(int preferred, int* chosen_port, std::string* err) {
    for (int attempt = 0; attempt <= 5; ++attempt) {
        const int port = preferred + attempt;
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) {
            if (err) *err = "socket() failed";
            return -1;
        }
        int yes = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

        struct sockaddr_in addr {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(static_cast<std::uint16_t>(port));

        if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0 &&
            ::listen(fd, 16) == 0 && set_nonblocking(fd)) {
            int actual = port;
            struct sockaddr_in bound {};
            socklen_t bl = sizeof(bound);
            if (::getsockname(fd, reinterpret_cast<struct sockaddr*>(&bound), &bl) == 0)
                actual = ntohs(bound.sin_port);
            if (chosen_port) *chosen_port = actual;
            return fd;
        }
        ::close(fd);
    }
    if (err) *err = "could not bind/listen on ports " + std::to_string(preferred) + "..+5";
    return -1;
}

struct Peer {
    explicit Peer(std::unique_ptr<net::srv::ServerSession> s) : session(std::move(s)) {}

    std::unique_ptr<net::srv::ServerSession> session;
    std::string name;
    std::string uuid;
    int entity_id = 0;
    bool joined = false;
    bool dead = false;

    std::int32_t keepalive_id = 0;
    std::int64_t last_keepalive_ms = 0;
    bool awaiting_keepalive = false;
};

}  // namespace

struct IntegratedServer::Impl {
    HostConfig config;
    int listen_fd = -1;
    int bound_port = 0;
    bool running = false;
    int next_entity_id = 1;  // the host LocalPlayer can take 0 in H2
    std::int32_t keepalive_seq = 0;
    std::vector<std::unique_ptr<Peer>> peers;
};

IntegratedServer& IntegratedServer::instance() {
    static IntegratedServer s;
    return s;
}

IntegratedServer::IntegratedServer() : impl_(new Impl()) {}
IntegratedServer::~IntegratedServer() { stop(); }

bool IntegratedServer::start(const HostConfig& config, std::string* error) {
    if (impl_->running) return true;
    impl_->config = config;

    int port = 0;
    const int fd = create_listener(config.port > 0 ? config.port : 25565, &port, error);
    if (fd < 0) return false;

    impl_->listen_fd = fd;
    impl_->bound_port = port;
    impl_->running = true;
    impl_->next_entity_id = 1;
    impl_->keepalive_seq = 0;
    impl_->peers.clear();
    return true;
}

void IntegratedServer::stop() noexcept {
    if (!impl_) return;
    impl_->running = false;
    impl_->peers.clear();  // destroys sessions -> closes fds
    if (impl_->listen_fd >= 0) {
        ::close(impl_->listen_fd);
        impl_->listen_fd = -1;
    }
    impl_->bound_port = 0;
}

bool IntegratedServer::running() const noexcept { return impl_ && impl_->running; }
int IntegratedServer::bound_port() const noexcept { return impl_ ? impl_->bound_port : 0; }
int IntegratedServer::session_count() const noexcept {
    return impl_ ? static_cast<int>(impl_->peers.size()) : 0;
}

void IntegratedServer::frame() {
    if (!impl_ || !impl_->running || impl_->listen_fd < 0) return;

    // ---- accept all pending connections ----
    while (true) {
        struct sockaddr_in cli {};
        socklen_t cl = sizeof(cli);
        const int fd = ::accept(impl_->listen_fd,
                                reinterpret_cast<struct sockaddr*>(&cli), &cl);
        if (fd < 0) break;  // EAGAIN / EWOULDBLOCK: no more pending
        if (static_cast<int>(impl_->peers.size()) >= impl_->config.max_players) {
            ::close(fd);
            continue;
        }
        std::unique_ptr<net::ITransport> transport = net::adopt_socket_fd(fd);
        if (!transport) continue;  // factory closes fd on failure
        auto session = std::make_unique<net::srv::ServerSession>(std::move(transport));
        impl_->peers.push_back(std::make_unique<Peer>(std::move(session)));
    }

    const std::int64_t t = now_ms();

    // ---- pump + handle each peer ----
    for (auto& peer : impl_->peers) {
        if (!peer->session) continue;

        std::vector<net::srv::InEvent> events;
        peer->session->pump(events);

        for (const net::srv::InEvent& e : events) {
            switch (e.kind) {
                case net::srv::InEvent::LoginStart: {
                    if (peer->joined) break;
                    peer->name = e.text.empty() ? std::string("Player") : e.text;
                    peer->uuid = net::srv::deterministic_player_uuid(peer->name);
                    peer->entity_id = impl_->next_entity_id++;

                    // 1) Login Success flips the ServerSession to Play.
                    peer->session->send_login_success(peer->uuid, peer->name);

                    // 2) Join Game.
                    net::proto47::JoinGamePacket join{};
                    join.entity_id = peer->entity_id;
                    join.gamemode = static_cast<std::uint8_t>(impl_->config.gamemode);
                    join.dimension = 0;
                    join.difficulty = static_cast<std::uint8_t>(impl_->config.difficulty);
                    join.max_players = static_cast<std::uint8_t>(impl_->config.max_players);
                    join.level_type = impl_->config.level_type;
                    join.reduced_debug_info = false;
                    peer->session->send_join_game(join);

                    // 3) Spawn position + initial look (placeholder until H2
                    //    streams the real Level spawn and terrain).
                    const net::BlockPos spawn{
                        static_cast<std::int32_t>(impl_->config.spawn_x),
                        static_cast<std::int32_t>(impl_->config.spawn_y),
                        static_cast<std::int32_t>(impl_->config.spawn_z)};
                    peer->session->send_spawn_position(spawn);

                    net::proto47::PlayerPosLookPacket look{};
                    look.x = impl_->config.spawn_x;
                    look.y = impl_->config.spawn_y;
                    look.z = impl_->config.spawn_z;
                    look.yaw = 0.0f;
                    look.pitch = 0.0f;
                    peer->session->send_position_look(look, 0);

                    // 4) Player list entry.
                    peer->session->send_player_info_add(
                        peer->uuid, peer->name, impl_->config.gamemode, 0);

                    peer->joined = true;
                    peer->last_keepalive_ms = t;
                    peer->awaiting_keepalive = false;
                    break;
                }

                case net::srv::InEvent::KeepAlive:
                    peer->awaiting_keepalive = false;
                    break;

                case net::srv::InEvent::Disconnected:
                    peer->dead = true;
                    break;

                // H2/H3: Movement -> validate + broadcast, Chat -> S02,
                // digging/placing -> mutate Level + S23.
                default:
                    break;
            }
        }

        if (!peer->session->is_open()) peer->dead = true;

        // ---- keep-alive cadence / timeout (15 s / 30 s) ----
        if (peer->joined && !peer->dead) {
            if (peer->awaiting_keepalive && t - peer->last_keepalive_ms > 30000) {
                peer->dead = true;  // timed out
            } else if (!peer->awaiting_keepalive && t - peer->last_keepalive_ms > 15000) {
                peer->keepalive_id = ++impl_->keepalive_seq;
                if (peer->session->send_keep_alive(peer->keepalive_id) == net::NetStatus::ok) {
                    peer->awaiting_keepalive = true;
                    peer->last_keepalive_ms = t;
                }
            }
        }
    }

    // ---- reap dead peers ----
    impl_->peers.erase(
        std::remove_if(impl_->peers.begin(), impl_->peers.end(),
                       [](const std::unique_ptr<Peer>& p) { return !p || p->dead; }),
        impl_->peers.end());
}

}  // namespace och::server

#else  // ---------------- console / host-disabled stubs ----------------

#include <string>

namespace och::server {

struct IntegratedServer::Impl {};

IntegratedServer& IntegratedServer::instance() {
    static IntegratedServer s;
    return s;
}
IntegratedServer::IntegratedServer() : impl_(new Impl()) {}
IntegratedServer::~IntegratedServer() { stop(); }

bool IntegratedServer::start(const HostConfig&, std::string* error) {
    if (error) *error = "integrated host disabled in this build";
    return false;
}
void IntegratedServer::stop() noexcept {}
bool IntegratedServer::running() const noexcept { return false; }
int IntegratedServer::bound_port() const noexcept { return 0; }
int IntegratedServer::session_count() const noexcept { return 0; }
void IntegratedServer::frame() {}

}  // namespace och::server

#endif
