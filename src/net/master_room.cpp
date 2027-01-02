#include "net/master_room.h"

#include <cctype>
#include <string>

namespace och::net::master {

namespace {

std::string trim_copy(std::string_view sv) {
    std::size_t a = 0, b = sv.size();
    while (a < b && std::isspace(static_cast<unsigned char>(sv[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(sv[b - 1]))) --b;
    return std::string(sv.substr(a, b - a));
}

void json_escape_append(std::string& out, std::string_view s) {
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    static const char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xF]);
                    out.push_back(hex[c & 0xF]);
                } else {
                    out.push_back(c);
                }
        }
    }
}

// Locates `"key"` then the colon and returns the index of the first value byte
// (after optional whitespace). Tolerates the compact server output.
bool find_value_pos(std::string_view body, std::string_view key, std::size_t* pos) {
    const std::string pat = "\"" + std::string(key) + "\"";
    std::size_t k = body.find(pat);
    if (k == std::string_view::npos) return false;
    std::size_t p = k + pat.size();
    while (p < body.size() && body[p] != ':') ++p;
    if (p >= body.size()) return false;
    ++p;  // skip ':'
    while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) ++p;
    *pos = p;
    return true;
}

bool json_bool(std::string_view body, std::string_view key, bool def) {
    std::size_t p = 0;
    if (!find_value_pos(body, key, &p)) return def;
    if (body.compare(p, 4, "true") == 0) return true;
    if (body.compare(p, 5, "false") == 0) return false;
    return def;
}

std::string json_string(std::string_view body, std::string_view key) {
    std::size_t p = 0;
    if (!find_value_pos(body, key, &p) || p >= body.size() || body[p] != '"') return {};
    ++p;
    std::string out;
    while (p < body.size() && body[p] != '"') {
        const char c = body[p++];
        if (c == '\\' && p < body.size()) {
            const char e = body[p++];
            switch (e) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                // \uXXXX is not expected in error/state fields; copy 'u' text
                // literally rather than risk a platform-specific conversion.
                default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace

std::string normalize_code(std::string_view in) {
    std::string out = trim_copy(in);
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

bool valid_code(std::string_view code) {
    if (code.size() != 6) return false;
    static const char* kAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (char c : code) {
        const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        bool ok = false;
        for (const char* p = kAlphabet; *p; ++p) {
            if (*p == u) { ok = true; break; }
        }
        if (!ok) return false;
    }
    return true;
}

TargetKind classify_target(std::string_view text, RoomTarget* out) {
    if (out) *out = RoomTarget{};
    const std::string s = trim_copy(text);

    const std::size_t at = s.find('@');
    if (at == std::string::npos) {
        if (out) {
            out->relay = false;
            out->hostport = s;
        }
        return TargetKind::Direct;
    }

    const std::string prefix = s.substr(0, at);
    const std::string remainder = trim_copy(std::string_view(s).substr(at + 1));
    if (remainder.empty()) return TargetKind::Invalid;

    std::string code = prefix;
    std::string password;
    const std::size_t colon = prefix.find(':');
    if (colon != std::string::npos) {
        code = prefix.substr(0, colon);
        password = prefix.substr(colon + 1);  // may contain further ':'
    }
    code = normalize_code(code);
    if (!valid_code(code)) return TargetKind::Invalid;

    if (out) {
        out->relay = true;
        out->code = code;
        out->password = password;
        out->hostport = remainder;
    }
    return TargetKind::Master;
}

std::string build_guest_greeting(const GuestGreeting& g) {
    std::string line = "OCHM1 {\"v\":1,\"role\":\"guest\",\"code\":\"";
    line += g.code;
    line += '"';
    if (!g.password.empty()) {
        line += ",\"password\":\"";
        json_escape_append(line, g.password);
        line += '"';
    }
    line += "}\n";
    return line;
}

Reply parse_reply(std::string_view line) {
    Reply r;
    // Drop an optional prefix token ("OCHR1"/"OCHP1").
    std::string_view body = line;
    const std::size_t sp = line.find(' ');
    if (sp != std::string_view::npos && sp <= 8) body = line.substr(sp + 1);

    r.ok = json_bool(body, "ok", false);
    const std::string state = json_string(body, "state");
    r.paired = (state == "paired");
    r.waiting = (state == "waiting");
    r.error = json_string(body, "error");
    // A paired success always carries ok:true.
    if (r.paired) r.ok = true;
    return r;
}

}  // namespace och::net::master
