#ifndef OCH_EX_NET_CHUNK_WRITER_H
#define OCH_EX_NET_CHUNK_WRITER_H

#include "net/chunk_data.h"

struct World;

namespace och::net {

enum class ChunkWriteStatus : std::uint8_t {
    ok = 0,
    no_world,
    not_resident,   // partial update for a chunk the window does not hold
    bad_chunk,
};

struct ChunkWriterStats {
    int columns_written = 0;
    int sections_written = 0;
    bool adopted = false;
    bool relit = false;
};

struct ChunkWriterOptions {
    // Recompute the engine light for the column after writing (same
    // worldInitChunkLight() the local generator uses). Disable only if the
    // caller wants to batch lighting itself.
    bool relight = true;
};

// Writes one decoded Java 1.8 chunk into the resident World window.
//
// Full chunks (S21 ground-up, and every S26 column) first adopt their ring
// slot via chunkCacheAdoptRemote(), which clears any previous content.
// Partial S21 updates are read-modify-write per column so sections absent
// from the mask keep their current blocks.
//
// Storage writes go through the engine's own blockColumnPut() /
// worldDataColumnPut() / worldBiomeSet(), preserving the paletted/paged
// BlockSection layout. The chunk is kept unsaved (never written to a local
// region file). Mesh sections are flagged dirty; call chunk_writer_build_mesh()
// from the frame/render phase to rebuild immediately, or let the mesh pass
// pick the dirty sections up.
ChunkWriteStatus chunk_writer_apply(World* world, const ChunkData& chunk,
                                    const ChunkWriterOptions& options = {},
                                    ChunkWriterStats* stats = nullptr);

// Applies a single S23 Block Change to the live World. `java_block_state` is
// the 1.8 state id (blockId << 4 | metadata); the id is remapped to the engine
// table while metadata passes through unchanged (same rule as chunk decode).
// Goes through worldSetBlockAndData() so tile entities, light and the dirty
// mesh/edit queue are handled by the engine. Fails with not_resident when the
// target chunk is not currently adopted (a block update that arrives before
// its chunk is simply skipped; the later full chunk is authoritative).
ChunkWriteStatus chunk_writer_apply_block_change(World* world, int x, int y,
                                                 int z,
                                                 int java_block_state);

// Rebuilds the render mesh for a written chunk. Call on the main/render
// thread (the same context that runs worldBuildMeshesStep()).
void chunk_writer_build_mesh(World* world, int chunk_x, int chunk_z);

}  // namespace och::net

#endif  // OCH_EX_NET_CHUNK_WRITER_H
