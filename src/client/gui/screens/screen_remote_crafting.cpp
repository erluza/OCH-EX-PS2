#include "client/achievements.h"
#include <cmath>
#include <cstdint>

#include "client/gui/screens/abstract_container_screen.h"
#if defined(PLATFORM_3DS)
#include "client/gui/screens/ctr_panel.h"
#endif
#include "client/player/player.h"
#include "platform/audio/sound.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"

extern Level g_level;
bool g_remoteCraftOpen = false;

enum { G_OUT, G_MAT, G_INV, G_USE };

#if defined(PLATFORM_3DS)
static const LceGrid kGrids[] = {
    { 0,  1, 1, 236.0f,  68.0f, CTR_CELL, true },
    { 1,  3, 3,  68.0f,  40.0f, CTR_CELL, false },
    { 10, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 37, 9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
#else
static const LceGrid kGrids[] = {
    { 0,  1, 1, 169.0f,  51.0f, 36.0f, true  },
    { 1,  3, 3,  30.0f,  24.0f, 22.0f, false },
    { 10, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 37, 9, 1,  11.0f, 212.0f, 22.0f, false },
};
LARGE_GRIDS(kGridsLarge,
    { 0,  1, 1, 122.0f, 30.0f, 26.0f, true },
    { 1,  3, 3,  20.0f, 16.0f, 18.0f, false },
    { 10, 9, 3,   7.0f, 83.0f, 18.0f, false },
    { 37, 9, 1,   7.0f,141.0f, 18.0f, false });
#endif

static bool s_remote = false;
static std::uint8_t s_remote_window_id = 0;
static ItemInstance s_remote_slots[10];

struct LceRemoteCraftScreen : LceContainerScreen {
    LceRemoteCraftScreen() : LceContainerScreen(220.0f, 245.0f, kGrids, 4, G_INV, G_USE, G_USE) { LARGE(176.0f, 166.0f, kGridsLarge); }

    void initMenu(ContainerMenu& m) {
        m.count = 46;
        for (int i = 0; i < m.count; ++i) m.slots[i].setNull();
        m.carried.setNull();
    }

    void setClosed() {
        g_remoteCraftOpen = false;
        s_remote = false;
        s_remote_window_id = 0;
        for (int i = 0; i < 10; ++i) s_remote_slots[i].setNull();
    }

    bool valid() { return s_remote && g_remoteCraftOpen; }

    int sectionInDirection(int g, Tap dir, int* tx, int* ty) {
        int ng = g;
        switch (g) {
            case G_OUT:
                if (dir == TAP_LEFT) ng = G_MAT;
                else if (dir == TAP_DOWN) ng = G_INV;
                else if (dir == TAP_UP) ng = G_USE;
                break;
            case G_MAT:
                if (dir == TAP_RIGHT) ng = G_OUT;
                else if (dir == TAP_DOWN) ng = G_INV;
                else if (dir == TAP_UP) ng = G_USE;
                break;
            case G_INV:
                ng = (dir == TAP_DOWN) ? G_USE : (dir == TAP_UP) ? G_MAT : G_INV;
                break;
            case G_USE:
                ng = (dir == TAP_UP) ? G_INV : (dir == TAP_DOWN) ? G_MAT : G_USE;
                break;
        }
        if (ng == G_MAT && g == G_INV) *tx = (*tx < 3) ? 0 : (*tx < 6) ? 1 : 2;
        if (ng == G_MAT && g == G_USE) *tx = (*tx < 3) ? 0 : (*tx < 6) ? 1 : 2;
        updateSlotPosition(g, ng, dir, tx, ty, 0);
        return ng;
    }

    void loadOwn() {
        if (!s_remote) return;
        for (int i = 0; i < 10 && i < menu.count; ++i) {
            menu.slots[i] = s_remote_slots[i];
            if (menu.slots[i].isNull()) menu.slots[i].setNull();
        }
    }
    void writeOwn(int) {}

    void drawUnder(MenuState& s) {
        drawTitle(s, "Crafting");
        drawGridLabel(s, G_INV, "Inventory");
    }

    void remoteSetSlot(int slot, int blockId, int count, int damage) {
        if (slot >= 0 && slot < 10) {
            if (blockId < 0 || count <= 0) s_remote_slots[slot].setNull();
            else s_remote_slots[slot] = ItemInstance(static_cast<short>(blockId), static_cast<short>(count), static_cast<short>(damage));
        }
        if (slot < 0 || slot >= menu.count) return;
        if (blockId < 0 || count <= 0) { menu.slots[slot].setNull(); return; }
        menu.slots[slot] = ItemInstance(static_cast<short>(blockId), static_cast<short>(count), static_cast<short>(damage));
    }
};

static LceRemoteCraftScreen s_screen;
Screen& lceRemoteCraftScreen() { return s_screen; }

void lceRemoteCraftOpen(unsigned char windowId, const char* /*title*/) {
    s_remote = true;
    s_remote_window_id = windowId;
    for (int i = 0; i < 10; ++i) s_remote_slots[i].setNull();
    s_screen.openAsBlockScreen();
    g_remoteCraftOpen = true;
}

void lceRemoteCraftClose(unsigned char windowId) {
    if (!s_remote || s_remote_window_id != windowId) return;
    s_screen.removed();
    s_remote = false;
    s_remote_window_id = 0;
    g_remoteCraftOpen = false;
}

bool lceRemoteCraftIsOpen() { return s_remote && g_remoteCraftOpen; }
unsigned char lceRemoteCraftWindowId() { return s_remote_window_id; }

void lceRemoteCraftSetSlot(int slot, int blockId, int count, int damage) {
    if (!s_remote || !g_remoteCraftOpen) return;
    s_screen.remoteSetSlot(slot, blockId, count, damage);
}
void lceRemoteCraftClearSlot(int slot) { lceRemoteCraftSetSlot(slot, -1, 0, 0); }
