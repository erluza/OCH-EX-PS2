#include "net/chunk_writer.h"

#include <cstdint>

#include "net/block_remap.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/chunk/chunk_cache.h"

namespace och::net {

namespace {

int popcount16(std::uint16_t v) {
    int n = 0;
    while (v) { n += (v & 1); v = static_cast<std::uint16_t>(v >> 1); }
    return n;
}

// Chunk coordinates arrive as raw server VarInts. Reject anything beyond
// the vanilla ±30M-block border before any cx*16 arithmetic (signed
// overflow would be UB) or ring-slot adoption. The engine's finite local
// world box must NOT be used here: remote terrain legitimately lives
// outside it and reaches us through the modulo chunk ring.
constexpr int kMaxJavaChunkCoord = 1875000;  // 30,000,000 blocks / 16

bool chunkCoordOk(int cx, int cz) {
    return cx >= -kMaxJavaChunkCoord && cx <= kMaxJavaChunkCoord &&
           cz >= -kMaxJavaChunkCoord && cz <= kMaxJavaChunkCoord;
}

}  // namespace

ChunkWriteStatus chunk_writer_apply(World* world, const ChunkData& chunk,
                                    const ChunkWriterOptions& options,
                                    ChunkWriterStats* stats) {
    if (world == nullptr) return ChunkWriteStatus::no_world;
    if (!chunkCoordOk(chunk.chunk_x, chunk.chunk_z)) return ChunkWriteStatus::bad_chunk;

    const int cx = chunk.chunk_x;
    const int cz = chunk.chunk_z;

    LevelChunk* slot = worldSlot(world, cx, cz);
    const bool already_here = slot->isAt(cx, cz);

    if (chunk.unload) {
        if (!already_here) return ChunkWriteStatus::ok;
        std::uint8_t zeroBlocks[k_cd_column_blocks] = {};
        std::uint8_t zeroData[k_cd_column_nibbles] = {};
        for (int lz = 0; lz < 16; ++lz) {
            for (int lx = 0; lx < 16; ++lx) {
                blockColumnPut(world, cx * 16 + lx, cz * 16 + lz, zeroBlocks);
                worldDataColumnPut(world, cx * 16 + lx, cz * 16 + lz, zeroData);
            }
        }
        slot->unsaved = false;
        slot->terrainPopulated = false;
        slot->remoteTransient = true;
        ChunkMesh* mesh = worldMesh(world, cx, cz);
        for (int si = 0; si < N_SECTIONS; ++si) mesh->sec[si].dirty = true;
        if (options.relight) worldInitChunkLight(world, cx, cz);
        if (stats) { stats->columns_written = 256; stats->sections_written = 0; }
        return ChunkWriteStatus::ok;
    }

    if (chunk.full_chunk) {
        // Full ground-up column: recycle whatever the ring slot held.
        chunkCacheAdoptRemote(world, cx, cz);
    } else if (!already_here) {
        // 1.8 only sends partial updates for a column it sent fully before.
        return ChunkWriteStatus::not_resident;
    }

    int columns = 0;

    for (int lz = 0; lz < 16; ++lz) {
        for (int lx = 0; lx < 16; ++lx) {
            const int col = (lx << 4) | lz;
            const int gx = cx * 16 + lx;
            const int gz = cz * 16 + lz;

            const std::uint8_t* src_blocks = chunk.blocks.data() + col * k_cd_column_blocks;
            const std::uint8_t* src_data = chunk.data.data() + col * k_cd_column_nibbles;

            if (chunk.full_chunk) {
                blockColumnPut(world, gx, gz, src_blocks);
                worldDataColumnPut(world, gx, gz, src_data);
            } else {
                // Preserve sections absent from this partial update's mask.
                std::uint8_t blocks[k_cd_column_blocks];
                std::uint8_t data[k_cd_column_nibbles];
                blockColumnGet(world, gx, gz, blocks);
                worldDataColumnGet(world, gx, gz, data);

                for (int s = 0; s < k_och_sections; ++s) {
                    if (((chunk.stored_mask >> s) & 1U) == 0U) continue;
                    for (int i = 0; i < 16; ++i)
                        blocks[s * 16 + i] = src_blocks[s * 16 + i];
                    for (int i = 0; i < 8; ++i)
                        data[s * 8 + i] = src_data[s * 8 + i];
                }

                blockColumnPut(world, gx, gz, blocks);
                worldDataColumnPut(world, gx, gz, data);
            }

            if (chunk.has_biomes) {
                // Java biome index is lx + lz*16, identical to the engine's.
                worldBiomeSet(world, gx, gz,
                              static_cast<int>(chunk.biomes[lx + lz * 16]));
            }
            ++columns;
        }
    }

    // Server terrain must never be persisted by the single-player save path.
    slot = worldSlot(world, cx, cz);
    slot->unsaved = false;
    slot->terrainPopulated = true;

    if (options.relight) {
        worldInitChunkLight(world, cx, cz);
    }

    // Flag every render section dirty; the frame/mesh pass (or
    // chunk_writer_build_mesh) turns this into geometry.
    ChunkMesh* mesh = worldMesh(world, cx, cz);
    for (int si = 0; si < N_SECTIONS; ++si) mesh->sec[si].dirty = true;

    if (stats != nullptr) {
        stats->columns_written = columns;
        stats->sections_written = popcount16(chunk.stored_mask);
        stats->adopted = chunk.full_chunk;
        stats->relit = options.relight;
    }
    return ChunkWriteStatus::ok;
}

ChunkWriteStatus chunk_writer_apply_block_change(World* world, int x, int y,
                                                 int z,
                                                 int java_block_state) {
    if (world == nullptr) return ChunkWriteStatus::no_world;
    if (y < 0 || y >= WORLD_H) return ChunkWriteStatus::bad_chunk;

    // 1.8 state = (blockId << 4) | metadata. Ids are 8-bit; metadata passes
    // through unchanged, exactly as in the section decoder.
    const auto java_id =
        static_cast<unsigned char>((java_block_state >> 4) & 0xFF);
    const auto java_meta =
        static_cast<unsigned char>(java_block_state & 0x0F);
    const RemappedBlockState mapped =
        remap_java18_block_state(java_id, java_meta);

    // worldSetBlockAndData() rejects coordinates whose ring slot holds a
    // different (or no) chunk, so an early S23 before its chunk is adopted is
    // safely skipped rather than written into an aliased slot.
    if (!worldSetBlockAndData(world, x, y, z, mapped.id, mapped.metadata))
        return ChunkWriteStatus::not_resident;
    return ChunkWriteStatus::ok;
}

void chunk_writer_build_mesh(World* world, int chunk_x, int chunk_z) {
    if (world == nullptr) return;
    if (!chunkCoordOk(chunk_x, chunk_z)) return;
    if (!worldChunkReady(world, chunk_x, chunk_z)) return;
    ChunkMesh* mesh = worldMesh(world, chunk_x, chunk_z);
    chunkBuildMesh(mesh, world, chunk_x * CHUNK_SX, chunk_z * CHUNK_SZ);
}

}  // namespace och::net
