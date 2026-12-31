#ifndef OCH_EX_NET_BLOCK_REMAP_H
#define OCH_EX_NET_BLOCK_REMAP_H

#include <array>
#include <cstdint>

namespace och::net {

constexpr std::int32_t k_och_chunk_height = 128;
constexpr std::int32_t k_java18_chunk_height = 256;
constexpr std::uint16_t k_och_section_mask = 0x00FFU;  // Sections 0..7 (y = 0..127)

namespace detail {

constexpr std::array<std::uint8_t, 256> build_java18_to_och_table() noexcept {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t i = 0U; i < table.size(); ++i) {
        table[i] = static_cast<std::uint8_t>(i);
    }

    // Verified mismatches against src/world/level/chunk/chunk.h:
    // Java 1.8: 125 = double_wooden_slab, 126 = wooden_slab, 157 = activator_rail, 158 = dropper
    // OCH-EX:   125 = BLOCK_ACTIVATOR_RAIL, 126 = BLOCK_DROPPER,
    //           157 = BLOCK_WOOD_SLAB_DOUBLE, 158 = BLOCK_WOOD_SLAB
    table[125] = 157;
    table[126] = 158;
    table[157] = 125;
    table[158] = 126;

    // Java 1.8 barrier block (166) has no direct equivalent in OCH-EX.
    table[166] = 0;  // Map barrier -> air (or invisible bedrock 95 in a future pass)

    // Java 1.8 double_plant (175: sunflower/lilac/double tallgrass/large fern/
    // rose bush/peony) has no two-block plant in this engine. The lower half is
    // represented by the ordinary cross plant BLOCK_TALLGRASS; the upper half
    // is metadata-flagged and is dropped by remap_java18_block_state().
    table[175] = 31;  // BLOCK_TALLGRASS
    return table;
}

constexpr std::array<std::uint8_t, 256> build_och_to_java18_table() noexcept {
    std::array<std::uint8_t, 256> table{};
    for (std::size_t i = 0U; i < table.size(); ++i) {
        table[i] = static_cast<std::uint8_t>(i);
    }

    table[125] = 157;
    table[126] = 158;
    table[157] = 125;
    table[158] = 126;

    // OCH-EX BLOCK_BEETROOT (244) does not exist in Java 1.8; fall back to wheat (59).
    table[244] = 59;
    return table;
}

inline constexpr auto k_java18_to_och = build_java18_to_och_table();
inline constexpr auto k_och_to_java18 = build_och_to_java18_table();

}  // namespace detail

constexpr std::uint8_t block_java18_to_och(std::uint8_t java_block_id) noexcept {
    return detail::k_java18_to_och[java_block_id];
}

constexpr std::uint8_t block_och_to_java18(std::uint8_t och_block_id) noexcept {
    return detail::k_och_to_java18[och_block_id];
}

// A Java 1.8 block state after both ID and metadata adaptation. Metadata must
// be remapped together with the ID: double_plant stores its upper-half bit in
// metadata, and passing that nibble through unchanged selects invalid plant
// variants in the engine.
struct RemappedBlockState {
    std::uint8_t id{0};
    std::uint8_t metadata{0};
};

constexpr RemappedBlockState remap_java18_block_state(std::uint8_t java_id,
                                                      std::uint8_t java_meta) noexcept {
    if (java_id == 175) {  // minecraft:double_plant
        // Bit 0x8 marks the upper half. It has no standalone engine block;
        // writing another cross plant there would produce a floating second
        // tuft. Keep only the lower half as ordinary tall grass/fern.
        if ((java_meta & 0x8U) != 0U) return {0, 0};

        // Lower-half variant bits: 2 = double tallgrass, 3 = large fern.
        // Other decorative double flowers intentionally fall back to common
        // tall grass rather than an unmapped/stone-looking ID.
        const std::uint8_t variant = static_cast<std::uint8_t>(java_meta & 0x7U);
        return {31, static_cast<std::uint8_t>(variant == 3U ? 2U : 1U)};
    }

    return {block_java18_to_och(java_id), java_meta};
}

constexpr std::uint16_t clamp_section_mask_128(std::uint16_t java_section_mask) noexcept {
    return static_cast<std::uint16_t>(java_section_mask & k_och_section_mask);
}

constexpr bool y_in_och_bounds(std::int32_t y) noexcept {
    return y >= 0 && y < k_och_chunk_height;
}

// Compile-time proofs for known ID swaps.
static_assert(block_java18_to_och(125) == 157, "Java 1.8 double_wooden_slab -> OCH 157");
static_assert(block_java18_to_och(126) == 158, "Java 1.8 wooden_slab -> OCH 158");
static_assert(block_java18_to_och(157) == 125, "Java 1.8 activator_rail -> OCH 125");
static_assert(block_java18_to_och(158) == 126, "Java 1.8 dropper -> OCH 126");
static_assert(block_och_to_java18(block_java18_to_och(125)) == 125, "125 round-trip");
static_assert(block_och_to_java18(block_java18_to_och(126)) == 126, "126 round-trip");
static_assert(block_och_to_java18(244) == 59, "OCH beetroot -> Java 1.8 wheat fallback");
static_assert(block_java18_to_och(175) == 31, "Java double_plant -> OCH tallgrass");
static_assert(remap_java18_block_state(175, 2).id == 31 &&
              remap_java18_block_state(175, 2).metadata == 1,
              "double tallgrass lower -> common tallgrass");
static_assert(remap_java18_block_state(175, 3).metadata == 2,
              "large fern lower -> fern metadata");
static_assert(remap_java18_block_state(175, 10).id == 0,
              "double_plant upper half -> air");

void remap_chunk_section_java18_to_och(std::uint8_t* blocks_4096) noexcept;

}  // namespace och::net

#endif  // OCH_EX_NET_BLOCK_REMAP_H
