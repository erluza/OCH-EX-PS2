#ifndef OCH_EX_NET_CHUNK_DATA_H
#define OCH_EX_NET_CHUNK_DATA_H

#include <cstdint>
#include <vector>

#include "net/wire_codec.h"

namespace och::net {

// Engine chunk geometry (see world/level/chunk/chunk.h and world.h).
constexpr int k_cd_columns       = 16 * 16;            // 256 vertical columns
constexpr int k_cd_column_blocks = 128;                // CHUNK_SY
constexpr int k_cd_column_nibbles = k_cd_column_blocks / 2;  // 64 packed metadata bytes
constexpr int k_cd_blocks_size   = k_cd_columns * k_cd_column_blocks;   // 32768
constexpr int k_cd_nibbles_size  = k_cd_columns * k_cd_column_nibbles;  // 16384
constexpr int k_cd_biomes_size    = 256;

// Java 1.8 (Protocol 47) section geometry.
//
// Wire layout (verified against the 1.8.8 server bytecode,
// PacketPlayOutMapChunk): each section stores 4096 block states as
// little-endian u16 where state = (blockId << 4) | metadata. The arrays are
// grouped by kind across every present section, NOT interleaved:
//   1. all block-state arrays (8192 bytes/section),
//   2. all block-light nibble arrays (2048 bytes/section),
//   3. all sky-light nibble arrays   (2048 bytes/section, overworld only),
//   4. 256 biome bytes (full ground-up chunks only).
constexpr int k_java_section_blocks  = 16 * 16 * 16;        // 4096 blocks
constexpr int k_java_state_bytes     = k_java_section_blocks * 2;  // 8192 u16 LE
constexpr int k_java_nibble_bytes    = k_java_section_blocks / 2;  // 2048 light
constexpr int k_java_sections_wire   = 16;            // 256 world height
constexpr int k_och_sections         = 8;             // 128 world height
constexpr int k_section_edge         = 16;            // 16 x 16 x 16 section

// One decoded Java 1.8 chunk column, transcoded into the engine's native
// column-major layout (identical to chunk_storage's raw chunk buffer):
//
//   blocks[(lx*16 + lz)*128 + y]
//   data  [(lx*16 + lz)*64  + (y >> 1)]   (y even -> low nibble, odd -> high)
//   biomes[lx + lz*16]
//
// Every block id is passed through block_java18_to_och(); sections 8..15
// (above the engine's 128 height) are skipped on output but their wire
// bytes are still consumed so parsing stays aligned.
struct ChunkData {
    std::int32_t chunk_x = 0;
    std::int32_t chunk_z = 0;

    // Ground-Up Continuous (S21). Map Chunk Bulk columns are always full.
    bool full_chunk = true;

    // Whether Sky Light nibble arrays were present in the wire data.
    bool sky_light = true;

    std::uint16_t wire_mask = 0;    // original 16-bit Primary Bit Mask
    std::uint16_t stored_mask = 0;  // clamped to sections 0..7 (y < 128)
    bool has_biomes = false;
    bool unload = false;            // 1.8 unload: full_chunk && mask == 0

    // Engine-native column-major buffers. Always sized after decode_*.
    std::vector<std::uint8_t> blocks;  // k_cd_blocks_size, zeroed (air)
    std::vector<std::uint8_t> data;    // k_cd_nibbles_size, zeroed
    std::uint8_t biomes[k_cd_biomes_size]{};
};

enum class ChunkDataError : std::uint8_t {
    ok = 0,
    truncated,
    bad_field,
};

// Decode one S21 Map Chunk packet payload (bytes AFTER the 0x21 packet id).
// `has_sky_light` should follow the server dimension (Overworld true); the
// S21 packet itself carries no sky-light flag.
ChunkDataError decode_map_chunk(const std::uint8_t* payload, std::size_t length,
                                ChunkData& out, bool has_sky_light = true);

// Decode one S26 Map Chunk Bulk packet payload (bytes AFTER the 0x26 id).
// Appends one ChunkData per metadata entry to `out` (bulk columns are full
// ground-up columns with biomes).
ChunkDataError decode_map_chunk_bulk(const std::uint8_t* payload, std::size_t length,
                                     std::vector<ChunkData>& out);

}  // namespace och::net

#endif  // OCH_EX_NET_CHUNK_DATA_H
