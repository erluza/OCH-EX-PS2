#include "net/master_directory.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

#include "net/transport.h"
#include "platform/sys.h"

namespace och::net::master {

namespace {

std::string json_unescape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c != '\\' || i + 1 >= s.size()) {
            out.push_back(c);
            continue;
        }
        const char e = s[++i];
        switch (e) {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            default: out.push_back(e); break;
        }
    }
    return out;
}

// Finds "key" then the ':' and returns the index of the first value byte.
bool value_pos(std::string_view obj, std::string_view key, std::size_t* pos) {
    const std::string pat = "\"" + std::string(key) + "\"";
    std::size_t k = obj.find(pat);
    if (k == std::string_view::npos) return false;
    std::size_t p = k + pat.size();
    while (p < obj.size() && obj[p] != ':') ++p;
    if (p >= obj.size()) return false;
    ++p;
    while (p < obj.size() && (obj[p] == ' ' || obj[p] == '\t')) ++p;
    *pos = p;
    return true;
}

std::string field_string(std::string_view obj, std::string_view key) {
    std::size_t p = 0;
    if (!value_pos(obj, key, &p) || p >= obj.size() || obj[p] != '"') return {};
    ++p;
    std::size_t start = p;
    while (p < obj.size()) {
        if (obj[p] == '\\') { p += 2; continue; }
        if (obj[p] == '"') break;
        ++p;
    }
    return json_unescape(obj.substr(start, p - start));
}

int field_int(std::string_view obj, std::string_view key, int def) {
    std::size_t p = 0;
    if (!value_pos(obj, key, &p) || p >= obj.size()) return def;
    return std::atoi(std::string(obj.substr(p, 16)).c_str());
}

bool field_bool(std::string_view obj, std::string_view key, bool def) {
    std::size_t p = 0;
    if (!value_pos(obj, key, &p) || p >= obj.size()) return def;
    if (obj.compare(p, 4, "true") == 0) return true;
    if (obj.compare(p, 5, "false") == 0) return false;
    return def;
}

// Extracts balanced top-level {...} spans inside the "rooms" array. Room
// objects are flat in V1, but the matcher is string-aware and brace-balanced.
bool extract_room_objects(std::string_view body, std::vector<std::string_view>* objs) {
    const std::size_t rooms_key = body.find("\"rooms\"");
    if (rooms_key == std::string_view::npos) return false;
    std::size_t p = body.find('[', rooms_key);
    if (p == std::string_view::npos) return false;
    const std::size_t array_end = body.find(']', p);
    if (array_end == std::string_view::npos) return false;

    std::size_t i = p + 1;
    while (i < array_end) {
        while (i < array_end && body[i] != '{') ++i;
        if (i >= array_end) break;
        const std::size_t start = i;
        int depth = 0;
        bool in_str = false;
        for (; i < array_end; ++i) {
            const char c = body[i];
            if (in_str) {
                if (c == '\\') { ++i; continue; }
                if (c == '"') in_str = false;
                continue;
            }
            if (c == '"') in_str = true;
            else if (c == '{') ++depth;
            else if (c == '}') {
                --depth;
                if (depth == 0) {
                    objs->push_back(body.substr(start, i - start + 1));
                    ++i;
                    break;
                }
            }
        }
    }
    return true;
}

void split_host_port(const std::string& hostport, std::string* host, int* port) {
    std::string h = hostport;
    const auto scheme = h.find("://");
    if (scheme != std::string::npos) h = h.substr(scheme + 3);
    const auto slash = h.find('/');
    if (slash != std::string::npos) h = h.substr(0, slash);
    *port = 10000;
    // IPv6 bracket form [::1]:port.
    if (!h.empty() && h[0] == '[') {
        const auto close = h.find(']');
        if (close != std::string::npos) {
            *host = h.substr(1, close - 1);
            if (close + 1 < h.size() && h[close + 1] == ':')
                *port = std::atoi(h.c_str() + close + 2);
            return;
        }
    }
    const auto colon = h.rfind(':');
    if (colon == std::string::npos) {
        *host = h;
        return;
    }
    *host = h.substr(0, colon);
    const int pv = std::atoi(h.c_str() + colon + 1);
    if (pv > 0 && pv < 65536) *port = pv;
}

}  // namespace

bool parse_rooms_json(std::string_view body, std::vector<MasterRoomInfo>* out) {
    if (!out) return false;
    out->clear();
    std::vector<std::string_view> objs;
    if (!extract_room_objects(body, &objs)) return false;
    for (std::string_view o : objs) {
        MasterRoomInfo r;
        r.code = field_string(o, "code");
        r.name = field_string(o, "name");
        r.players = field_int(o, "players", 1);
        r.max_players = field_int(o, "maxPlayers", 8);
        r.protocol = field_int(o, "protocol", 47);
        r.platform = field_string(o, "platform");
        r.game_version = field_string(o, "gameVersion");
        r.has_password = field_bool(o, "hasPassword", false);
        if (r.code.size() == 6) out->push_back(std::move(r));
    }
    return true;
}

DirectoryResult fetch_rooms(const std::string& hostport, int timeout_ms) {
    DirectoryResult result;
    std::string host;
    int port = 10000;
    split_host_port(hostport, &host, &port);
    if (host.empty()) {
        result.error = "bad_host";
        return result;
    }

    auto transport = create_default_transport();
    if (!transport) {
        result.error = "no_transport";
        return result;
    }

    NetStatus st = transport->connect(host, static_cast<std::uint16_t>(port));
    if (st != NetStatus::ok) {
        result.error = (st == NetStatus::resolve_failed) ? "resolve_failed"
                                                          : "connect_failed";
        return result;
    }

    const std::string request =
        "GET /api/v1/rooms HTTP/1.1\r\n"
        "Host: " + host + ":" + std::to_string(port) + "\r\n"
        "User-Agent: OCH-EX-PS2-Master/1.0\r\n"
        "Accept: application/json\r\n"
        "Connection: close\r\n\r\n";

    if (transport->send_all(reinterpret_cast<const std::uint8_t*>(request.data()),
                           request.size()) != NetStatus::ok) {
        result.error = "send_failed";
        transport->disconnect();
        return result;
    }

    std::string raw;
    raw.reserve(8192);
    constexpr int kChunk = 1024;
    char buf[kChunk];
    const int max_slices = timeout_ms > 0 ? (timeout_ms + 1) / 2 : 2000;
    int slices = 0;
    bool peer_closed = false;
    while (slices < max_slices && raw.size() < (1u << 20)) {
        RecvResult rr = transport->recv_some(reinterpret_cast<std::uint8_t*>(buf), kChunk);
        if (rr.bytes > 0) {
            raw.append(buf, rr.bytes);
            continue;  // data arrived; do not consume the time budget
        }
        if (rr.status == NetStatus::would_block) {
            sysSleepUs(2000);
            ++slices;
            continue;
        }
        // disconnected / io_error / orderly close.
        peer_closed = true;
        break;
    }
    transport->disconnect();

    const std::size_t head_end = raw.find("\r\n\r\n");
    if (head_end == std::string::npos) {
        result.error = peer_closed ? "bad_response" : "timeout";
        return result;
    }

    // Status code from the first line.
    int status = 0;
    if (raw.compare(0, 5, "HTTP/") == 0) {
        const std::size_t sp = raw.find(' ');
        if (sp != std::string::npos) status = std::atoi(raw.c_str() + sp + 1);
    }
    if (status != 200) {
        result.error = "http_" + std::to_string(status > 0 ? status : 0);
        return result;
    }

    std::string body = raw.substr(head_end + 4);
    // The master always sends Content-Length; honour it if present so any
    // trailing bytes (none with Connection: close) never reach the parser.
    const std::string heads = raw.substr(0, head_end);
    const std::string cl_key = "Content-Length:";
    const std::size_t clp = heads.find(cl_key);
    if (clp != std::string::npos) {
        const int cl = std::atoi(heads.c_str() + clp + cl_key.size());
        if (cl > 0 && static_cast<std::size_t>(cl) < body.size())
            body.resize(static_cast<std::size_t>(cl));
    }

    if (!parse_rooms_json(body, &result.rooms)) {
        result.error = "bad_json";
        return result;
    }
    result.ok = true;
    return result;
}

}  // namespace och::net::master
