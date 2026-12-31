#include "net/block_remap.h"

namespace och::net {

void remap_chunk_section_java18_to_och(std::uint8_t* blocks_4096) noexcept {
    if (blocks_4096 == nullptr) {
        return;
    }
    constexpr std::size_t k_section_cells = 16U * 16U * 16U;
    for (std::size_t i = 0U; i < k_section_cells; ++i) {
        blocks_4096[i] = block_java18_to_och(blocks_4096[i]);
    }
}

}  // namespace och::net
