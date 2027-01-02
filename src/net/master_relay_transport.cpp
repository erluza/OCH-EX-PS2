#include "net/master_relay_transport.h"

#include <cstring>

#include "net/master_room.h"
#include "platform/sys.h"

namespace och::net::master {

namespace {
// The platform sockets are non-blocking after connect(). The greeting reply
// is tiny and normally arrives within milliseconds on LAN/VPS; cap the wait
// so an unreachable master cannot stall the game thread indefinitely.
constexpr int kSleepUs = 2000;
constexpr int kMaxWaitSlices = 5000;  // ~10 s of would_block waits
constexpr std::size_t kMaxGreeting = 4096;
}  // namespace

MasterRelayTransport::MasterRelayTransport(std::unique_ptr<ITransport> base,
                                           RoomCredentials room)
    : base_(std::move(base)), room_(std::move(room)) {}

MasterRelayTransport::~MasterRelayTransport() { disconnect(); }

NetStatus MasterRelayTransport::connect(std::string_view host, std::uint16_t port) {
    room_error_.clear();
    handshaked_ = false;
    prefix_.clear();
    prefix_pos_ = 0;

    if (!base_) return NetStatus::unsupported;

    NetStatus st = base_->connect(host, port);
    if (st != NetStatus::ok) return st;

    st = run_handshake();
    if (st != NetStatus::ok) {
        base_->disconnect();
        return st;
    }
    return NetStatus::ok;
}

NetStatus MasterRelayTransport::run_handshake() {
    GuestGreeting g{room_.code, room_.password};
    const std::string hello = build_guest_greeting(g);
    NetStatus sent = base_->send_all(
        reinterpret_cast<const std::uint8_t*>(hello.data()), hello.size());
    if (sent != NetStatus::ok) return sent;

    std::string rx;
    rx.reserve(256);
    int wait_slices = 0;

    while (wait_slices < kMaxWaitSlices) {
        std::uint8_t tmp[512];
        RecvResult rr = base_->recv_some(tmp, sizeof(tmp));

        if (rr.bytes > 0) {
            rx.append(reinterpret_cast<const char*>(tmp), rr.bytes);
            const std::size_t nl = rx.find('\n');
            if (nl != std::string::npos) {
                std::string line = rx.substr(0, nl);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                const std::string extra = rx.substr(nl + 1);
                prefix_.assign(extra.begin(), extra.end());

                const Reply reply = parse_reply(line);
                if (reply.ok && reply.paired) {
                    handshaked_ = true;
                    return NetStatus::ok;
                }
                room_error_ = reply.error.empty() ? std::string("handshake_rejected")
                                                  : reply.error;
                return NetStatus::connect_failed;
            }
            if (rx.size() > kMaxGreeting) {
                room_error_ = "bad_greeting";
                return NetStatus::connect_failed;
            }
            continue;  // keep reading the line without sleeping
        }

        if (rr.status == NetStatus::disconnected) {
            room_error_ = "disconnected";
            return NetStatus::disconnected;
        }
        // would_block / no data yet: yield briefly and wait.
        sysSleepUs(kSleepUs);
        ++wait_slices;
    }

    room_error_ = "timeout";
    return NetStatus::connect_failed;
}

void MasterRelayTransport::disconnect() noexcept {
    if (base_) base_->disconnect();
    handshaked_ = false;
    prefix_.clear();
    prefix_pos_ = 0;
}

bool MasterRelayTransport::is_connected() const noexcept {
    return base_ && base_->is_connected() && handshaked_;
}

NetStatus MasterRelayTransport::send_all(const std::uint8_t* data, std::size_t size) {
    if (!handshaked_ || !base_) return NetStatus::disconnected;
    return base_->send_all(data, size);
}

RecvResult MasterRelayTransport::recv_some(std::uint8_t* dst, std::size_t max_bytes) {
    if (!handshaked_ || !base_) return RecvResult{0, NetStatus::disconnected};

    // First drain any P47 bytes that arrived in the same segment as the
    // greeting verdict.
    if (prefix_pos_ < prefix_.size()) {
        const std::size_t avail = prefix_.size() - prefix_pos_;
        const std::size_t n = avail < max_bytes ? avail : max_bytes;
        std::memcpy(dst, prefix_.data() + prefix_pos_, n);
        prefix_pos_ += n;
        if (prefix_pos_ == prefix_.size()) {
            prefix_.clear();
            prefix_pos_ = 0;
        }
        return RecvResult{n, NetStatus::ok};
    }
    return base_->recv_some(dst, max_bytes);
}

}  // namespace och::net::master
