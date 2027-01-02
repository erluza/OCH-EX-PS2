#include "net/transport.h"

// platform.h maps the PSP compiler's __psp__ to PLATFORM_PSP (the PSP
// root Makefile, unlike every other platform Makefile, never passes a
// -DPLATFORM_* flag). Without this the PLATFORM_PSP branch below is
// silently compiled out and PSP gets the NullTransport.
#include "platform/platform.h"

#if ((defined(PLATFORM_PC) || defined(PLATFORM_ANDROID)) && !defined(_WIN32)) || defined(PLATFORM_PS2)

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#if defined(PLATFORM_PS2)
#include <ps2ip.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <tcpip.h>
// ps2ip's sys/socket.h defines `disconnect` as a macro alias to close(),
// which collides with ITransport::disconnect().
#ifdef disconnect
#undef disconnect
#endif
// ioctl aliases are macros to undeclared ioctl(); use the real lwIP symbol.
#ifdef lwip_ioctl
#undef lwip_ioctl
#endif
#ifdef ioctlsocket
#undef ioctlsocket
#endif
extern "C" int lwip_ioctl(int s, long cmd, void *argp);
extern "C" bool ps2NetInitOnce(char* err, std::size_t err_cap);
#else
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace och::net {

namespace {

constexpr int kConnectTimeoutMs = 10000;

void setSocketNonBlocking(int fd) {
#if defined(PLATFORM_PS2)
    unsigned long nb = 1;
    (void)lwip_ioctl(fd, static_cast<long>(FIONBIO), &nb);
#else
    const int fl = ::fcntl(fd, F_GETFL, 0);
    if (fl >= 0) (void)::fcntl(fd, F_SETFL, fl | O_NONBLOCK);
#endif
}

// Waits for a non-blocking connect to complete and validates SO_ERROR.
// Bounded so an unreachable/dead server cannot freeze the game thread
// for the whole TCP SYN-retry window on a console.
bool waitSocketConnected(int fd, int timeout_ms) {
#if defined(PLATFORM_PS2)
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(fd, &wfds);
    struct timeval tv {};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    const int pr = ::select(fd + 1, nullptr, &wfds, nullptr, &tv);
#else
    struct pollfd pfd {};
    pfd.fd = fd;
    pfd.events = POLLOUT;
    int pr = 0;
    do {
        pr = ::poll(&pfd, 1, timeout_ms);
    } while (pr < 0 && errno == EINTR);
    if (pr > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
#endif
    if (pr <= 0) return false;  // timeout, error or interrupt
    int soerr = 0;
    socklen_t len = static_cast<socklen_t>(sizeof(soerr));
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &len) != 0) return false;
    return soerr == 0;
}

bool connectInProgress(int e) {
    return e == EAGAIN || e == EWOULDBLOCK
#if defined(EINPROGRESS)
           || e == EINPROGRESS
#endif
        ;
}

class PosixTcpTransport final : public ITransport {
public:
    PosixTcpTransport() = default;
    ~PosixTcpTransport() override { disconnect(); }

    // Wraps an fd returned by accept() on the host listener: switches it to
    // non-blocking (the same mode connect() leaves) and disables Nagle.
    void adopt_accepted_fd(int fd) {
        if (fd_ >= 0 && fd_ != fd) ::close(fd_);
        fd_ = fd;
#if defined(PLATFORM_PS2)
        unsigned long nb = 1;
        (void)lwip_ioctl(fd_, static_cast<long>(FIONBIO), &nb);
#else
        const int fl = ::fcntl(fd_, F_GETFL, 0);
        if (fl >= 0) (void)::fcntl(fd_, F_SETFL, fl | O_NONBLOCK);
#endif
        const int one = 1;
        (void)::setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();

#if defined(PLATFORM_PS2)
        {
            char err[96] = {};
            if (!ps2NetInitOnce(err, sizeof(err))) {
                return NetStatus::connect_failed;
            }
        }
#endif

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
            // Non-blocking connect with a bounded wait (see helper).
            setSocketNonBlocking(sock);
            const int cr = ::connect(sock, rp->ai_addr, rp->ai_addrlen);
            if (cr == 0) break;
            if (connectInProgress(errno) &&
                waitSocketConnected(sock, kConnectTimeoutMs)) {
                break;
            }
            ::close(sock);
            sock = -1;
        }
        ::freeaddrinfo(result);

        if (sock < 0) {
            return NetStatus::connect_failed;
        }

        fd_ = sock;  // already non-blocking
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
#if defined(PLATFORM_PS2)
            const int n = ::send(fd_, reinterpret_cast<const char*>(data + sent), static_cast<int>(size - sent), 0);
#else
            const ssize_t n = ::send(fd_, data + sent, size - sent, MSG_NOSIGNAL);
#endif
            if (n > 0) {
                sent += static_cast<std::size_t>(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK
#if defined(EINPROGRESS)
                          || errno == EINPROGRESS
#endif
                          )) {
                // send_all must not report would_block mid-buffer: the
                // caller cannot know how much was already sent and a
                // retry would duplicate the prefix. Wait for writability
                // and finish the buffer instead.
#if defined(PLATFORM_PS2)
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd_, &wfds);
                int pr = ::select(fd_ + 1, nullptr, &wfds, nullptr, nullptr);
                if (pr <= 0) {
                    disconnect();
                    return NetStatus::io_error;
                }
#else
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
#endif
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

// Defined in this TU so it can construct the file-local PosixTcpTransport.
std::unique_ptr<ITransport> adopt_socket_fd(int fd) {
    if (fd < 0) return nullptr;
    auto t = std::make_unique<PosixTcpTransport>();
    t->adopt_accepted_fd(fd);
    return t;
}

}  // namespace och::net

#elif defined(PLATFORM_WII)

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include <network.h>
#include <arpa/inet.h>
// libogc's POLLOUT (0x0008 via POLLWRNORM) lives in poll.h, which
// network.h does not pull in. Include it instead of guessing a value:
// a wrong events mask makes net_poll never report writability.
#include <poll.h>

namespace och::net {

namespace {

static bool g_wiiNetReady = false;

static bool ensureWiiNet() {
    if (g_wiiNetReady) return true;
    char localip[16] = {};
    char netmask[16] = {};
    char gateway[16] = {};
    const s32 rc = if_config(localip, netmask, gateway, true, 20);
    if (rc < 0) return false;
    g_wiiNetReady = true;
    return true;
}

// Bounded wait for a non-blocking net_connect. SO_ERROR is the
// authoritative verdict on both Wii (net_poll) and GameCube (poll).
bool wiiWaitConnected(s32 sock, int timeout_ms) {
#if defined(PLATFORM_GC)
    struct pollfd pfd {};
    pfd.fd = static_cast<int>(sock);
    pfd.events = POLLOUT;
    const s32 pr = ::poll(&pfd, 1, timeout_ms);
#else
    struct pollsd pfd {};
    pfd.socket = static_cast<u32>(sock);
    pfd.events = POLLOUT;
    const s32 pr = net_poll(&pfd, 1, timeout_ms);
#endif
    if (pr <= 0) return false;
    int soerr = 0;
    socklen_t len = static_cast<socklen_t>(sizeof(soerr));
    if (net_getsockopt(sock, SOL_SOCKET, SO_ERROR, &soerr, &len) < 0) return false;
    return soerr == 0;
}

class WiiTcpTransport final : public ITransport {
public:
    WiiTcpTransport() = default;
    ~WiiTcpTransport() override { disconnect(); }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();
        if (!ensureWiiNet()) return NetStatus::connect_failed;

        const std::string host_str(host);
        struct in_addr addr4{};
#if defined(PLATFORM_GC)
        // libbba's gethostbyname wrapper calls net_gethostbyname, which
        // no GameCube library actually provides, so DNS is unavailable
        // there. Numeric IPv4 addresses (the usual LAN case) resolve
        // via inet_aton; names fail as resolve_failed.
        if (inet_aton(host_str.c_str(), &addr4) == 0) {
            return NetStatus::resolve_failed;
        }
#else
        struct hostent* he = net_gethostbyname(host_str.c_str());
        if (!he || !he->h_addr_list || !he->h_addr_list[0] ||
            he->h_addrtype != AF_INET || he->h_length != (int)sizeof(struct in_addr)) {
            return NetStatus::resolve_failed;
        }
        std::memcpy(&addr4, he->h_addr_list[0], sizeof(addr4));
#endif

        const s32 sock = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (sock < 0) return NetStatus::connect_failed;

        {
            const int nodelay = 1;
            (void)net_setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
        }

        // Non-blocking connect so a dead server cannot stall the game
        // thread for the full lwIP SYN-retry window.
        u32 nb = 1;
        (void)net_ioctl(sock, FIONBIO, &nb);

        struct sockaddr_in sa {};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        sa.sin_addr = addr4;

        const s32 cr = net_connect(sock, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa));
        bool connected = (cr == 0);
        if (!connected) {
            const bool pending =
                cr == -EINPROGRESS || cr == -EWOULDBLOCK || cr == -EAGAIN ||
                errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN;
            if (pending && wiiWaitConnected(sock, 10000)) connected = true;
        }
        if (!connected) {
            net_close(sock);
            return NetStatus::connect_failed;
        }

        fd_ = sock;  // already non-blocking
        return NetStatus::ok;
    }

    void disconnect() noexcept override {
        if (fd_ >= 0) {
            net_close(fd_);
            fd_ = -1;
        }
    }

    bool is_connected() const noexcept override { return fd_ >= 0; }

    NetStatus send_all(const std::uint8_t* data, std::size_t size) override {
        if (fd_ < 0) return NetStatus::disconnected;
        std::size_t sent = 0U;
        while (sent < size) {
            const s32 n = net_send(fd_, data + sent, static_cast<s32>(size - sent), 0);
            if (n > 0) {
                sent += static_cast<std::size_t>(n);
                continue;
            }
            if (n == -EAGAIN || n == -EWOULDBLOCK || n == -EINPROGRESS) {
#if defined(PLATFORM_GC)
                // libbba provides POSIX poll() instead of net_poll().
                struct pollfd pfd {};
                pfd.fd = fd_;
                pfd.events = POLLOUT;
                const s32 pr = poll(&pfd, 1, -1);
#else
                struct pollsd pfd {};
                pfd.socket = static_cast<u32>(fd_);
                pfd.events = POLLOUT;
                const s32 pr = net_poll(&pfd, 1, -1);
#endif
                if (pr <= 0) { disconnect(); return NetStatus::io_error; }
                continue;
            }
            disconnect();
            return NetStatus::io_error;
        }
        return NetStatus::ok;
    }

    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override {
        if (fd_ < 0) return {0U, NetStatus::disconnected};
        if (dst == nullptr || max_bytes == 0U) return {0U, NetStatus::ok};
        const s32 n = net_recv(fd_, dst, static_cast<s32>(max_bytes), 0);
        if (n > 0) return {static_cast<std::size_t>(n), NetStatus::ok};
        if (n == 0) { disconnect(); return {0U, NetStatus::disconnected}; }
        if (n == -EAGAIN || n == -EWOULDBLOCK) return {0U, NetStatus::would_block};
        disconnect();
        return {0U, NetStatus::io_error};
    }

private:
    s32 fd_{-1};
};

}  // namespace

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<WiiTcpTransport>();
}

}  // namespace och::net

#elif defined(__3DS__) || defined(PLATFORM_3DS)

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <malloc.h>

#include <3ds.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/time.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>

namespace och::net {

namespace {

static bool g_ctrNetReady = false;
static void* g_ctrSocBuf = nullptr;

static bool ensureCtrNet() {
    if (g_ctrNetReady) return true;
    if (!g_ctrSocBuf) {
        g_ctrSocBuf = memalign(0x1000, 0x100000);
        if (!g_ctrSocBuf) return false;
    }
    const Result rc = socInit(reinterpret_cast<u32*>(g_ctrSocBuf), 0x100000);
    if (R_FAILED(rc)) return false;
    g_ctrNetReady = true;
    return true;
}

class CtrTcpTransport final : public ITransport {
public:
    CtrTcpTransport() = default;
    ~CtrTcpTransport() override { disconnect(); }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();
        if (!ensureCtrNet()) return NetStatus::connect_failed;

        const std::string host_str(host);
        const std::string port_str = std::to_string(port);

        struct addrinfo hints{};
        hints.ai_family = AF_INET;  // libctru's SOC service is IPv4-only
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* result = nullptr;
        if (::getaddrinfo(host_str.c_str(), port_str.c_str(), &hints, &result) != 0 || result == nullptr) {
            return NetStatus::resolve_failed;
        }

        int sock = -1;
        for (struct addrinfo* rp = result; rp != nullptr; rp = rp->ai_next) {
            sock = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (sock < 0) continue;
            const int nodelay = 1;
            (void)::setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
            // Bounded non-blocking connect (SOC service would otherwise
            // block the game thread for the full SYN retry window).
            const int fl0 = ::fcntl(sock, F_GETFL, 0);
            if (fl0 >= 0) (void)::fcntl(sock, F_SETFL, fl0 | O_NONBLOCK);
            const int cr = ::connect(sock, rp->ai_addr, rp->ai_addrlen);
            bool connected = (cr == 0);
            if (!connected && (errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN)) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(sock, &wfds);
                struct timeval tv {};
                tv.tv_sec = 10;  // 10s bounded connect timeout
                tv.tv_usec = 0;
                if (::select(sock + 1, nullptr, &wfds, nullptr, &tv) > 0) {
                    int soerr = 0;
                    socklen_t sl = static_cast<socklen_t>(sizeof(soerr));
                    connected = ::getsockopt(sock, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr == 0;
                }
            }
            if (connected) break;
            ::close(sock);
            sock = -1;
        }
        ::freeaddrinfo(result);
        if (sock < 0) return NetStatus::connect_failed;

        fd_ = sock;  // already non-blocking
        return NetStatus::ok;
    }

    void disconnect() noexcept override {
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
    }

    bool is_connected() const noexcept override { return fd_ >= 0; }

    NetStatus send_all(const std::uint8_t* data, std::size_t size) override {
        if (fd_ < 0) return NetStatus::disconnected;
        std::size_t sent = 0U;
        while (sent < size) {
            const ssize_t n = ::send(fd_, data + sent, size - sent, 0);
            if (n > 0) { sent += static_cast<std::size_t>(n); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd_, &wfds);
                const int pr = ::select(fd_ + 1, nullptr, &wfds, nullptr, nullptr);
                if (pr <= 0) { disconnect(); return NetStatus::io_error; }
                continue;
            }
            disconnect();
            return NetStatus::io_error;
        }
        return NetStatus::ok;
    }

    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override {
        if (fd_ < 0) return {0U, NetStatus::disconnected};
        if (dst == nullptr || max_bytes == 0U) return {0U, NetStatus::ok};
        const ssize_t n = ::recv(fd_, dst, max_bytes, 0);
        if (n > 0) return {static_cast<std::size_t>(n), NetStatus::ok};
        if (n == 0) { disconnect(); return {0U, NetStatus::disconnected}; }
        if (errno == EAGAIN || errno == EWOULDBLOCK) return {0U, NetStatus::would_block};
        disconnect();
        return {0U, NetStatus::io_error};
    }

private:
    int fd_{-1};
};

}  // namespace

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<CtrTcpTransport>();
}

}  // namespace och::net

#elif defined(PLATFORM_PSP)

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <pspnet_resolver.h>
#include <psputility_netmodules.h>
#include <pspsdk.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>

namespace och::net {

namespace {

static bool g_pspStackReady = false;

static bool ensurePspNet() {
    if (!g_pspStackReady) {
        sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
        sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
        if (pspSdkInetInit() != 0) return false;
        g_pspStackReady = true;
    }

    int state = 0;
    if (sceNetApctlGetState(&state) == 0 && state == PSP_NET_APCTL_STATE_GOT_IP) return true;

    // (Re)connect the first configured profile when idle, then wait for an
    // IP. A timed-out attempt leaves the stack initialized (but reports
    // failure) so the next connect() retries APCTL instead of the process
    // being stuck without network until restart.
    if (state == PSP_NET_APCTL_STATE_DISCONNECTED) {
        if (sceNetApctlConnect(1) != 0) return false;
    }
    for (int i = 0; i < 600; ++i) {  // ~30s max
        if (sceNetApctlGetState(&state) != 0) break;
        if (state == PSP_NET_APCTL_STATE_GOT_IP) return true;
        sceKernelDelayThread(50 * 1000);
    }
    return false;
}

// PSP has no getaddrinfo: numeric IPv4 via inet_aton, names via the
// sceNetResolver service (the PSPSDK resolver sample's pattern).
static bool resolvePspHost(const std::string& host, struct in_addr* out) {
    if (inet_aton(host.c_str(), out) != 0) return true;
    int rid = -1;
    char buf[1024];
    if (sceNetResolverCreate(&rid, buf, sizeof(buf)) < 0) return false;
    const int rc = sceNetResolverStartNtoA(rid, host.c_str(), out, 2, 3);
    sceNetResolverDelete(rid);
    return rc >= 0;
}

class PspTcpTransport final : public ITransport {
public:
    PspTcpTransport() = default;
    ~PspTcpTransport() override { disconnect(); }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();
        if (!ensurePspNet()) return NetStatus::connect_failed;

        const std::string host_str(host);
        struct in_addr addr{};
        if (!resolvePspHost(host_str, &addr)) return NetStatus::resolve_failed;

        const int sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) return NetStatus::connect_failed;
        const int nodelay = 1;
        (void)::setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

        struct sockaddr_in sa{};
        sa.sin_family = AF_INET;
        sa.sin_port = htons(port);
        sa.sin_addr = addr;
        if (::connect(sock, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) != 0) {
            ::close(sock);
            return NetStatus::connect_failed;
        }
        // PSP inet sockets have no working ioctl/FIONBIO path here, so the
        // socket stays blocking and recv_some() gates with select().
        fd_ = sock;
        return NetStatus::ok;
    }

    void disconnect() noexcept override {
        if (fd_ >= 0) { ::close(fd_); fd_ = -1; }
    }

    bool is_connected() const noexcept override { return fd_ >= 0; }

    NetStatus send_all(const std::uint8_t* data, std::size_t size) override {
        if (fd_ < 0) return NetStatus::disconnected;
        std::size_t sent = 0U;
        while (sent < size) {
            const ssize_t n = ::send(fd_, data + sent, size - sent, 0);
            if (n > 0) { sent += static_cast<std::size_t>(n); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd_, &wfds);
                const int pr = ::select(fd_ + 1, nullptr, &wfds, nullptr, nullptr);
                if (pr <= 0) { disconnect(); return NetStatus::io_error; }
                continue;
            }
            disconnect();
            return NetStatus::io_error;
        }
        return NetStatus::ok;
    }

    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override {
        if (fd_ < 0) return {0U, NetStatus::disconnected};
        if (dst == nullptr || max_bytes == 0U) return {0U, NetStatus::ok};
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd_, &rfds);
        struct timeval tv {};
        tv.tv_sec = 0;
        tv.tv_usec = 0;
        const int pr = ::select(fd_ + 1, &rfds, nullptr, nullptr, &tv);
        if (pr == 0) return {0U, NetStatus::would_block};
        if (pr < 0) { disconnect(); return {0U, NetStatus::io_error}; }
        const ssize_t n = ::recv(fd_, dst, max_bytes, 0);
        if (n > 0) return {static_cast<std::size_t>(n), NetStatus::ok};
        if (n == 0) { disconnect(); return {0U, NetStatus::disconnected}; }
        if (errno == EAGAIN || errno == EWOULDBLOCK) return {0U, NetStatus::would_block};
        disconnect();
        return {0U, NetStatus::io_error};
    }

private:
    int fd_{-1};
};

}  // namespace

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<PspTcpTransport>();
}

}  // namespace och::net

#elif defined(PLATFORM_XBOX)

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include <nxdk/net.h>
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <lwip/inet.h>
#include <lwip/sys.h>

// The Windows headers pulled in via lwIP's arch layer define connect/
// disconnect as macros, which collide with ITransport::connect()/
// disconnect() (same collision the PS2 block undefs above).
#ifdef connect
#undef connect
#endif
#ifdef disconnect
#undef disconnect
#endif

namespace och::net {

namespace {

static bool g_xboxNetReady = false;
static bool g_xboxNetTried = false;

static bool ensureXboxNet() {
    if (g_xboxNetReady) return true;
    // nxNetInit has no re-entry guard (a second call re-runs tcpip_init
    // and fails at netif_add), and its config-sector failure is not
    // transient, so attempt it exactly once per process.
    if (g_xboxNetTried) return false;
    g_xboxNetTried = true;
    if (nxNetInit(NULL) != 0) return false;
    g_xboxNetReady = true;
    return true;
}

static void xboxSetNonBlocking(int sock) {
    unsigned long nb = 1;
    (void)lwip_ioctl(sock, FIONBIO, &nb);
}

// Bounded wait for a non-blocking lwIP connect (10s), validated by SO_ERROR.
static bool xboxWaitConnected(int sock) {
    fd_set wfds;
    FD_ZERO(&wfds);
    FD_SET(sock, &wfds);
    struct timeval tv {};
    tv.tv_sec = 10;
    tv.tv_usec = 0;
    if (lwip_select(sock + 1, nullptr, &wfds, nullptr, &tv) <= 0) return false;
    int soerr = 0;
    socklen_t len = static_cast<socklen_t>(sizeof(soerr));
    if (lwip_getsockopt(sock, SOL_SOCKET, SO_ERROR, &soerr, &len) != 0) return false;
    return soerr == 0;
}

static bool xboxConnectPending() {
    return errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN;
}

class XboxTcpTransport final : public ITransport {
public:
    XboxTcpTransport() = default;
    ~XboxTcpTransport() override { disconnect(); }

    NetStatus connect(std::string_view host, std::uint16_t port) override {
        disconnect();
        if (!ensureXboxNet()) return NetStatus::connect_failed;

        const std::string host_str(host);
        const std::string port_str = std::to_string(port);

        struct addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* result = nullptr;
        if (lwip_getaddrinfo(host_str.c_str(), port_str.c_str(), &hints, &result) != 0 || result == nullptr) {
            // Fallback: numeric IPv4 only
            struct in_addr addr {};
            if (inet_aton(host_str.c_str(), &addr) == 0) return NetStatus::resolve_failed;
            const int sock = lwip_socket(AF_INET, SOCK_STREAM, 0);
            if (sock < 0) return NetStatus::connect_failed;
            const int nodelay = 1;
            (void)lwip_setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
            xboxSetNonBlocking(sock);
            struct sockaddr_in sa {};
            sa.sin_family = AF_INET;
            sa.sin_port = lwip_htons(port);
            sa.sin_addr = addr;
            const int cr = lwip_connect(sock, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa));
            const bool ok = cr == 0 || (xboxConnectPending() && xboxWaitConnected(sock));
            if (!ok) {
                lwip_close(sock);
                return NetStatus::connect_failed;
            }
            fd_ = sock;
            return NetStatus::ok;
        }

        int sock = -1;
        for (struct addrinfo* rp = result; rp != nullptr; rp = rp->ai_next) {
            sock = lwip_socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (sock < 0) continue;
            const int nodelay = 1;
            (void)lwip_setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
            xboxSetNonBlocking(sock);
            const int cr = lwip_connect(sock, rp->ai_addr, rp->ai_addrlen);
            if (cr == 0 || (xboxConnectPending() && xboxWaitConnected(sock))) break;
            lwip_close(sock);
            sock = -1;
        }
        lwip_freeaddrinfo(result);
        if (sock < 0) return NetStatus::connect_failed;

        fd_ = sock;  // already non-blocking
        return NetStatus::ok;
    }

    void disconnect() noexcept override {
        if (fd_ >= 0) { lwip_close(fd_); fd_ = -1; }
    }

    bool is_connected() const noexcept override { return fd_ >= 0; }

    NetStatus send_all(const std::uint8_t* data, std::size_t size) override {
        if (fd_ < 0) return NetStatus::disconnected;
        std::size_t sent = 0U;
        while (sent < size) {
            const int n = lwip_send(fd_, data + sent, size - sent, 0);
            if (n > 0) { sent += static_cast<std::size_t>(n); continue; }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)) {
                fd_set wfds;
                FD_ZERO(&wfds);
                FD_SET(fd_, &wfds);
                const int pr = lwip_select(fd_ + 1, nullptr, &wfds, nullptr, nullptr);
                if (pr <= 0) { disconnect(); return NetStatus::io_error; }
                continue;
            }
            disconnect();
            return NetStatus::io_error;
        }
        return NetStatus::ok;
    }

    RecvResult recv_some(std::uint8_t* dst, std::size_t max_bytes) override {
        if (fd_ < 0) return {0U, NetStatus::disconnected};
        if (dst == nullptr || max_bytes == 0U) return {0U, NetStatus::ok};
        const int n = lwip_recv(fd_, dst, max_bytes, 0);
        if (n > 0) return {static_cast<std::size_t>(n), NetStatus::ok};
        if (n == 0) { disconnect(); return {0U, NetStatus::disconnected}; }
        if (errno == EAGAIN || errno == EWOULDBLOCK) return {0U, NetStatus::would_block};
        disconnect();
        return {0U, NetStatus::io_error};
    }

private:
    int fd_{-1};
};

}  // namespace

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<XboxTcpTransport>();
}

}  // namespace och::net

#else

namespace och::net {

std::unique_ptr<ITransport> create_default_transport() {
    return std::make_unique<NullTransport>();
}

}  // namespace och::net

#endif
