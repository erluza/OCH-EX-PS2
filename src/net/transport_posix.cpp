#include "net/transport.h"

#if (defined(PLATFORM_PC) || defined(PLATFORM_ANDROID)) && !defined(_WIN32)

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace och::net {

namespace {

class PosixTcpTransport final : public ITransport {
public:
    PosixTcpTransport() = default;
    ~PosixTcpTransport() override { disconnect(); }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();

        const std::string host_str(host);
        const std::string port_str = std::to_string(port);

        struct addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* result = nullptr;
        if (::getaddrinfo(host_str.c_str(), port_str.c_str(), &hints, &result) != 0 || result == nullptr) {
            return NetStatus::resolve_failed;
        }

        int sock = -1;
        for (const struct addrinfo* rp = result; rp != nullptr; rp = rp->ai_next) {
            sock = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (sock < 0) {
                continue;
            }
            // Minecraft packets are small and latency-sensitive; disable
            // Nagle so position/keep-alive frames go out immediately.
            {
                const int nodelay = 1;
                (void)::setsockopt(sock, IPPROTO_TCP, TCP_NODELAY,
                                   &nodelay, static_cast<socklen_t>(sizeof(nodelay)));
            }
            if (::connect(sock, rp->ai_addr, rp->ai_addrlen) == 0) {
                break;
            }
            ::close(sock);
            sock = -1;
        }
        ::freeaddrinfo(result);

        if (sock < 0) {
            return NetStatus::connect_failed;
        }

        const int flags = ::fcntl(sock, F_GETFL, 0);
        if (flags >= 0) {
            (void)::fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        }

        fd_ = sock;
        return NetStatus::ok;
    }

    void disconnect() noexcept override {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool is_connected() const noexcept override { return fd_ >= 0; }

    NetStatus send_all(const std::uint8_t* data, std::size_t size) override {
        if (fd_ < 0) {
            return NetStatus::disconnected;
        }
        std::size_t sent = 0U;
        while (sent < size) {
            const ssize_t n = ::send(fd_, data + sent, size - sent, MSG_NOSIGNAL);
            if (n > 0) {
                sent += static_cast<std::size_t>(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                // send_all must not report would_block mid-buffer: the
                // caller cannot know how much was already sent and a
                // retry would duplicate the prefix. Wait for writability
                // and finish the buffer instead.
                struct pollfd pfd {};
                pfd.fd = fd_;
                pfd.events = POLLOUT;
                int pr = 0;
                do {
                    pr = ::poll(&pfd, 1, -1);
                } while (pr < 0 && errno == EINTR);
                if (pr <= 0) {
                    disconnect();
                    return NetStatus::io_error;
                }
                continue;
            }
            disconnect();
            return NetStatus::io_error;
        }
        return NetStatus::ok;
    }

    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override {
        if (fd_ < 0) {
            return {0U, NetStatus::disconnected};
        }
        if (dst == nullptr || max_bytes == 0U) {
            return {0U, NetStatus::ok};
        }
        const ssize_t n = ::recv(fd_, dst, max_bytes, 0);
        if (n > 0) {
            return {static_cast<std::size_t>(n), NetStatus::ok};
        }
        if (n == 0) {
            disconnect();
            return {0U, NetStatus::disconnected};
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return {0U, NetStatus::would_block};
        }
        disconnect();
        return {0U, NetStatus::io_error};
    }

private:
    int fd_{-1};
};

}  // namespace

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<PosixTcpTransport>();
}

}  // namespace och::net

#else

namespace och::net {

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<NullTransport>();
}

}  // namespace och::net

#endif
