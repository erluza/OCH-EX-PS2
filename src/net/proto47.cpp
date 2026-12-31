#include "net/proto47.h"

#include <string>
#include <utility>
#include <vector>

namespace och::net::proto47 {

namespace {

// Minimal recursive JSON reader for 1.8 chat components. It is intentionally
// allocation-light enough for chat packets and never throws.
struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type{Null};
    bool boolean{false};
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    const JsonValue* find(std::string_view key) const noexcept {
        if (type != Object) return nullptr;
        for (const auto& kv : object)
            if (key == kv.first) return &kv.second;
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : p_(text.data()), end_(text.data() + text.size()) {}

    bool parse(JsonValue& out) {
        skip_ws();
        if (!parse_value(out)) return false;
        skip_ws();
        return p_ == end_;
    }

private:
    const char* p_;
    const char* end_;
    int depth_{0};

    void skip_ws() {
        while (p_ < end_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) ++p_;
    }

    bool consume(char c) {
        if (p_ >= end_ || *p_ != c) return false;
        ++p_;
        return true;
    }

    bool parse_value(JsonValue& out) {
        if (++depth_ > 48 || p_ >= end_) return false;
        skip_ws();
        const char c = *p_;
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') {
            out.type = JsonValue::String;
            return parse_string(out.string);
        }
        if (c == 't' || c == 'f') return parse_bool(out);
        if (c == 'n') return parse_null(out);
        return parse_number(out);
    }

    bool parse_object(JsonValue& out) {
        out.type = JsonValue::Object;
        ++p_;
        skip_ws();
        if (consume('}')) return true;
        for (;;) {
            skip_ws();
            if (p_ >= end_ || *p_ != '"') return false;
            std::string key;
            if (!parse_string(key)) return false;
            skip_ws();
            if (!consume(':')) return false;
            JsonValue value;
            if (!parse_value(value)) return false;
            out.object.emplace_back(std::move(key), std::move(value));
            skip_ws();
            if (consume(',')) continue;
            return consume('}');
        }
    }

    bool parse_array(JsonValue& out) {
        out.type = JsonValue::Array;
        ++p_;
        skip_ws();
        if (consume(']')) return true;
        for (;;) {
            JsonValue value;
            if (!parse_value(value)) return false;
            out.array.push_back(std::move(value));
            skip_ws();
            if (consume(',')) continue;
            return consume(']');
        }
    }

    bool parse_string(std::string& out) {
        if (p_ >= end_ || *p_ != '"') return false;
        ++p_;
        while (p_ < end_) {
            unsigned char c = static_cast<unsigned char>(*p_++);
            if (c == '"') return true;
            if (c == '\\') {
                if (p_ >= end_) return false;
                const char e = *p_++;
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!read_hex4(cp)) return false;
                        if (cp >= 0xD800U && cp <= 0xDBFFU && p_ + 6 <= end_ &&
                            p_[0] == '\\' && p_[1] == 'u') {
                            p_ += 2;
                            unsigned low = 0;
                            if (!read_hex4(low)) return false;
                            if (low >= 0xDC00U && low <= 0xDFFFU)
                                cp = 0x10000U + ((cp - 0xD800U) << 10) + (low - 0xDC00U);
                        }
                        append_utf8(cp, out);
                        break;
                    }
                    default: return false;
                }
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
        return false;
    }

    bool read_hex4(unsigned& value) {
        value = 0;
        if (p_ + 4 > end_) return false;
        for (int i = 0; i < 4; ++i) {
            const char c = *p_++;
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    static void append_utf8(unsigned cp, std::string& out) {
        if (cp < 0x80U) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800U) {
            out.push_back(static_cast<char>(0xC0U | (cp >> 6)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp < 0x10000U) {
            out.push_back(static_cast<char>(0xE0U | (cp >> 12)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (cp >> 18)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        }
    }

    bool parse_bool(JsonValue& out) {
        if (end_ - p_ >= 4 && std::string_view(p_, 4) == "true") {
            p_ += 4; out.type = JsonValue::Bool; out.boolean = true; return true;
        }
        if (end_ - p_ >= 5 && std::string_view(p_, 5) == "false") {
            p_ += 5; out.type = JsonValue::Bool; out.boolean = false; return true;
        }
        return false;
    }

    bool parse_null(JsonValue& out) {
        if (end_ - p_ >= 4 && std::string_view(p_, 4) == "null") {
            p_ += 4; out.type = JsonValue::Null; return true;
        }
        return false;
    }

    bool parse_number(JsonValue& out) {
        const char* start = p_;
        if (p_ < end_ && (*p_ == '-' || *p_ == '+')) ++p_;
        bool any = false;
        while (p_ < end_) {
            const char c = *p_;
            if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' ||
                c == '+' || c == '-') {
                ++p_;
                any = true;
            } else {
                break;
            }
        }
        if (!any) return false;
        out.type = JsonValue::Number;
        out.string.assign(start, static_cast<std::size_t>(p_ - start));
        return true;
    }
};

void collect_visible_text(const JsonValue& value, std::string& out) {
    if (value.type == JsonValue::String) {
        out += value.string;
    } else if (value.type == JsonValue::Array) {
        for (const JsonValue& child : value.array) collect_visible_text(child, out);
    } else if (value.type == JsonValue::Object) {
        if (const JsonValue* text = value.find("text"))
            if (text->type == JsonValue::String) out += text->string;
        if (const JsonValue* extra = value.find("extra"))
            if (extra->type == JsonValue::Array)
                for (const JsonValue& child : extra->array) collect_visible_text(child, out);
    }
}

std::string component_plain(const JsonValue& value);

std::string format_translation_template(std::string_view templ,
                                        const JsonValue* with) {
    std::string out;
    std::size_t sequential = 0;
    for (std::size_t i = 0; i < templ.size(); ++i) {
        const char c = templ[i];
        if (c != '%' || i + 1 >= templ.size()) {
            out.push_back(c);
            continue;
        }

        std::size_t arg = sequential++;
        std::size_t j = i + 1;
        if (templ[j] >= '1' && templ[j] <= '9') {
            arg = static_cast<std::size_t>(templ[j] - '1');
            ++j;
            if (j < templ.size() && templ[j] == '$') ++j;
        }

        if (j < templ.size() && templ[j] == 's') {
            ++j;
            if (with != nullptr && with->type == JsonValue::Array &&
                arg < with->array.size()) {
                out += component_plain(with->array[arg]);
            }
            i = j - 1;
        } else {
            out.push_back('%');
        }
    }
    return out;
}

const char* english_translation(std::string_view key) {
    // Only keys commonly emitted by a vanilla/Paper 1.8 server are listed.
    // Player chat is the hot path; death messages are included because this
    // client currently has no server language resource pipeline.
    if (key == "chat.type.text") return "<%1$s> %2$s";
    if (key == "chat.type.announcement") return "[%1$s] %2$s";
    if (key == "chat.type.emote") return "* %1$s %2$s";
    if (key == "death.attack.player") return "%1$s was slain by %2$s";
    if (key == "death.attack.player.item") return "%1$s was slain by %2$s using %3$s";
    if (key == "death.attack.mob") return "%1$s was slain by %2$s";
    if (key == "death.attack.arrow") return "%1$s was shot by %2$s";
    if (key == "death.attack.arrow.item") return "%1$s was shot by %2$s using %3$s";
    if (key == "death.attack.fireball") return "%1$s was fireballed by %2$s";
    if (key == "death.attack.explosion.player") return "%1$s was blown up by %2$s";
    if (key == "death.attack.explosion") return "%1$s blew up";
    if (key == "death.attack.fall") return "%1$s fell from a high place";
    if (key == "death.attack.drown") return "%1$s drowned";
    if (key == "death.attack.lava") return "%1$s tried to swim in lava";
    if (key == "death.attack.lava.player") return "%1$s tried to swim in lava to escape %2$s";
    if (key == "death.attack.inFire") return "%1$s walked into fire";
    if (key == "death.attack.onFire") return "%1$s burned to death";
    if (key == "death.attack.lightningBolt") return "%1$s was struck by lightning";
    if (key == "death.attack.magic") return "%1$s was killed by magic";
    if (key == "death.attack.starve") return "%1$s starved to death";
    if (key == "death.attack.suffocation") return "%1$s suffocated in a wall";
    if (key == "death.attack.cactus") return "%1$s was pricked to death";
    if (key == "death.attack.outOfWorld") return "%1$s fell out of the world";
    if (key == "death.attack.generic") return "%1$s died";
    return nullptr;
}

std::string component_plain(const JsonValue& value) {
    if (value.type == JsonValue::String) return value.string;
    if (value.type == JsonValue::Array) {
        std::string out;
        for (const JsonValue& child : value.array) collect_visible_text(child, out);
        return out;
    }
    if (value.type != JsonValue::Object) return {};

    const JsonValue* translate = value.find("translate");
    if (translate != nullptr && translate->type == JsonValue::String) {
        const JsonValue* with = value.find("with");
        if (const char* templ = english_translation(translate->string))
            return format_translation_template(templ, with);

        std::string out;
        collect_visible_text(value, out);
        if (with != nullptr && with->type == JsonValue::Array) {
            for (const JsonValue& arg : with->array) {
                if (!out.empty()) out.push_back(' ');
                out += component_plain(arg);
            }
        }
        if (out.empty()) out = translate->string;
        return out;
    }

    std::string out;
    collect_visible_text(value, out);
    return out;
}

}  // namespace

static void strip_section_codes(std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC2U && i + 1 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0xA7U) {
            // UTF-8 section sign '§' (U+00A7) used by legacy formatting.
            i += 2;
            if (i < s.size()) ++i;  // skip format code byte
            continue;
        }
        if (c == 0xA7U) {
            if (i + 1 < s.size()) ++i;
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    s.swap(out);
}

std::string chat_json_to_plain(std::string_view json) noexcept {
    JsonValue root;
    JsonParser parser(json);
    if (!parser.parse(root)) {
        // Some servers/proxies may send plain text despite the 1.8 JSON type.
        std::string fallback(json);
        strip_section_codes(fallback);
        return fallback;
    }
    std::string plain = component_plain(root);
    strip_section_codes(plain);
    return plain;
}

std::vector<std::uint8_t> encode_handshake(const HandshakePacket& pkt) {
    ByteWriter w(64U);
    w.write_varint(pkt.protocol_version);
    (void)w.write_string(pkt.server_address, 255U);
    w.write_u16(pkt.server_port);
    w.write_varint(static_cast<std::int32_t>(pkt.next_state));
    return frame_packet(static_cast<std::int32_t>(ServerboundId::handshake), w);
}

std::vector<std::uint8_t> encode_status_request() {
    ByteWriter w;
    return frame_packet(static_cast<std::int32_t>(ServerboundId::status_request), w);
}

std::vector<std::uint8_t> encode_status_ping(std::int64_t payload) {
    ByteWriter w(8U);
    w.write_i64(payload);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::status_ping), w);
}

std::vector<std::uint8_t> encode_login_start(std::string_view username) {
    ByteWriter w(24U);
    (void)w.write_string(username, 16U);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::login_start), w);
}

std::vector<std::uint8_t> encode_keep_alive(std::int32_t keep_alive_id) {
    ByteWriter w(5U);
    w.write_varint(keep_alive_id);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_keep_alive), w);
}

std::vector<std::uint8_t> encode_chat(std::string_view message) {
    // Java limits chat to 100 characters, not bytes: truncate on a
    // UTF-8 character boundary so multibyte messages survive intact
    // instead of failing write_string's byte cap and sending nothing.
    std::size_t bytes = 0;
    for (std::size_t chars = 0; chars < 100U && bytes < message.size(); ++chars) {
        const auto lead = static_cast<unsigned char>(message[bytes]);
        const std::size_t len = (lead & 0x80U) == 0U ? 1U : (lead & 0xE0U) == 0xC0U ? 2U
                                : (lead & 0xF0U) == 0xE0U ? 3U : (lead & 0xF8U) == 0xF0U ? 4U : 1U;
        if (bytes + len > message.size()) break;
        bytes += len;
    }
    ByteWriter w(bytes + 4U);
    (void)w.write_string(message.substr(0, bytes), 100U * 4U);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_chat), w);
}

std::vector<std::uint8_t> encode_player_pos_look(const PlayerPosLookPacket& pkt) {
    ByteWriter w(33U);
    w.write_f64(pkt.x);
    w.write_f64(pkt.y);
    w.write_f64(pkt.z);
    w.write_f32(pkt.yaw);
    w.write_f32(pkt.pitch);
    w.write_bool(pkt.on_ground);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_pos_and_look), w);
}

std::vector<std::uint8_t> encode_client_settings(const ClientSettingsPacket& pkt) {
    ByteWriter w(24U);
    (void)w.write_string(pkt.locale, 16U);
    w.write_i8(pkt.view_distance);
    w.write_i8(pkt.chat_mode);
    w.write_bool(pkt.chat_colors);
    w.write_u8(pkt.displayed_skin_parts);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_client_settings), w);
}

std::vector<std::uint8_t> encode_client_status(const ClientStatusPacket& pkt) {
    ByteWriter w(8U);
    w.write_varint(pkt.action);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_client_status), w);
}

namespace {

// Writes a Protocol-47 Slot: i16 id (-1 empty); otherwise u8 count, i16
// damage and a 0 byte terminating the optional NBT compound.
void write_slot_18(ByteWriter& w, const SlotData& slot) {
    w.write_i16(slot.block_id);
    if (slot.block_id >= 0) {
        w.write_u8(slot.count);
        w.write_i16(static_cast<std::int16_t>(slot.damage));
        w.write_u8(0);  // TAG_End: no NBT
    }
}

}  // namespace

std::vector<std::uint8_t> encode_player_digging(const PlayerDiggingPacket& pkt) {
    ByteWriter w(14U);
    w.write_varint(static_cast<std::int32_t>(pkt.status));
    w.write_block_pos(pkt.pos);
    w.write_u8(pkt.face);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_player_digging), w);
}

std::vector<std::uint8_t> encode_block_placement(const BlockPlacementPacket& pkt) {
    ByteWriter w(40U);
    w.write_block_pos(pkt.pos);
    w.write_u8(pkt.face);
    write_slot_18(w, pkt.held);
    w.write_u8(pkt.cursor_x);
    w.write_u8(pkt.cursor_y);
    w.write_u8(pkt.cursor_z);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_block_placement), w);
}

ReadResult<std::string> decode_status_response(ByteReader& r) noexcept {
    return r.read_string();
}

ReadResult<std::int64_t> decode_status_pong(ByteReader& r) noexcept {
    return r.read_i64();
}

ReadResult<LoginSuccessPacket> decode_login_success(ByteReader& r) noexcept {
    LoginSuccessPacket pkt{};
    const auto uuid_res = r.read_string(36U);
    if (!uuid_res.ok()) {
        return {pkt, uuid_res.error};
    }
    const auto user_res = r.read_string(16U);
    if (!user_res.ok()) {
        return {pkt, user_res.error};
    }
    pkt.uuid = uuid_res.value;
    pkt.username = user_res.value;
    return {std::move(pkt), WireError::ok};
}

ReadResult<std::int32_t> decode_set_compression(ByteReader& r) noexcept {
    return r.read_varint();
}

ReadResult<std::int32_t> decode_keep_alive(ByteReader& r) noexcept {
    return r.read_varint();
}

ReadResult<JoinGamePacket> decode_join_game(ByteReader& r) noexcept {
    JoinGamePacket pkt{};
    const auto eid = r.read_i32();
    if (!eid.ok()) return {pkt, eid.error};
    const auto gm = r.read_u8();
    if (!gm.ok()) return {pkt, gm.error};
    const auto dim = r.read_i8();
    if (!dim.ok()) return {pkt, dim.error};
    const auto diff = r.read_u8();
    if (!diff.ok()) return {pkt, diff.error};
    const auto maxp = r.read_u8();
    if (!maxp.ok()) return {pkt, maxp.error};
    const auto ltype = r.read_string(16U);
    if (!ltype.ok()) return {pkt, ltype.error};
    const auto dbg = r.read_bool();
    if (!dbg.ok()) return {pkt, dbg.error};

    pkt.entity_id = eid.value;
    pkt.gamemode = gm.value;
    pkt.dimension = dim.value;
    pkt.difficulty = diff.value;
    pkt.max_players = maxp.value;
    pkt.level_type = ltype.value;
    pkt.reduced_debug_info = dbg.value;
    return {std::move(pkt), WireError::ok};
}

ReadResult<std::string> decode_chat(ByteReader& r) noexcept {
    return r.read_string();
}

ReadResult<UpdateHealthPacket> decode_update_health(ByteReader& r) noexcept {
    UpdateHealthPacket pkt{};
    const auto health = r.read_f32();
    if (!health.ok()) return {pkt, health.error};
    const auto food = r.read_varint();
    if (!food.ok()) return {pkt, food.error};
    const auto saturation = r.read_f32();
    if (!saturation.ok()) return {pkt, saturation.error};
    pkt.health = health.value;
    pkt.food = food.value;
    pkt.saturation = saturation.value;
    return {pkt, WireError::ok};
}

ReadResult<RespawnPacket> decode_respawn(ByteReader& r) noexcept {
    RespawnPacket pkt{};
    const auto dimension = r.read_i32();
    if (!dimension.ok()) return {pkt, dimension.error};
    const auto difficulty = r.read_u8();
    if (!difficulty.ok()) return {pkt, difficulty.error};
    const auto gamemode = r.read_u8();
    if (!gamemode.ok()) return {pkt, gamemode.error};
    const auto level_type = r.read_string(32U);
    if (!level_type.ok()) return {pkt, level_type.error};
    pkt.dimension = dimension.value;
    pkt.difficulty = difficulty.value;
    pkt.gamemode = gamemode.value;
    pkt.level_type = level_type.value;
    return {std::move(pkt), WireError::ok};
}

ReadResult<BlockPos> decode_spawn_position(ByteReader& r) noexcept {
    return r.read_block_pos();
}

ReadResult<PlayerPosLookPacket> decode_clientbound_pos_look(ByteReader& r) noexcept {
    PlayerPosLookPacket pkt{};
    const auto x = r.read_f64();
    if (!x.ok()) return {pkt, x.error};
    const auto y = r.read_f64();
    if (!y.ok()) return {pkt, y.error};
    const auto z = r.read_f64();
    if (!z.ok()) return {pkt, z.error};
    const auto yaw = r.read_f32();
    if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_f32();
    if (!pitch.ok()) return {pkt, pitch.error};
    const auto flags = r.read_u8();
    if (!flags.ok()) return {pkt, flags.error};

    pkt.x = x.value;
    pkt.y = y.value;
    pkt.z = z.value;
    pkt.yaw = yaw.value;
    pkt.pitch = pitch.value;
    pkt.flags = flags.value;
    return {pkt, WireError::ok};
}

ReadResult<BlockChangePacket> decode_block_change(ByteReader& r) noexcept {
    BlockChangePacket pkt{};
    const auto pos = r.read_block_pos();
    if (!pos.ok()) return {pkt, pos.error};
    const auto state = r.read_varint();
    if (!state.ok()) return {pkt, state.error};
    pkt.pos = pos.value;
    pkt.block_state_id = state.value;
    return {pkt, WireError::ok};
}

}  // namespace och::net::proto47
