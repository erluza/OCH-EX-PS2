#include "net/chunk_data.h"

#include <vector>

#include "net/block_remap.h"

namespace och::net {

namespace {

// Reused across sections/columns to avoid repeated allocations.
struct ChunkScratch {
    std::vector<std::uint8_t> states;  // 8192 bytes (4096 little-endian u16)
    std::vector<std::uint8_t> light;   // 2048 nibble bytes
};

ChunkDataError decode_column_body(ByteReader& r, std::uint16_t mask, bool sky_light,
                                  bool full_chunk, ChunkData& out,
                                  ChunkScratch& scratch) {
    scratch.states.resize(k_java_state_bytes);
    scratch.light.resize(k_java_nibble_bytes);

    // ---- Region 1: block states for every present section -----------------
    // All block arrays come first, one 8192-byte LE-u16 array per set bit.
    for (int s = 0; s < k_java_sections_wire; ++s) {
        if (((mask >> s) & 1U) == 0U) continue;

        if (r.read_bytes(scratch.states.data(), k_java_state_bytes) != WireError::ok)
            return ChunkDataError::truncated;

        // Sections 8..15 exist on the wire (256-high Java worlds) but the
        // engine is 128 high: consume their bytes above, do not store them.
        if (s >= k_och_sections) continue;

        const std::uint8_t* st = scratch.states.data();
        for (int ly = 0; ly < k_section_edge; ++ly) {
            const int y = s * k_section_edge + ly;
            for (int lz = 0; lz < k_section_edge; ++lz) {
                for (int lx = 0; lx < k_section_edge; ++lx) {
                    const int bi = (ly << 8) | (lz << 4) | lx;
                    const int col = (lx << 4) | lz;

                    // 1.8 state id is (blockId << 4) | metadata, stored LE.
                    const std::uint16_t state =
                        static_cast<std::uint16_t>(st[bi * 2] | (st[bi * 2 + 1] << 8));
                    const std::uint8_t java_id =
                        static_cast<std::uint8_t>((state >> 4) & 0x0FFF);
                    const std::uint8_t java_meta = static_cast<std::uint8_t>(state & 0x0F);
                    const RemappedBlockState mapped =
                        remap_java18_block_state(java_id, java_meta);

                    out.blocks[col * k_cd_column_blocks + y] = mapped.id;

                    const int di = col * k_cd_column_nibbles + (y >> 1);
                    if (y & 1)
                        out.data[di] = static_cast<std::uint8_t>((out.data[di] & 0x0F) | (mapped.metadata << 4));
                    else
                        out.data[di] = static_cast<std::uint8_t>((out.data[di] & 0xF0) | mapped.metadata);
                }
            }
        }
    }

    // ---- Region 2: block/emitted light for every present section ----------
    // The engine recomputes light itself (worldInitChunkLight), so these are
    // consumed only to keep the read position aligned.
    for (int s = 0; s < k_java_sections_wire; ++s) {
        if (((mask >> s) & 1U) == 0U) continue;
        if (r.read_bytes(scratch.light.data(), k_java_nibble_bytes) != WireError::ok)
            return ChunkDataError::truncated;
    }

    // ---- Region 3: sky light (overworld) -----------------------------------
    if (sky_light) {
        for (int s = 0; s < k_java_sections_wire; ++s) {
            if (((mask >> s) & 1U) == 0U) continue;
            if (r.read_bytes(scratch.light.data(), k_java_nibble_bytes) != WireError::ok)
                return ChunkDataError::truncated;
        }
    }

    // ---- Region 4: biomes, only for ground-up full columns -----------------
    if (full_chunk) {
        if (r.read_bytes(out.biomes, k_cd_biomes_size) != WireError::ok)
            return ChunkDataError::truncated;
        out.has_biomes = true;
    }

    return ChunkDataError::ok;
}

void prepare_buffers(ChunkData& cd) {
    cd.blocks.assign(k_cd_blocks_size, 0);
    cd.data.assign(k_cd_nibbles_size, 0);
}

}  // namespace

ChunkDataError decode_map_chunk(const std::uint8_t* payload, std::size_t length,
                                ChunkData& out, bool has_sky_light) {
    if (payload == nullptr || length == 0U) return ChunkDataError::truncated;

    ByteReader r(payload, length);
    const auto x = r.read_i32();
    const auto z = r.read_i32();
    const auto ground = r.read_bool();
    const auto mask = r.read_u16();
    const auto data_len = r.read_varint();  // 1.8 prefixes the chunk blob length
    if (!x.ok() || !z.ok() || !ground.ok() || !mask.ok() || !data_len.ok())
        return ChunkDataError::truncated;
    (void)data_len;  // Bounds are enforced by ByteReader while decoding.

    out = ChunkData{};
    out.chunk_x = x.value;
    out.chunk_z = z.value;
    out.full_chunk = ground.value;
    out.sky_light = has_sky_light;
    out.wire_mask = mask.value;
    out.stored_mask = clamp_section_mask_128(mask.value);

    // 1.8 unload: full_chunk=true, bitmask=0, no payload.
    if (ground.value && mask.value == 0U) {
        out.unload = true;
        return ChunkDataError::ok;
    }

    prepare_buffers(out);
    ChunkScratch scratch;
    return decode_column_body(r, mask.value, has_sky_light, ground.value, out, scratch);
}

ChunkDataError decode_map_chunk_bulk(const std::uint8_t* payload, std::size_t length,
                                     std::vector<ChunkData>& out) {
    if (payload == nullptr || length == 0U) return ChunkDataError::truncated;

    ByteReader r(payload, length);
    const auto sky = r.read_bool();
    const auto count_res = r.read_varint();
    if (!sky.ok() || !count_res.ok() || count_res.value < 0 || count_res.value > 1024)
        return ChunkDataError::bad_field;
    const int count = count_res.value;

    struct Meta {
        std::int32_t x, z;
        std::uint16_t mask;
    };
    std::vector<Meta> metas(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const auto mx = r.read_i32();
        const auto mz = r.read_i32();
        const auto mm = r.read_u16();
        if (!mx.ok() || !mz.ok() || !mm.ok()) return ChunkDataError::truncated;
        metas[i] = {mx.value, mz.value, mm.value};
    }

    ChunkScratch scratch;
    out.reserve(out.size() + static_cast<std::size_t>(count));
    for (const Meta& m : metas) {
        ChunkData cd;
        prepare_buffers(cd);
        cd.chunk_x = m.x;
        cd.chunk_z = m.z;
        cd.full_chunk = true;  // Bulk columns are always ground-up full.
        cd.sky_light = sky.value;
        cd.wire_mask = m.mask;
        cd.stored_mask = clamp_section_mask_128(m.mask);

        const ChunkDataError err =
            decode_column_body(r, m.mask, sky.value, true, cd, scratch);
        if (err != ChunkDataError::ok) return err;
        out.push_back(std::move(cd));
    }
    return ChunkDataError::ok;
}

}  // namespace och::net
