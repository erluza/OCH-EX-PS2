#ifndef OCH_EX_NET_MASTER_ROOM_H
#define OCH_EX_NET_MASTER_ROOM_H

#include <string>
#include <string_view>

// Client-side helpers for the OCH-EX master server room/relay protocol.
// The wire contract is documented in the master repo:
//   OCH-EX-PS2-MASTER-SRV/docs/WIRE.md  (OCHM1/OCHR1/OCHP1).
//
// This header is deliberately free of socket and engine dependencies so it
// can be unit tested on the host.

namespace och::net::master {

// A parsed Direct Connect target. The master relay uses the SAME host/port
// field as the direct server: in relay mode host/port address the master's
// raw TCP relay listener, and `code` selects the room.
struct RoomTarget {
    bool relay = false;
    std::string code;      // 6 chars, upper-case
    std::string password;  // optional room password
    std::string hostport;  // "host" or "host:port" after the '@'
};

enum class TargetKind {
    Direct,   // no '@': ordinary host:port
    Master,   // valid CODE[:PASS]@host:port
    Invalid   // '@' present but code/remainder malformed
};

// Accepts, for example:
//   192.168.1.20:25565                 -> Direct
//   K7P2QA@192.168.1.20:25601          -> Master (public room)
//   k7p2qa:secret@192.168.1.20:25601  -> Master (private room)
// A password may itself contain ':'; only the FIRST ':' in the prefix
// separates the code from the password.
TargetKind classify_target(std::string_view text, RoomTarget* out);

// Room code alphabet: ABCDEFGHJKLMNPQRSTUVWXYZ23456789 (no 0/O/1/I).
bool valid_code(std::string_view code);
std::string normalize_code(std::string_view in);

struct GuestGreeting {
    std::string code;
    std::string password;
};

// Builds the exact "OCHM1 {...}\n" line (TCP framing).
std::string build_guest_greeting(const GuestGreeting& g);

// Parsed OCHR1/OCHP1 reply line (newline already stripped by the caller).
struct Reply {
    bool ok = false;
    bool paired = false;
    bool waiting = false;
    std::string error;  // room_not_found / wrong_password / room_full / ...
};

Reply parse_reply(std::string_view line);

}  // namespace och::net::master

#endif
