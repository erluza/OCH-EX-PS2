#ifndef OCH_EX_NET_TRANSPORT_H
#define OCH_EX_NET_TRANSPORT_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace och::net {

enum class NetStatus : std::uint8_t {
    ok = 0,
    would_block,
    disconnected,
    unsupported,
    resolve_failed,
    connect_failed,
    io_error,
};

struct RecvResult {
    std::size_t bytes{0};
    NetStatus status{NetStatus::ok};
};

class ITransport {
public:
    ITransport() = default;
    ITransport(const ITransport&) = delete;
    ITransport& operator=(const ITransport&) = delete;
    ITransport(ITransport&&) = delete;
    ITransport& operator=(ITransport&&) = delete;
    virtual ~ITransport() = default;

    virtual NetStatus connect(std::string_view host, std::uint16_t port) = 0;
    virtual void disconnect() noexcept = 0;
    virtual bool is_connected() const noexcept = 0;
    virtual NetStatus send_all(const std::uint8_t* data, std::size_t size) = 0;
    virtual RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) = 0;
};

class NullTransport final : public ITransport {
public:
    NetStatus connect(std::string_view, std::uint16_t) override { return NetStatus::unsupported; }
    void disconnect() noexcept override {}
    bool is_connected() const noexcept override { return false; }
    NetStatus send_all(const std::uint8_t*, std::size_t) override { return NetStatus::unsupported; }
    RecvResult recv_some(std::uint8_t*, std::size_t) override { return {0U, NetStatus::unsupported}; }
};

// Returns a POSIX TCP transport on PC/Android, or NullTransport on targets without a socket backend yet.
std::unique_ptr<ITransport> create_default_transport();

// Host-side helper: wraps an already-accept()ed POSIX socket fd as a
// non-blocking ITransport owned by the caller. Used by the integrated host's
// TCP acceptor (PC first). Returns nullptr (and closes fd) on unsupported
// backends. Declared for all configs; only the POSIX TU provides it.
std::unique_ptr<ITransport> adopt_socket_fd(int fd);

}  // namespace och::net

#endif  // OCH_EX_NET_TRANSPORT_H
