#ifndef OCH_EX_NET_MASTER_DIRECTORY_H
#define OCH_EX_NET_MASTER_DIRECTORY_H

#include <string>
#include <string_view>
#include <vector>

// HTTP/1.1 room-directory client for the OCH-EX master server.
//
// V1 uses plain HTTP (LAN / VPS raw TCP). HTTPS/WebSocket for the Render edge
// is a later phase (mbedTLS + WS). The JSON parser here is purpose-specific
// to the flat PublicRoom objects returned by GET /api/v1/rooms so the net
// layer stays free of a general JSON dependency.

namespace och::net::master {

struct MasterRoomInfo {
    std::string code;          // 6 chars
    std::string name;          // display name
    int players = 1;
    int max_players = 8;
    int protocol = 47;
    std::string platform;
    std::string game_version;
    bool has_password = false;
};

struct DirectoryResult {
    bool ok = false;
    // machine-ish error token: resolve_failed, connect_failed, timeout,
    // http_<code>, bad_response, empty
    std::string error;
    std::vector<MasterRoomInfo> rooms;
};

// Parses the body of GET /api/v1/rooms: {"rooms":[ {PublicRoom}, ... ]}.
// Tolerates unknown fields and field order. Exposed for host unit tests.
bool parse_rooms_json(std::string_view body, std::vector<MasterRoomInfo>* out);

// Performs a blocking-ish GET with bounded waits. `hostport` may be
// "192.168.1.20" (default port 10000), "host:10000" or "http://host:port".
// The socket connect uses the platform transport's own bounded connect; the
// response read is additionally capped to ~timeout_ms.
DirectoryResult fetch_rooms(const std::string& hostport, int timeout_ms = 4000);

}  // namespace och::net::master

#endif
