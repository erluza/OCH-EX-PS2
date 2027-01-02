#ifndef OCH_EX_NET_PROTO47_SERVER_H
#define OCH_EX_NET_PROTO47_SERVER_H

// Server-side Protocol-47 (Minecraft Java 1.8.x) codecs.
//
// proto47.{h,cpp} implements the CLIENT side: encoders for serverbound
// packets and decoders for clientbound ones. This module is the mirror the
// integrated host needs: encoders for the clientbound packets it sends and
// decoders for the serverbound packets it receives. Every encoder returns a
// complete length-prefixed frame (same convention as proto47 encoders) ready
// for ITransport::send_all.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "net/proto47.h"
#include "net/wire_codec.h"

namespace och::net::srv {

// Deterministic well-formed UUID string for an offline player name. This is
// NOT the vanilla MD5 ("OfflinePlayer:<name>") version-3 UUID; the OCH client
// treats the UUID as an opaque string. Replace with a real MD5 derivation if
// vanilla-compatible player persistence is needed later.
std::string deterministic_player_uuid(std::string_view name);

// ---- clientbound frames the host sends ----

// Status state (packet id 0x00): {"version":...,"players":...,"description":...}
std::vector<std::uint8_t> frame_status_response(std::string_view json);
// Status state (id 0x01): int64 ping echo.
std::vector<std::uint8_t> frame_pong(std::int64_t payload);

// Login state (id 0x02): UUID + name, then the connection is Play.
std::vector<std::uint8_t> frame_login_success(std::string_view uuid,
                                              std::string_view name);
// Login state disconnect (id 0x00): chat-component reason JSON.
std::vector<std::uint8_t> frame_login_disconnect(std::string_view reason_json);

// Play state packets (ids from proto47::ClientboundId).
std::vector<std::uint8_t> frame_join_game(const proto47::JoinGamePacket& p);
std::vector<std::uint8_t> frame_spawn_position(const BlockPos& pos);
std::vector<std::uint8_t> frame_player_position_look(
    const proto47::PlayerPosLookPacket& p, std::uint8_t flags);
std::vector<std::uint8_t> frame_keep_alive(std::int32_t id);
std::vector<std::uint8_t> frame_chat(std::string_view json, std::uint8_t position);
std::vector<std::uint8_t> frame_update_health(const proto47::UpdateHealthPacket& p);
// S38 Player List Item, action 0 (ADD_PLAYER), one entry, no properties.
std::vector<std::uint8_t> frame_player_info_add(std::string_view uuid,
                                                std::string_view name,
                                                std::int32_t gamemode = 0,
                                                std::int32_t ping = 0);

// ---- serverbound decoders (reader positioned AFTER the packet id) ----

ReadResult<proto47::HandshakePacket> decode_handshake(ByteReader& r);
ReadResult<proto47::ClientSettingsPacket> decode_client_settings(ByteReader& r);

// Converts "xxxxxxxx-xxxx-...." (36 chars) into 16 raw UUID bytes. Returns
// false on a malformed string.
bool uuid_string_to_bytes(std::string_view uuid, std::uint8_t out[16]);

}  // namespace och::net::srv

#endif
