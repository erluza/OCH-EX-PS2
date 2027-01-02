#ifndef OCH_EX_SERVER_INTEGRATED_SERVER_H
#define OCH_EX_SERVER_INTEGRATED_SERVER_H

// Integrated Protocol-47 host lifecycle (SPEC-integrated-server.md H1b/H2).
//
// V1 host is PC-first. On console targets OCH_ENABLE_INTEGRATED_HOST is 0 and
// every method is a safe no-op; consoles still act as remote CLIENTS through
// the master relay. Enable explicitly with -DOCH_ENABLE_INTEGRATED_HOST=1 to
// experiment on a console (memory budget first).

#include <cstdint>
#include <memory>
#include <string>

#ifndef OCH_ENABLE_INTEGRATED_HOST
#  if defined(PLATFORM_PC)
#    define OCH_ENABLE_INTEGRATED_HOST 1
#  else
#    define OCH_ENABLE_INTEGRATED_HOST 0
#  endif
#endif

namespace och::server {

struct HostConfig {
    int port = 25565;          // preferred TCP port (falls back to port+1..+5)
    int max_players = 8;
    int gamemode = 0;          // 0 survival, 1 creative
    int difficulty = 1;
    std::string level_type = "default";
    // Placeholder spawn used until H2 streams the real Level spawn/terrain.
    double spawn_x = 0.5;
    double spawn_y = 64.0;
    double spawn_z = 0.5;
};

class IntegratedServer {
public:
    static IntegratedServer& instance();

    bool start(const HostConfig& config, std::string* error = nullptr);
    void stop() noexcept;
    bool running() const noexcept;
    int bound_port() const noexcept;
    int session_count() const noexcept;

    // Accepts pending connections, pumps every ServerSession, completes the
    // early login/play handshake and runs keep-alive timeouts. Call once per
    // frame/tick from main.cpp while a hosted world is open. H2 will pass the
    // live World/Level for chunk streaming and movement broadcast.
    void frame();

private:
    IntegratedServer();
    ~IntegratedServer();
    IntegratedServer(const IntegratedServer&) = delete;
    IntegratedServer& operator=(const IntegratedServer&) = delete;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace och::server

#endif
