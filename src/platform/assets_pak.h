#pragma once

#include <cstddef>
#include <cstdint>

// Reader for the MCPK assets.pak container written by
// tools/make_assets_pak.py (same layout as OptiCraft Heritage's
// scripts/make_pak.py + PakArchive.h).
//
// One uncompressed file holding the whole base data/ tree ("data/..."
// keys): a sorted table of (hash, name, offset, size) up front, file
// bytes behind it at 64-byte boundaries. Lookups bisect the in-memory
// table on the 32-bit FNV-1a hash of the lowercased key; entry bytes are
// fetched with a positioned read on a short-lived handle, so no shared
// handle needs locking. This keeps loading a texture or image from
// walking the FAT directory chain of the loose data/ tree file by file.
//
// The pak is probed lazily on first use: next to the data/ folder the
// requested path lives in (".../assets.pak" beside ".../data/..."), then
// "assets.pak" in the working directory. When no pak is found (or it does
// not contain the key), callers fall back to loose files unchanged.

// Key as the caller has it: a game-relative key ("data/images/x.png"), an
// assetPath() result ("mass:/MCOLDGEN/data/images/x.png", "./data/x.png",
// "ms0:/PSP/GAME/MCPSP/data/x.png", ...) or any path containing "/data/".
// Slashes either way; matching is case-insensitive.
bool assetsPakHas(const char* keyOrPath);

// The whole entry as a malloc'd buffer (caller frees), or nullptr when
// there is no pak or the key is not in it. *outSize may be nullptr.
unsigned char* assetsPakReadAll(const char* keyOrPath, std::size_t* outSize);
