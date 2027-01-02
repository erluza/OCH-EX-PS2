#include "net/proto47.h"

#include <cmath>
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
        bool ok = false;
        skip_ws();
        const char c = *p_;
        if (c == '{') ok = parse_object(out);
        else if (c == '[') ok = parse_array(out);
        else if (c == '"') {
            out.type = JsonValue::String;
            ok = parse_string(out.string);
        } else if (c == 't' || c == 'f') ok = parse_bool(out);
        else if (c == 'n') ok = parse_null(out);
        else ok = parse_number(out);
        --depth_;
        return ok;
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
            // i += 2 lands on the format-code byte; the loop's ++i then
            // steps past it (an extra ++i here would eat the next char).
            i += 2;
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

std::vector<std::uint8_t> encode_held_item_change(std::int16_t slot) {
    ByteWriter w(4U);
    w.write_i16(slot);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_held_item_change), w);
}

std::vector<std::uint8_t> encode_close_window(std::uint8_t window_id) {
    ByteWriter w(2U);
    w.write_u8(window_id);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_close_window), w);
}

std::vector<std::uint8_t> encode_confirm_transaction(const ConfirmTransactionPacket& pkt) {
    ByteWriter w(8U);
    w.write_u8(pkt.window_id);
    w.write_i16(pkt.action_id);
    w.write_bool(pkt.accepted);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_confirm_transaction), w);
}

std::vector<std::uint8_t> encode_click_window(const ClickWindowPacket& pkt) {
    ByteWriter w(24U);
    w.write_u8(pkt.window_id);
    w.write_i16(pkt.slot);
    w.write_u8(pkt.button);
    w.write_i16(pkt.action_id);
    w.write_u8(pkt.mode);
    write_slot_18(w, pkt.clicked);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_click_window), w);
}

std::vector<std::uint8_t> encode_enchant_item(std::uint8_t window_id, std::uint8_t option) {
    ByteWriter w(4U);
    w.write_u8(window_id);
    w.write_u8(option);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_enchant_item), w);
}

std::vector<std::uint8_t> encode_custom_payload(std::string_view channel,
                                                const std::vector<std::uint8_t>& data) {
    ByteWriter w(channel.size() + data.size() + 8U);
    w.write_string(channel);
    if (!data.empty()) w.write_bytes(data.data(), data.size());
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_custom_payload), w);
}

std::vector<std::uint8_t> encode_plugin_message_string(std::string_view channel,
                                                        std::string_view value) {
    ByteWriter payload(64U);
    payload.write_string(value);
    return encode_custom_payload(channel, payload.buffer());
}

std::vector<std::uint8_t> encode_plugin_message_two_ints(std::string_view channel,
                                                         std::int32_t a,
                                                         std::int32_t b) {
    ByteWriter payload(8U);
    payload.write_i32(a);
    payload.write_i32(b);
    return encode_custom_payload(channel, payload.buffer());
}

std::vector<std::uint8_t> encode_plugin_message_int(std::string_view channel,
                                                    std::int32_t value) {
    ByteWriter payload(4U);
    payload.write_i32(value);
    return encode_custom_payload(channel, payload.buffer());
}

std::vector<std::uint8_t> encode_entity_action(std::int32_t entity_id, std::int32_t action, std::int32_t aux_data) {
    ByteWriter w(16U);
    w.write_varint(entity_id);
    w.write_varint(action);
    w.write_varint(aux_data);
    return frame_packet(static_cast<std::int32_t>(ServerboundId::play_entity_action), w);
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
    // A NaN/Inf teleport would poison the local player pose permanently;
    // fail the packet instead (the session then closes cleanly).
    if (!std::isfinite(x.value) || !std::isfinite(y.value) ||
        !std::isfinite(z.value) || !std::isfinite(yaw.value) ||
        !std::isfinite(pitch.value)) {
        return {pkt, WireError::invalid_length};
    }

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

ReadResult<MultiBlockChangePacket> decode_multi_block_change(ByteReader& r) noexcept {
    MultiBlockChangePacket pkt{};
    const auto cx = r.read_varint(); if (!cx.ok()) return {pkt, cx.error};
    const auto cz = r.read_varint(); if (!cz.ok()) return {pkt, cz.error};
    const auto count = r.read_varint(); if (!count.ok()) return {pkt, count.error};
    if (count.value < 0 || count.value > 4096) return {pkt, WireError::invalid_length};
    pkt.chunk_x = cx.value;
    pkt.chunk_z = cz.value;
    pkt.records.reserve(static_cast<std::size_t>(count.value));
    for (std::int32_t i = 0; i < count.value; ++i) {
        const auto xz = r.read_u8(); if (!xz.ok()) return {pkt, xz.error};
        const auto y = r.read_u8(); if (!y.ok()) return {pkt, y.error};
        const auto state = r.read_varint(); if (!state.ok()) return {pkt, state.error};
        MultiBlockChangePacket::Record rec;
        rec.xz = xz.value;
        rec.y = y.value;
        rec.block_state_id = state.value;
        pkt.records.push_back(rec);
    }
    return {std::move(pkt), WireError::ok};
}

namespace {

WireError skip_nbt_payload(ByteReader& r, std::uint8_t type, int depth) {
    if (depth > 32) return WireError::invalid_length;
    switch (type) {
        case 0: return WireError::ok;
        case 1: { auto v = r.read_u8(); return v.ok() ? WireError::ok : v.error; }
        case 2: { auto v = r.read_i16(); return v.ok() ? WireError::ok : v.error; }
        case 3: { auto v = r.read_i32(); return v.ok() ? WireError::ok : v.error; }
        case 4: { auto v = r.read_i64(); return v.ok() ? WireError::ok : v.error; }
        case 5: { auto v = r.read_f32(); return v.ok() ? WireError::ok : v.error; }
        case 6: { auto v = r.read_f64(); return v.ok() ? WireError::ok : v.error; }
        case 7: {
            const auto len = r.read_i32();
            if (!len.ok() || len.value < 0) return len.ok() ? WireError::invalid_length : len.error;
            {
                std::uint8_t tmp[256];
                std::size_t left = static_cast<std::size_t>(len.value);
                while (left > 0) { std::size_t n = left > sizeof(tmp) ? sizeof(tmp) : left; WireError e = r.read_bytes(tmp, n); if (e != WireError::ok) return e; left -= n; }
                return WireError::ok;
            }
        }
        case 8: {
            const auto s = r.read_string(32767U);
            return s.ok() ? WireError::ok : s.error;
        }
        case 9: {
            const auto elem = r.read_u8();
            if (!elem.ok()) return elem.error;
            const auto len = r.read_i32();
            if (!len.ok() || len.value < 0) return len.ok() ? WireError::invalid_length : len.error;
            for (std::int32_t i = 0; i < len.value; ++i) {
                const WireError e = skip_nbt_payload(r, elem.value, depth + 1);
                if (e != WireError::ok) return e;
            }
            return WireError::ok;
        }
        case 10: {
            for (;;) {
                const auto t = r.read_u8();
                if (!t.ok()) return t.error;
                if (t.value == 0) return WireError::ok;
                const auto name_len = r.read_u16();
                if (!name_len.ok()) return name_len.error;
                {
                std::uint8_t tmp[256]; std::size_t left = name_len.value;
                while (left > 0) { std::size_t n = left > sizeof(tmp) ? sizeof(tmp) : left; WireError e = r.read_bytes(tmp, n); if (e != WireError::ok) return e; left -= n; }
            }
                const WireError e = skip_nbt_payload(r, t.value, depth + 1);
                if (e != WireError::ok) return e;
            }
        }
        case 11: {
            const auto len = r.read_i32();
            if (!len.ok() || len.value < 0) return len.ok() ? WireError::invalid_length : len.error;
            {
                std::uint8_t tmp[256];
                std::size_t left = static_cast<std::size_t>(len.value) * 4U;
                while (left > 0) { std::size_t n = left > sizeof(tmp) ? sizeof(tmp) : left; WireError e = r.read_bytes(tmp, n); if (e != WireError::ok) return e; left -= n; }
                return WireError::ok;
            }
        }
        default:
            return WireError::invalid_length;
    }
}

WireError skip_nbt_named_compound(ByteReader& r) {
    const auto type = r.read_u8();
    if (!type.ok()) return type.error;
    if (type.value == 0) return WireError::ok; // TAG_End, no root
    const auto name_len = r.read_u16();
    if (!name_len.ok()) return name_len.error;
    {
                std::uint8_t tmp[256]; std::size_t left = name_len.value;
                while (left > 0) { std::size_t n = left > sizeof(tmp) ? sizeof(tmp) : left; WireError e = r.read_bytes(tmp, n); if (e != WireError::ok) return e; left -= n; }
            }
    if (type.value != 10) return skip_nbt_payload(r, type.value, 1);
    return skip_nbt_payload(r, 10, 1);
}

}  // namespace

ReadResult<SlotData> decode_slot(ByteReader& r) noexcept {
    SlotData slot{};
    const auto id = r.read_i16();
    if (!id.ok()) return {slot, id.error};
    slot.block_id = id.value;
    if (slot.block_id < 0) return {slot, WireError::ok};
    const auto count = r.read_u8();
    if (!count.ok()) return {slot, count.error};
    const auto damage = r.read_u16();
    if (!damage.ok()) return {slot, damage.error};
    slot.count = count.value;
    slot.damage = damage.value;
    // 1.8 uses a NBT byte; 0 = no NBT, otherwise a named compound follows.
    const WireError nbt = skip_nbt_named_compound(r);
    if (nbt != WireError::ok) return {slot, nbt};
    return {slot, WireError::ok};
}

ReadResult<TimeUpdatePacket> decode_time_update(ByteReader& r) noexcept {
    TimeUpdatePacket pkt{};
    const auto age = r.read_i64();
    if (!age.ok()) return {pkt, age.error};
    const auto time = r.read_i64();
    if (!time.ok()) return {pkt, time.error};
    pkt.world_age = age.value;
    pkt.time_of_day = time.value;
    return {pkt, WireError::ok};
}

ReadResult<SetExperiencePacket> decode_set_experience(ByteReader& r) noexcept {
    SetExperiencePacket pkt{};
    const auto bar = r.read_f32();
    if (!bar.ok()) return {pkt, bar.error};
    const auto level = r.read_varint();
    if (!level.ok()) return {pkt, level.error};
    const auto total = r.read_varint();
    if (!total.ok()) return {pkt, total.error};
    pkt.bar = bar.value;
    pkt.level = level.value;
    pkt.total = total.value;
    return {pkt, WireError::ok};
}

ReadResult<ChangeGameStatePacket> decode_change_game_state(ByteReader& r) noexcept {
    ChangeGameStatePacket pkt{};
    const auto reason = r.read_u8(); if (!reason.ok()) return {pkt, reason.error};
    const auto value = r.read_f32(); if (!value.ok()) return {pkt, value.error};
    pkt.reason = reason.value;
    pkt.value = value.value;
    return {pkt, WireError::ok};
}

ReadResult<WindowItemsPacket> decode_window_items(ByteReader& r) noexcept {
    WindowItemsPacket pkt{};
    const auto wid = r.read_u8();
    if (!wid.ok()) return {pkt, wid.error};
    const auto count = r.read_i16();
    if (!count.ok()) return {pkt, count.error};
    if (count.value < 0) return {pkt, WireError::invalid_length};
    pkt.window_id = wid.value;
    pkt.slots.resize(static_cast<std::size_t>(count.value));
    for (std::int16_t i = 0; i < count.value; ++i) {
        const auto slot = decode_slot(r);
        if (!slot.ok()) return {pkt, slot.error};
        pkt.slots[static_cast<std::size_t>(i)] = slot.value;
    }
    return {std::move(pkt), WireError::ok};
}

ReadResult<SetSlotPacket> decode_set_slot(ByteReader& r) noexcept {
    SetSlotPacket pkt{};
    const auto wid = r.read_u8();
    if (!wid.ok()) return {pkt, wid.error};
    const auto slot_id = r.read_i16();
    if (!slot_id.ok()) return {pkt, slot_id.error};
    const auto data = decode_slot(r);
    if (!data.ok()) return {pkt, data.error};
    pkt.window_id = wid.value;
    pkt.slot = slot_id.value;
    pkt.data = data.value;
    return {pkt, WireError::ok};
}

ReadResult<PlayerAbilitiesPacket> decode_player_abilities(ByteReader& r) noexcept {
    PlayerAbilitiesPacket pkt{};
    const auto flags = r.read_u8();
    if (!flags.ok()) return {pkt, flags.error};
    const auto fly = r.read_f32();
    if (!fly.ok()) return {pkt, fly.error};
    const auto walk = r.read_f32();
    if (!walk.ok()) return {pkt, walk.error};
    pkt.flags = flags.value;
    pkt.fly_speed = fly.value;
    pkt.walk_speed = walk.value;
    return {pkt, WireError::ok};
}

ReadResult<ConfirmTransactionPacket> decode_confirm_transaction(ByteReader& r) noexcept {
    ConfirmTransactionPacket pkt{};
    const auto wid = r.read_u8();
    if (!wid.ok()) return {pkt, wid.error};
    const auto action = r.read_i16();
    if (!action.ok()) return {pkt, action.error};
    const auto accepted = r.read_bool();
    if (!accepted.ok()) return {pkt, accepted.error};
    pkt.window_id = wid.value;
    pkt.action_id = action.value;
    pkt.accepted = accepted.value;
    return {pkt, WireError::ok};
}

ReadResult<CustomPayloadPacket> decode_custom_payload(ByteReader& r) noexcept {
    CustomPayloadPacket pkt{};
    const auto channel = r.read_string();
    if (!channel.ok()) return {pkt, channel.error};
    pkt.channel = channel.value;
    const std::size_t rem = r.remaining();
    if (rem > 0) {
        pkt.data.resize(rem);
        const WireError err = r.read_bytes(pkt.data.data(), rem);
        if (err != WireError::ok) return {pkt, err};
    }
    return {pkt, WireError::ok};
}

ReadResult<TradeListPacket> decode_trade_list(ByteReader& r) noexcept {
    TradeListPacket pkt{};
    const auto wid = r.read_i32();
    if (!wid.ok()) return {pkt, wid.error};
    pkt.window_id = wid.value;
    const auto size = r.read_u8();
    if (!size.ok()) return {pkt, size.error};
    pkt.trades.clear();
    pkt.trades.reserve(size.value);
    for (std::uint8_t i = 0; i < size.value; ++i) {
        TradeOffer t{};
        const auto in1 = decode_slot(r); if (!in1.ok()) return {pkt, in1.error}; t.input1 = in1.value;
        const auto out = decode_slot(r); if (!out.ok()) return {pkt, out.error}; t.output = out.value;
        const auto has2 = r.read_bool(); if (!has2.ok()) return {pkt, has2.error}; t.has_second = has2.value;
        if (t.has_second) {
            const auto in2 = decode_slot(r); if (!in2.ok()) return {pkt, in2.error}; t.input2 = in2.value;
        }
        const auto dis = r.read_bool(); if (!dis.ok()) return {pkt, dis.error}; t.disabled = dis.value;
        const auto uses = r.read_i32(); if (!uses.ok()) return {pkt, uses.error}; t.uses = uses.value;
        const auto maxUses = r.read_i32(); if (!maxUses.ok()) return {pkt, maxUses.error}; t.max_uses = maxUses.value;
        pkt.trades.push_back(t);
    }
    return {pkt, WireError::ok};
}

ReadResult<OpenWindowPacket> decode_open_window(ByteReader& r) noexcept {
    OpenWindowPacket pkt{};
    const auto wid = r.read_u8(); if (!wid.ok()) return {pkt, wid.error};
    const auto type = r.read_string(32U); if (!type.ok()) return {pkt, type.error};
    const auto title = r.read_string(32767U); if (!title.ok()) return {pkt, title.error};
    const auto slots = r.read_u8(); if (!slots.ok()) return {pkt, slots.error};
    pkt.window_id = wid.value;
    pkt.type = type.value;
    pkt.title = chat_json_to_plain(title.value);
    pkt.slot_count = slots.value;
    // EntityHorse has extra entityId int; ignore remaining bytes if any.
    if (type.value == "EntityHorse") {
        const auto eid = r.read_i32(); (void)eid;
    }
    return {pkt, WireError::ok};
}

ReadResult<CloseWindowPacket> decode_close_window(ByteReader& r) noexcept {
    CloseWindowPacket pkt{};
    const auto wid = r.read_u8(); if (!wid.ok()) return {pkt, wid.error};
    pkt.window_id = wid.value;
    return {pkt, WireError::ok};
}

ReadResult<WindowPropertyPacket> decode_window_property(ByteReader& r) noexcept {
    WindowPropertyPacket pkt{};
    const auto wid = r.read_u8(); if (!wid.ok()) return {pkt, wid.error};
    const auto prop = r.read_i16(); if (!prop.ok()) return {pkt, prop.error};
    const auto val = r.read_i16(); if (!val.ok()) return {pkt, val.error};
    pkt.window_id = wid.value;
    pkt.property = prop.value;
    pkt.value = val.value;
    return {pkt, WireError::ok};
}

ReadResult<HeldItemChangePacket> decode_held_item_change(ByteReader& r) noexcept {
    HeldItemChangePacket pkt{};
    const auto slot = r.read_u8();
    if (!slot.ok()) return {pkt, slot.error};
    pkt.slot = slot.value;
    return {pkt, WireError::ok};
}

namespace {

WireError skip_entity_metadata(ByteReader& r) {
    for (int i = 0; i < 64; ++i) {
        const auto b = r.read_u8();
        if (!b.ok()) return b.error;
        if (b.value == 0x7F) return WireError::ok;
        const std::uint8_t type = static_cast<std::uint8_t>((b.value >> 5) & 0x07);
        switch (type) {
            case 0: { auto v = r.read_u8(); if (!v.ok()) return v.error; break; }
            case 1: { auto v = r.read_i16(); if (!v.ok()) return v.error; break; }
            case 2: { auto v = r.read_i32(); if (!v.ok()) return v.error; break; }
            case 3: { auto v = r.read_f32(); if (!v.ok()) return v.error; break; }
            case 4: { auto v = r.read_string(32767U); if (!v.ok()) return v.error; break; }
            case 5: { auto v = decode_slot(r); if (!v.ok()) return v.error; break; }
            case 6: { // BlockPos: int,int,int
                auto x = r.read_i32(); if (!x.ok()) return x.error;
                auto y = r.read_i32(); if (!y.ok()) return y.error;
                auto z = r.read_i32(); if (!z.ok()) return z.error;
                break;
            }
            case 7: { // float,float,float
                auto x = r.read_f32(); if (!x.ok()) return x.error;
                auto y = r.read_f32(); if (!y.ok()) return y.error;
                auto z = r.read_f32(); if (!z.ok()) return z.error;
                break;
            }
            default: return WireError::invalid_length;
        }
    }
    return WireError::invalid_length;
}

static double fp32_to_double(std::int32_t v) {
    return static_cast<double>(v) / 32.0;
}

static std::string uuid_bytes_to_string(const std::uint8_t* b) {
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.resize(36);
    int j = 0;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out[j++] = '-';
        out[j++] = hex[(b[i] >> 4) & 0xF];
        out[j++] = hex[b[i] & 0xF];
    }
    return out;
}

} // namespace

ReadResult<SpawnPlayerPacket> decode_spawn_player(ByteReader& r) noexcept {
    SpawnPlayerPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    std::uint8_t uuid[16] = {};
    if (r.read_bytes(uuid, 16) != WireError::ok) return {pkt, WireError::truncated};
    const auto x = r.read_i32(); if (!x.ok()) return {pkt, x.error};
    const auto y = r.read_i32(); if (!y.ok()) return {pkt, y.error};
    const auto z = r.read_i32(); if (!z.ok()) return {pkt, z.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto item = r.read_i16(); if (!item.ok()) return {pkt, item.error};
    const WireError meta = skip_entity_metadata(r);
    if (meta != WireError::ok) return {pkt, meta};
    pkt.entity_id = id.value;
    pkt.uuid = uuid_bytes_to_string(uuid);
    pkt.name = pkt.uuid; // name comes from Player List Item
    pkt.x = fp32_to_double(x.value);
    pkt.y = fp32_to_double(y.value);
    pkt.z = fp32_to_double(z.value);
    pkt.yaw = static_cast<std::int8_t>(yaw.value);
    pkt.pitch = static_cast<std::int8_t>(pitch.value);
    pkt.current_item = item.value;
    return {pkt, WireError::ok};
}

ReadResult<SpawnObjectPacket> decode_spawn_object(ByteReader& r) noexcept {
    SpawnObjectPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto type = r.read_u8(); if (!type.ok()) return {pkt, type.error};
    const auto x = r.read_i32(); if (!x.ok()) return {pkt, x.error};
    const auto y = r.read_i32(); if (!y.ok()) return {pkt, y.error};
    const auto z = r.read_i32(); if (!z.ok()) return {pkt, z.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto data = r.read_i32(); if (!data.ok()) return {pkt, data.error};
    pkt.entity_id = id.value; pkt.type = type.value;
    pkt.x = fp32_to_double(x.value); pkt.y = fp32_to_double(y.value); pkt.z = fp32_to_double(z.value);
    pkt.pitch = static_cast<std::int8_t>(pitch.value); pkt.yaw = static_cast<std::int8_t>(yaw.value);
    pkt.data = data.value;
    // 1.8: velocity only present if data != 0
    if (data.value != 0) {
        const auto vx = r.read_i16(); if (!vx.ok()) return {pkt, vx.error};
        const auto vy = r.read_i16(); if (!vy.ok()) return {pkt, vy.error};
        const auto vz = r.read_i16(); if (!vz.ok()) return {pkt, vz.error};
        pkt.vel_x = vx.value; pkt.vel_y = vy.value; pkt.vel_z = vz.value;
    }
    return {pkt, WireError::ok};
}

ReadResult<SpawnMobPacket> decode_spawn_mob(ByteReader& r) noexcept {
    SpawnMobPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto type = r.read_u8(); if (!type.ok()) return {pkt, type.error};
    const auto x = r.read_i32(); if (!x.ok()) return {pkt, x.error};
    const auto y = r.read_i32(); if (!y.ok()) return {pkt, y.error};
    const auto z = r.read_i32(); if (!z.ok()) return {pkt, z.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto head = r.read_u8(); if (!head.ok()) return {pkt, head.error};
    const auto vx = r.read_i16(); if (!vx.ok()) return {pkt, vx.error};
    const auto vy = r.read_i16(); if (!vy.ok()) return {pkt, vy.error};
    const auto vz = r.read_i16(); if (!vz.ok()) return {pkt, vz.error};
    const WireError meta = skip_entity_metadata(r);
    if (meta != WireError::ok) return {pkt, meta};
    pkt.entity_id = id.value;
    pkt.type = type.value;
    pkt.x = fp32_to_double(x.value); pkt.y = fp32_to_double(y.value); pkt.z = fp32_to_double(z.value);
    pkt.yaw = static_cast<std::int8_t>(yaw.value);
    pkt.pitch = static_cast<std::int8_t>(pitch.value);
    pkt.head_pitch = static_cast<std::int8_t>(head.value);
    pkt.vel_x = vx.value; pkt.vel_y = vy.value; pkt.vel_z = vz.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityVelocityPacket> decode_entity_velocity(ByteReader& r) noexcept {
    EntityVelocityPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto vx = r.read_i16(); if (!vx.ok()) return {pkt, vx.error};
    const auto vy = r.read_i16(); if (!vy.ok()) return {pkt, vy.error};
    const auto vz = r.read_i16(); if (!vz.ok()) return {pkt, vz.error};
    pkt.entity_id = id.value; pkt.vel_x = vx.value; pkt.vel_y = vy.value; pkt.vel_z = vz.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityTeleportPacket> decode_entity_teleport(ByteReader& r) noexcept {
    EntityTeleportPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto x = r.read_i32(); if (!x.ok()) return {pkt, x.error};
    const auto y = r.read_i32(); if (!y.ok()) return {pkt, y.error};
    const auto z = r.read_i32(); if (!z.ok()) return {pkt, z.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto og = r.read_bool(); if (!og.ok()) return {pkt, og.error};
    pkt.entity_id = id.value;
    pkt.x = fp32_to_double(x.value); pkt.y = fp32_to_double(y.value); pkt.z = fp32_to_double(z.value);
    pkt.yaw = static_cast<std::int8_t>(yaw.value); pkt.pitch = static_cast<std::int8_t>(pitch.value);
    pkt.on_ground = og.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityRelMovePacket> decode_entity_rel_move(ByteReader& r) noexcept {
    EntityRelMovePacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto dx = r.read_u8(); if (!dx.ok()) return {pkt, dx.error};
    const auto dy = r.read_u8(); if (!dy.ok()) return {pkt, dy.error};
    const auto dz = r.read_u8(); if (!dz.ok()) return {pkt, dz.error};
    const auto og = r.read_bool(); if (!og.ok()) return {pkt, og.error};
    pkt.entity_id = id.value;
    pkt.dx = static_cast<std::int8_t>(dx.value);
    pkt.dy = static_cast<std::int8_t>(dy.value);
    pkt.dz = static_cast<std::int8_t>(dz.value);
    pkt.on_ground = og.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityLookPacket> decode_entity_look(ByteReader& r) noexcept {
    EntityLookPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto og = r.read_bool(); if (!og.ok()) return {pkt, og.error};
    pkt.entity_id = id.value;
    pkt.yaw = static_cast<std::int8_t>(yaw.value);
    pkt.pitch = static_cast<std::int8_t>(pitch.value);
    pkt.on_ground = og.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityLookRelMovePacket> decode_entity_look_rel_move(ByteReader& r) noexcept {
    EntityLookRelMovePacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto dx = r.read_u8(); if (!dx.ok()) return {pkt, dx.error};
    const auto dy = r.read_u8(); if (!dy.ok()) return {pkt, dy.error};
    const auto dz = r.read_u8(); if (!dz.ok()) return {pkt, dz.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    const auto pitch = r.read_u8(); if (!pitch.ok()) return {pkt, pitch.error};
    const auto og = r.read_bool(); if (!og.ok()) return {pkt, og.error};
    pkt.entity_id = id.value;
    pkt.dx = static_cast<std::int8_t>(dx.value); pkt.dy = static_cast<std::int8_t>(dy.value); pkt.dz = static_cast<std::int8_t>(dz.value);
    pkt.yaw = static_cast<std::int8_t>(yaw.value); pkt.pitch = static_cast<std::int8_t>(pitch.value);
    pkt.on_ground = og.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityHeadLookPacket> decode_entity_head_look(ByteReader& r) noexcept {
    EntityHeadLookPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto yaw = r.read_u8(); if (!yaw.ok()) return {pkt, yaw.error};
    pkt.entity_id = id.value; pkt.yaw = static_cast<std::int8_t>(yaw.value);
    return {pkt, WireError::ok};
}

ReadResult<EntityEquipmentPacket> decode_entity_equipment(ByteReader& r) noexcept {
    EntityEquipmentPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto slot = r.read_i16(); if (!slot.ok()) return {pkt, slot.error};
    const auto item = decode_slot(r); if (!item.ok()) return {pkt, item.error};
    pkt.entity_id = id.value;
    pkt.slot = slot.value;
    pkt.item = item.value;
    return {pkt, WireError::ok};
}

ReadResult<AnimationPacket> decode_animation(ByteReader& r) noexcept {
    AnimationPacket pkt{};
    const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
    const auto anim = r.read_u8(); if (!anim.ok()) return {pkt, anim.error};
    pkt.entity_id = id.value;
    pkt.animation = anim.value;
    return {pkt, WireError::ok};
}

ReadResult<CollectItemPacket> decode_collect_item(ByteReader& r) noexcept {
    CollectItemPacket pkt{};
    const auto collected = r.read_varint(); if (!collected.ok()) return {pkt, collected.error};
    const auto collector = r.read_varint(); if (!collector.ok()) return {pkt, collector.error};
    pkt.collected_entity_id = collected.value;
    pkt.collector_entity_id = collector.value;
    return {pkt, WireError::ok};
}

ReadResult<EntityStatusPacket> decode_entity_status(ByteReader& r) noexcept {
    EntityStatusPacket pkt{};
    const auto id = r.read_i32(); if (!id.ok()) return {pkt, id.error};
    const auto st = r.read_u8(); if (!st.ok()) return {pkt, st.error};
    pkt.entity_id = id.value;
    pkt.status = st.value;
    return {pkt, WireError::ok};
}

ReadResult<DestroyEntitiesPacket> decode_destroy_entities(ByteReader& r) noexcept {
    DestroyEntitiesPacket pkt{};
    const auto count = r.read_varint(); if (!count.ok()) return {pkt, count.error};
    if (count.value < 0 || count.value > 1024) return {pkt, WireError::invalid_length};
    pkt.entity_ids.resize(static_cast<std::size_t>(count.value));
    for (std::int32_t i = 0; i < count.value; ++i) {
        const auto id = r.read_varint(); if (!id.ok()) return {pkt, id.error};
        pkt.entity_ids[static_cast<std::size_t>(i)] = id.value;
    }
    return {std::move(pkt), WireError::ok};
}

ReadResult<PlayerListItemPacket> decode_player_list_item(ByteReader& r) noexcept {
    PlayerListItemPacket pkt{};
    const auto action = r.read_varint(); if (!action.ok()) return {pkt, action.error};
    const auto count = r.read_varint(); if (!count.ok()) return {pkt, count.error};
    if (count.value < 0 || count.value > 256) return {pkt, WireError::invalid_length};
    pkt.action = action.value;
    pkt.entries.reserve(static_cast<std::size_t>(count.value));
    for (std::int32_t i = 0; i < count.value; ++i) {
        std::uint8_t uuid[16] = {};
        if (r.read_bytes(uuid, 16) != WireError::ok) return {pkt, WireError::truncated};
        PlayerListItemPacket::Entry e;
        e.uuid = uuid_bytes_to_string(uuid);
        switch (action.value) {
            case 0: { // ADD_PLAYER
                const auto name = r.read_string(16U); if (!name.ok()) return {pkt, name.error};
                e.name = name.value;
                const auto props = r.read_varint(); if (!props.ok()) return {pkt, props.error};
                if (props.value < 0 || props.value > 64) return {pkt, WireError::invalid_length};
                for (std::int32_t p = 0; p < props.value; ++p) {
                    const auto pn = r.read_string(32767U); if (!pn.ok()) return {pkt, pn.error};
                    const auto pv = r.read_string(32767U); if (!pv.ok()) return {pkt, pv.error};
                    const auto signed_ = r.read_bool(); if (!signed_.ok()) return {pkt, signed_.error};
                    if (signed_.value) { const auto sig = r.read_string(32767U); if (!sig.ok()) return {pkt, sig.error}; }
                }
                const auto gm = r.read_varint(); if (!gm.ok()) return {pkt, gm.error};
                const auto ping = r.read_varint(); if (!ping.ok()) return {pkt, ping.error};
                const auto hasDisp = r.read_bool(); if (!hasDisp.ok()) return {pkt, hasDisp.error};
                if (hasDisp.value) { const auto dn = r.read_string(32767U); if (!dn.ok()) return {pkt, dn.error}; }
                break;
            }
            case 1: { auto gm = r.read_varint(); if (!gm.ok()) return {pkt, gm.error}; break; }
            case 2: { auto ping = r.read_varint(); if (!ping.ok()) return {pkt, ping.error}; break; }
            case 3: {
                const auto hasDisp = r.read_bool(); if (!hasDisp.ok()) return {pkt, hasDisp.error};
                if (hasDisp.value) { const auto dn = r.read_string(32767U); if (!dn.ok()) return {pkt, dn.error}; }
                break;
            }
            case 4: // REMOVE_PLAYER
                break;
            default:
                return {pkt, WireError::invalid_length};
        }
        pkt.entries.push_back(std::move(e));
    }
    return {std::move(pkt), WireError::ok};
}

WireError decode_entity_metadata_skip(ByteReader& r) noexcept {
    const auto id = r.read_varint();
    if (!id.ok()) return id.error;
    return skip_entity_metadata(r);
}

// Storing variant of the 1.8 data-watcher skip above: identical wire
// walk and entry cap, but each value is kept for application (item
// stacks on ItemEntity, XP value on ExperienceOrb, entity flags).
ReadResult<EntityMetadataPacket> decode_entity_metadata(ByteReader& r) noexcept {
    EntityMetadataPacket pkt{};
    const auto id = r.read_varint();
    if (!id.ok()) return {pkt, id.error};
    pkt.entity_id = id.value;
    for (int i = 0; i < 64; ++i) {
        const auto b = r.read_u8();
        if (!b.ok()) return {pkt, b.error};
        if (b.value == 0x7F) return {std::move(pkt), WireError::ok};
        MetadataEntry e{};
        e.index = static_cast<std::uint8_t>(b.value & 0x1F);
        e.type = static_cast<std::uint8_t>((b.value >> 5) & 0x07);
        switch (e.type) {
            case 0: { auto v = r.read_u8(); if (!v.ok()) return {pkt, v.error}; e.int_value = static_cast<std::int8_t>(v.value); break; }
            case 1: { auto v = r.read_i16(); if (!v.ok()) return {pkt, v.error}; e.int_value = v.value; break; }
            case 2: { auto v = r.read_i32(); if (!v.ok()) return {pkt, v.error}; e.int_value = v.value; break; }
            case 3: { auto v = r.read_f32(); if (!v.ok()) return {pkt, v.error}; e.float_value = v.value; break; }
            case 4: { auto v = r.read_string(32767U); if (!v.ok()) return {pkt, v.error}; e.string_value = v.value; break; }
            case 5: { auto v = decode_slot(r); if (!v.ok()) return {pkt, v.error}; e.slot_value = v.value; break; }
            case 6: {
                auto x = r.read_i32(); if (!x.ok()) return {pkt, x.error};
                auto y = r.read_i32(); if (!y.ok()) return {pkt, y.error};
                auto z = r.read_i32(); if (!z.ok()) return {pkt, z.error};
                e.vec3i[0] = x.value; e.vec3i[1] = y.value; e.vec3i[2] = z.value;
                break;
            }
            case 7: {
                auto x = r.read_f32(); if (!x.ok()) return {pkt, x.error};
                auto y = r.read_f32(); if (!y.ok()) return {pkt, y.error};
                auto z = r.read_f32(); if (!z.ok()) return {pkt, z.error};
                e.vec3f[0] = x.value; e.vec3f[1] = y.value; e.vec3f[2] = z.value;
                break;
            }
            default: return {pkt, WireError::invalid_length};
        }
        pkt.entries.push_back(std::move(e));
    }
    return {pkt, WireError::invalid_length};
}

}  // namespace och::net::proto47
