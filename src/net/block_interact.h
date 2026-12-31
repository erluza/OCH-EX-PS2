#ifndef OCH_EX_NET_BLOCK_INTERACT_H
#define OCH_EX_NET_BLOCK_INTERACT_H

#include <cstdint>

// Block-interaction helpers shared by the client-sync controller, the game
// hook and the unit tests. Kept free of World/entity includes so the wire suite
// can test the face mapping.
//
// Face conventions:
//  * Engine F_* enum (world/level/chunk/chunk.h), confirmed by kFaceNeighbor:
//      F_LEFT=0 (-X)  F_RIGHT=1 (+X)  F_DOWN=2 (-Y)
//      F_TOP=3  (+Y)  F_BACK=4  (-Z)  F_FORWARD=5 (+Z)
//  * Protocol 47 EnumDirection wire order (unsigned byte):
//      0 DOWN (-Y), 1 UP (+Y), 2 NORTH (-Z), 3 SOUTH (+Z),
//      4 WEST (-X), 5 EAST (+X)
// The engine look vector has +Z forward at yaw 0, matching Minecraft's
// south = +Z convention, so the axis signs line up directly.

namespace och::net {

inline int engine_face_to_proto(int engine_face) noexcept {
    static constexpr int kMap[6] = {
        4,  // F_LEFT    (-X) -> WEST
        5,  // F_RIGHT   (+X) -> EAST
        0,  // F_DOWN    (-Y) -> DOWN
        1,  // F_TOP     (+Y) -> UP
        2,  // F_BACK    (-Z) -> NORTH
        3,  // F_FORWARD (+Z) -> SOUTH
    };
    if (engine_face < 0 || engine_face > 5) return 0;
    return kMap[engine_face];
}

// Quantises a 0..1 hit point within a block to the 1.8 cursor byte (0..15 on
// a 16-step scale). Out-of-range input is clamped.
inline std::uint8_t cursor_to_proto(float unit_cursor) noexcept {
    int v = static_cast<int>(unit_cursor * 16.0F + 0.5F);
    if (v < 0) v = 0;
    if (v > 15) v = 15;
    return static_cast<std::uint8_t>(v);
}

}  // namespace och::net

#endif  // OCH_EX_NET_BLOCK_INTERACT_H
