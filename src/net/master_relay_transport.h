#ifndef OCH_EX_NET_MASTER_RELAY_TRANSPORT_H
#define OCH_EX_NET_MASTER_RELAY_TRANSPORT_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "net/transport.h"

namespace och::net::master {

struct RoomCredentials {
    std::string code;
    std::string password;
};

// Decorator around any ITransport (the platform TCP backend). The underlying
// socket connects to the MASTER relay endpoint; immediately after connect the
// guest sends the OCHM1 room greeting and consumes the OCHR1 verdict. Once
// paired, every subsequent send/recv is an opaque Protocol-47 stream, so
// Proto47Session and all console backends are reused unchanged.
class MasterRelayTransport final : public ITransport {
public:
    MasterRelayTransport(std::unique_ptr<ITransport> base, RoomCredentials room);
    ~MasterRelayTransport() override;

    NetStatus connect(std::string_view host, std::uint16_t port) override;
    void disconnect() noexcept override;
    bool is_connected() const noexcept override;
    NetStatus send_all(const std::uint8_t* data, std::size_t size) override;
    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override;

    // Machine-readable room error from the greeting (wrong_password,
    // room_full, host_unavailable, room_not_found, ...); empty on success.
    const std::string& last_room_error() const noexcept { return room_error_; }

private:
    NetStatus run_handshake();

    std::unique_ptr<ITransport> base_;
    RoomCredentials room_;
    std::string room_error_;

    bool handshaked_ = false;
    std::vector<std::uint8_t> prefix_;  // bytes after the OCHR1 '\n'
    std::size_t prefix_pos_ = 0;
};

}  // namespace och::net::master

#endif
