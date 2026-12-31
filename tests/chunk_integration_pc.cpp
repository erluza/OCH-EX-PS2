// Headless end-to-end chunk integration for OCH-EX-PS2.
//
// Links the REAL engine World/block/light objects (everything except the
// game's own main(), which is renamed away at link time) and drives the
// Protocol-47 session over a real TCP socket against a 1.8.x server.
//
// For every 0x21/0x26 chunk packet it runs the production path:
//   raw -> decode_map_chunk[_bulk] -> chunk_writer_apply(World)
// and then reads every block/metadata/biome back through the engine's own
// blockColumnGet()/worldDataColumnGet()/worldBiomeAt() and compares it with
// the decoded ChunkData. Each chunk is verified immediately, so the 16x16
// ring recycling aliasing far-apart columns cannot invalidate earlier checks.
//
// Exit 0 only if we logged in, received >=1 chunk, applied every chunk and
// every readback matched.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <unistd.h>

#include "net/block_remap.h"
#include "net/chunk_data.h"
#include "net/chunk_writer.h"
#include "net/proto47_session.h"
#include "world/item/item.h"
#include "world/level/tile/tile.h"
#include "world/level/chunk/chunk.h"
#include "world/level/world.h"

// Defined in src/main.cpp (main.o); we keep that object for all its other
// symbols and only rename its main() with objcopy.
extern World g_world;

using namespace och::net;
using namespace och::net::proto47;

namespace {

int g_mismatches = 0;
std::string g_first_error;
long long g_block_checks = 0;
long long g_data_checks = 0;

void fail(const std::string& msg) {
    if (g_first_error.empty()) g_first_error = msg;
    ++g_mismatches;
    if (g_mismatches <= 12) std::printf("  MISMATCH: %s\n", msg.c_str());
}

// Applies one decoded column and verifies the World readback immediately.
void apply_and_verify(const ChunkData& cd, int* applied_chunks, int* verified_chunks) {
    const int cx = cd.chunk_x;
    const int cz = cd.chunk_z;

    ChunkWriterStats stats;
    const ChunkWriteStatus ws = chunk_writer_apply(&g_world, cd, ChunkWriterOptions{}, &stats);
    if (ws != ChunkWriteStatus::ok) {
        fail("chunk_writer_apply status=" + std::to_string(static_cast<int>(ws)) +
             " at (" + std::to_string(cx) + "," + std::to_string(cz) + ")");
        return;
    }
    ++(*applied_chunks);

    LevelChunk* slot = worldSlot(&g_world, cx, cz);
    if (!slot->isAt(cx, cz) || !slot->resident)
        fail("slot not resident at (" + std::to_string(cx) + "," + std::to_string(cz) + ")");
    if (slot->unsaved)
        fail("remote chunk (" + std::to_string(cx) + "," + std::to_string(cz) +
             ") flagged unsaved (would touch local save)");
    if (!slot->remoteTransient)
        fail("remote chunk (" + std::to_string(cx) + "," + std::to_string(cz) +
             ") missing remoteTransient (full save-all could persist it)");

    int chunk_mismatch_before = g_mismatches;

    for (int lz = 0; lz < 16; ++lz) {
        for (int lx = 0; lx < 16; ++lx) {
            const int col = (lx << 4) | lz;
            const int gx = cx * 16 + lx;
            const int gz = cz * 16 + lz;

            unsigned char blocks[k_cd_column_blocks];
            unsigned char data[k_cd_column_nibbles];
            blockColumnGet(&g_world, gx, gz, blocks);
            worldDataColumnGet(&g_world, gx, gz, data);

            const unsigned char* exp_b = cd.blocks.data() + col * k_cd_column_blocks;
            const unsigned char* exp_d = cd.data.data() + col * k_cd_column_nibbles;

            for (int y = 0; y < k_cd_column_blocks; ++y) {
                ++g_block_checks;
                if (blocks[y] != exp_b[y]) {
                    fail("block (" + std::to_string(gx) + "," + std::to_string(y) + "," +
                         std::to_string(gz) + ") got " + std::to_string(blocks[y]) +
                         " expected " + std::to_string(exp_b[y]));
                    break;  // one per column keeps output readable
                }
            }
            for (int i = 0; i < k_cd_column_nibbles; ++i) {
                ++g_data_checks;
                if (data[i] != exp_d[i]) {
                    fail("metadata col(" + std::to_string(gx) + "," + std::to_string(gz) +
                         ") byte " + std::to_string(i) + " got " + std::to_string(data[i]) +
                         " expected " + std::to_string(exp_d[i]));
                    break;
                }
            }

            if (cd.has_biomes) {
                const int got = worldBiomeAt(&g_world, gx, gz);
                const int want = cd.biomes[lx + lz * 16];
                if (got != want)
                    fail("biome (" + std::to_string(gx) + "," + std::to_string(gz) + ") got " +
                         std::to_string(got) + " expected " + std::to_string(want));
            }
        }
    }

    if (g_mismatches == chunk_mismatch_before) {
        ++(*verified_chunks);
        // One-line sample of the first non-air block for log sanity.
        for (int lz = 0; lz < 16; ++lz)
            for (int lx = 0; lx < 16; ++lx) {
                const int col = (lx << 4) | lz;
                for (int y = 0; y < k_cd_column_blocks; ++y) {
                    const unsigned char id = cd.blocks[col * k_cd_column_blocks + y];
                    if (id == 0) continue;
                    const int meta = (cd.data[col * k_cd_column_nibbles + (y >> 1)] >>
                                      ((y & 1) ? 4 : 0)) & 0xF;
                    std::printf("  chunk (%d,%d) ok: sample block (%d,%d,%d) id=%d meta=%d "
                                "cols=%d sec=%d adopted=%d\n",
                                cx, cz, cx * 16 + lx, y, cz * 16 + lz, id, meta,
                                stats.columns_written, stats.sections_written,
                                stats.adopted ? 1 : 0);
                    lx = 16; lz = 16; y = k_cd_column_blocks;  // break all loops
                }
            }
    } else {
        std::printf("  chunk (%d,%d) had readback mismatches\n", cx, cz);
    }
}

}  // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    const int port = argc > 1 ? std::atoi(argv[1]) : 25566;
    const int max_seconds = argc > 2 ? std::atoi(argv[2]) : 25;
    const bool do_mesh = std::getenv("OCH_MESH") != nullptr;

    std::printf("[harness] engine init items/tiles/world arrays...\n");
    Item::initItems();
    Tile::staticCtor();
    if (!worldAllocArrays(&g_world)) {
        std::printf("INTEGRATION_FAIL worldAllocArrays returned false\n");
        return 1;
    }

    Proto47Session session;
    SessionConfig cfg;
    cfg.host = "127.0.0.1";
    cfg.port = static_cast<std::uint16_t>(port);
    cfg.username = "OCHInteg";
    cfg.auto_echo_position = true;

    SessionStatus st = session.connect(cfg);
    if (st != SessionStatus::ok) {
        std::printf("INTEGRATION_FAIL connect status=%d err=%s\n", static_cast<int>(st),
                    session.last_error().c_str());
        return 2;
    }
    std::printf("[harness] connected to 127.0.0.1:%d\n", port);

    bool joined = false;
    bool have_pos = false;
    PlayerPosLookPacket last_pos{};
    int chunk_events = 0;
    int decode_errors = 0;
    int applied_chunks = 0;
    int verified_chunks = 0;
    bool disconnected = false;
    std::string disconnect_reason;

    const int kIterMs = 5;
    const int total_iters = max_seconds * 1000 / kIterMs;
    int last_chunk_iter = -100000;

    for (int it = 0; it < total_iters; ++it) {
        st = session.poll();
        if (st == SessionStatus::protocol_error || st == SessionStatus::send_failed) {
            std::printf("[harness] session error status=%d err=%s\n", static_cast<int>(st),
                        session.last_error().c_str());
        }

        SessionEvent ev;
        while (session.pop_event(ev)) {
            switch (ev.kind) {
                case SessionEventKind::join_game:
                    joined = true;
                    std::printf("[harness] join_game eid=%d gm=%u dim=%d\n",
                                ev.join.entity_id, ev.join.gamemode, ev.join.dimension);
                    break;
                case SessionEventKind::player_pos_look:
                    last_pos = ev.posLook;
                    have_pos = true;
                    break;
                case SessionEventKind::spawn_position:
                    std::printf("[harness] spawn pos %d,%d,%d\n", ev.blockPos.x,
                                ev.blockPos.y, ev.blockPos.z);
                    break;
                case SessionEventKind::set_compression:
                    std::printf("[harness] compression threshold=%d\n", ev.value);
                    break;
                case SessionEventKind::chunk_data: {
                    ++chunk_events;
                    last_chunk_iter = it;
                    if (ev.value == 0x21) {
                        ChunkData cd;
                        const ChunkDataError e =
                            decode_map_chunk(ev.raw.data(), ev.raw.size(), cd, true);
                        if (e != ChunkDataError::ok) {
                            ++decode_errors;
                            fail("S21 decode error " + std::to_string(static_cast<int>(e)));
                        } else {
                            apply_and_verify(cd, &applied_chunks, &verified_chunks);
                        }
                    } else if (ev.value == 0x26) {
                        std::vector<ChunkData> bulk;
                        const ChunkDataError e =
                            decode_map_chunk_bulk(ev.raw.data(), ev.raw.size(), bulk);
                        if (e != ChunkDataError::ok) {
                            ++decode_errors;
                            fail("S26 decode error " + std::to_string(static_cast<int>(e)));
                        } else {
                            std::printf("[harness] S26 bulk with %zu columns\n", bulk.size());
                            for (const ChunkData& cd : bulk)
                                apply_and_verify(cd, &applied_chunks, &verified_chunks);
                        }
                    }
                    break;
                }
                case SessionEventKind::disconnected:
                    disconnected = true;
                    disconnect_reason = ev.text;
                    break;
                default:
                    break;
            }
        }

        // Stand in place like a real client; drives the server chunk stream.
        if (joined && have_pos && (it % 20 == 0)) {
            PlayerPosLookPacket p = last_pos;
            p.on_ground = true;
            session.send_player_position(p);
        }

        // Early finish: got and verified terrain, then quiet for 2.5 s.
        if (verified_chunks > 0 && (it - last_chunk_iter) > (2500 / kIterMs)) break;
        if (disconnected) break;

        ::usleep(kIterMs * 1000);
    }

    // Optional CPU mesh-build smoke over every resident slot. Runs after the
    // world checks; a crash here is a mesh/light integration bug, not a chunk
    // storage bug (those already passed above).
    int mesh_calls = 0;
    int mesh_resident = 0;
    if (do_mesh) {
        std::printf("\n[harness] OCH_MESH: building CPU meshes for resident slots...\n");
        const int slots = g_world.slotN * g_world.slotN;
        for (int i = 0; i < slots; ++i) {
            LevelChunk* lc = &g_world.slots[i];
            if (!lc->resident) continue;
            ++mesh_resident;
            chunk_writer_build_mesh(&g_world, lc->x, lc->z);
            ++mesh_calls;
            if ((mesh_calls & 15) == 0) std::printf("  mesh %d...\n", mesh_calls);
        }
        std::printf("MESH_PASS resident=%d build_calls=%d\n", mesh_resident, mesh_calls);
    }

    // ---- S23 single-block-change writer on a real adopted chunk -----------
    {
        int bcx = 0, bcz = 0;
        bool have = false;
        const int slots_n = g_world.slotN * g_world.slotN;
        for (int i = 0; i < slots_n; ++i) {
            LevelChunk* lc = &g_world.slots[i];
            if (lc->resident && lc->remoteTransient) {
                bcx = lc->x * 16 + 8;
                bcz = lc->z * 16 + 8;
                have = true;
                break;
            }
        }

        const int before = g_mismatches;
        if (!have) {
            fail("block-change: no remote resident chunk to test against");
        } else {
            const int y = 1;  // section 0, present in every overworld column

            const int state1 = (1 << 4) | 0;  // Java stone, metadata 0
            const ChunkWriteStatus s1 =
                chunk_writer_apply_block_change(&g_world, bcx, y, bcz, state1);
            const unsigned char want1 = block_java18_to_och(1);
            const unsigned char got1 = worldBlock(&g_world, bcx, y, bcz);
            const unsigned char data1 = worldData(&g_world, bcx, y, bcz);
            if (s1 != ChunkWriteStatus::ok)
                fail("block-change stone status=" + std::to_string(static_cast<int>(s1)));
            if (got1 != want1)
                fail("block-change stone id got " + std::to_string(got1) +
                     " want " + std::to_string(want1));
            if (data1 != 0) fail("block-change stone metadata != 0");

            const int state2 = (5 << 4) | 2;  // Java planks, metadata 2
            const ChunkWriteStatus s2 =
                chunk_writer_apply_block_change(&g_world, bcx, y, bcz, state2);
            const unsigned char want2 = block_java18_to_och(5);
            const unsigned char got2 = worldBlock(&g_world, bcx, y, bcz);
            const unsigned char data2 = worldData(&g_world, bcx, y, bcz);
            if (s2 != ChunkWriteStatus::ok)
                fail("block-change planks status=" + std::to_string(static_cast<int>(s2)));
            if (got2 != want2)
                fail("block-change planks id got " + std::to_string(got2) +
                     " want " + std::to_string(want2));
            if (data2 != 2)
                fail("block-change planks metadata got " + std::to_string(data2) + " want 2");

            const ChunkWriteStatus s_bad =
                chunk_writer_apply_block_change(&g_world, bcx, -4, bcz, state1);
            if (s_bad != ChunkWriteStatus::bad_chunk)
                fail("block-change out-of-range Y was not rejected");

            if (g_mismatches == before)
                std::printf("block_change_writer OK at (%d,%d,%d) remapped ids %u,%u\n",
                            bcx, y, bcz, static_cast<unsigned>(want1),
                            static_cast<unsigned>(want2));
        }
    }

    std::printf("\n===== integration summary =====\n");
    std::printf("joined=%d chunk_events=%d decode_errors=%d applied=%d verified=%d\n",
                joined ? 1 : 0, chunk_events, decode_errors, applied_chunks, verified_chunks);
    std::printf("block_checks=%lld data_checks=%lld mismatches=%d\n", g_block_checks,
                g_data_checks, g_mismatches);
    if (disconnected) std::printf("disconnected: %s\n", disconnect_reason.c_str());
    std::printf("session compression=%d unknown packets=%u err=%s\n",
                session.compression_threshold(), session.unknown_packet_count(),
                session.last_error().c_str());

    const bool ok = joined && chunk_events > 0 && decode_errors == 0 &&
                    applied_chunks > 0 && verified_chunks == applied_chunks &&
                    g_mismatches == 0;
    if (ok) {
        std::printf("INTEGRATION_OK\n");
        return 0;
    }
    std::printf("INTEGRATION_FAIL %s\n",
                g_first_error.empty() ? "(no chunks / not joined)" : g_first_error.c_str());
    return 3;
}
