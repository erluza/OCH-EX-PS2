#include "client/achievements.h"
#include "render/render_manager.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>

#include "client/gui/screens/abstract_container_screen.h"
#include "client/gui/hud.h"
#include "client/gui/screens/menu.h"
#if defined(PLATFORM_3DS)
#include "client/gui/screens/ctr_panel.h"
#endif
#include "client/player/player.h"
#include "net/client_sync.h"
#include "platform/audio/sound.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"

extern Level g_level;
bool g_remoteSimpleContainerOpen = false;

enum { G_C0, G_C1, G_C2, G_INV, G_USE };

struct LayoutDef {
    int containerSlots;
    int ngrids;
    float panelW, panelH;
    const LceGrid* grids;
};

#if defined(PLATFORM_3DS)
static const LceGrid kCraft[] = {
    { 0,  1, 1, 236.0f,  68.0f, CTR_CELL, true },
    { 1,  3, 3,  68.0f,  40.0f, CTR_CELL, false },
    { 10, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 37, 9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
static const LceGrid kAnvil[] = {
    { 0, 1, 1,  34.0f, 80.0f, CTR_CELL, true },
    { 1, 1, 1, 122.0f, 80.0f, CTR_CELL, true },
    { 2, 1, 1, 251.0f, 80.0f, CTR_CELL, true },
    { 3, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 30,9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
static const LceGrid kEnchant[] = {
    { 0, 1, 1, 100.0f, 68.0f, CTR_CELL, true },
    { 1, 1, 1, 136.0f, 68.0f, CTR_CELL, true },
    { 2, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 29,9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
static const LceGrid kBeacon[] = {
    { 0, 1, 1, 160.0f, 68.0f, CTR_CELL, true },
    { 1, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 28,9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
static const LceGrid kVillager[] = {
    { 0, 1, 1, 100.0f, 68.0f, CTR_CELL, true },
    { 1, 1, 1, 136.0f, 68.0f, CTR_CELL, true },
    { 2, 1, 1, 200.0f, 68.0f, CTR_CELL, true },
    { 3, 9, 3, CTR_BAR_X, 132.0f, CTR_CELL, false },
    { 30,9, 1, CTR_BAR_X, CTR_BAR_Y, CTR_CELL, false },
};
#else
static const LceGrid kCraft[] = {
    { 0,  1, 1, 169.0f,  51.0f, 36.0f, true  },
    { 1,  3, 3,  30.0f,  24.0f, 22.0f, false },
    { 10, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 37, 9, 1,  11.0f, 212.0f, 22.0f, false },
};
static const LceGrid kAnvil[] = {
    { 0, 1, 1,  21.0f*22.0f/26.0f, 80.0f*22.0f/26.0f, 32.0f*22.0f/26.0f, true },
    { 1, 1, 1, 104.0f*22.0f/26.0f, 80.0f*22.0f/26.0f, 32.0f*22.0f/26.0f, true },
    { 2, 1, 1, 201.0f*22.0f/26.0f, 80.0f*22.0f/26.0f, 32.0f*22.0f/26.0f, true },
    { 3, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 30,9, 1,  11.0f, 212.0f, 22.0f, false },
};
static const LceGrid kEnchant[] = {
    { 0, 1, 1,  60.0f, 60.0f, 36.0f, true },
    { 1, 1, 1, 100.0f, 60.0f, 36.0f, true },
    { 2, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 29,9, 1,  11.0f, 212.0f, 22.0f, false },
};
static const LceGrid kBeacon[] = {
    { 0, 1, 1,  96.0f, 70.0f, 36.0f, true },
    { 1, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 28,9, 1,  11.0f, 212.0f, 22.0f, false },
};
static const LceGrid kVillager[] = {
    { 0, 1, 1,  50.0f, 60.0f, 36.0f, true },
    { 1, 1, 1,  90.0f, 60.0f, 36.0f, true },
    { 2, 1, 1, 150.0f, 60.0f, 36.0f, true },
    { 3, 9, 3,  11.0f, 137.0f, 22.0f, false },
    { 30,9, 1,  11.0f, 212.0f, 22.0f, false },
};
#endif

enum RemoteKind { RK_NONE, RK_CRAFT, RK_ANVIL, RK_ENCHANT, RK_BEACON, RK_VILLAGER };
static RemoteKind s_kind = RK_NONE;
static bool s_remote = false;
static std::uint8_t s_remote_window_id = 0;
static ItemInstance s_remote_slots[64];
static int s_remote_slot_count = 0;
static const char* s_title = "Container";
static int s_props[16];
static int s_prop_count = 0;
static char s_anvil_name[96] = "";
static int s_beacon_primary = 0;
static int s_beacon_secondary = 0;
static int s_trade_count = 0;
static int s_trade_selected = 0;
static och::net::proto47::TradeOffer s_trades[16];

// Generic remote special-control geometry (panel-relative coordinates).
static const float kAnvilNameX = 12.0f, kAnvilNameY = 25.0f;
static const float kAnvilNameW = 196.0f, kAnvilNameH = 12.0f;
static const float kEnchantX = 12.0f, kEnchantY = 98.0f;
static const float kEnchantW = 196.0f, kEnchantH = 10.0f, kEnchantGap = 2.0f;

static bool pointInRect(float x, float y, float rx, float ry, float rw, float rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static const LayoutDef* layoutFor(RemoteKind k) {
    static const LayoutDef craft { 10, 4, 220.0f, 245.0f, kCraft };
    static const LayoutDef anvil { 3,  5, 220.0f, 245.0f, kAnvil };
    static const LayoutDef enchant{ 2,  4, 220.0f, 245.0f, kEnchant };
    static const LayoutDef beacon{ 1,  3, 220.0f, 245.0f, kBeacon };
    static const LayoutDef vill  { 3,  5, 220.0f, 245.0f, kVillager };
    switch (k) {
        case RK_CRAFT: return &craft;
        case RK_ANVIL: return &anvil;
        case RK_ENCHANT: return &enchant;
        case RK_BEACON: return &beacon;
        case RK_VILLAGER: return &vill;
        default: return &craft;
    }
}

struct LceRemoteSimpleScreen : LceContainerScreen {
    const LayoutDef* def;
    LceRemoteSimpleScreen(const LayoutDef* d)
        : LceContainerScreen(d->panelW, d->panelH, d->grids, d->ngrids,
                             d->ngrids - 2, d->ngrids - 1, d->ngrids - 1), def(d) {}

    void initMenu(ContainerMenu& m) {
        m.count = def->containerSlots + 36;
        for (int i = 0; i < m.count; ++i) m.slots[i].setNull();
        m.carried.setNull();
    }

    void setClosed() {
        g_remoteSimpleContainerOpen = false;
        s_remote = false;
        s_kind = RK_NONE;
        s_remote_window_id = 0;
        s_remote_slot_count = 0;
        for (int i = 0; i < 64; ++i) s_remote_slots[i].setNull();
    }

    bool valid() { return s_remote && g_remoteSimpleContainerOpen; }

    int sectionInDirection(int g, Tap dir, int* tx, int* ty) {
        // Simple linear navigation across grids.
        int ng = g;
        const int last = def->ngrids - 1;
        if (dir == TAP_DOWN) ng = (g >= last) ? 0 : g + 1;
        else if (dir == TAP_UP) ng = (g <= 0) ? last : g - 1;
        updateSlotPosition(g, ng, dir, tx, ty, 0);
        return ng;
    }

    void loadOwn() {
        if (!s_remote) return;
        const int n = def->containerSlots;
        for (int i = 0; i < n && i < menu.count && i < 64; ++i) {
            menu.slots[i] = s_remote_slots[i];
            if (menu.slots[i].isNull()) menu.slots[i].setNull();
        }
    }
    void writeOwn(int) {}

    void clickPanel(float x, float y, int button, bool quick) override {
        (void)quick;
        if (button != 0) return;
        const float lx = x - px0, ly = y - py0;

        if (s_kind == RK_ANVIL &&
            pointInRect(lx, ly, kAnvilNameX, kAnvilNameY, kAnvilNameW, kAnvilNameH)) {
            startOsk(OSK_TARGET_ANVIL, "Rename Item", s_anvil_name, ItemInstance::MAX_NAME);
            return;
        }

        if (s_kind == RK_ENCHANT) {
            for (int i = 0; i < 3; ++i) {
                const float ry = kEnchantY + i * (kEnchantH + kEnchantGap);
                if (pointInRect(lx, ly, kEnchantX, ry, kEnchantW, kEnchantH)) {
                    if (i < s_prop_count && s_props[i] > 0) {
                        och::net::RemoteClient::instance().send_enchant_item(
                            s_remote_window_id, static_cast<std::uint8_t>(i));
                    }
                    return;
                }
            }
        }

        if (s_kind == RK_BEACON) {
            static const int kPrimary[5] = { 1, 3, 11, 8, 5 };
            for (int i = 0; i < 5; ++i) {
                const float bx = 10.0f + i * 40.0f;
                const float by = 26.0f;
                if (pointInRect(lx, ly, bx, by, 38.0f, 12.0f)) {
                    s_beacon_primary = kPrimary[i];
                    if (s_beacon_secondary != 0 && s_beacon_secondary != 10)
                        s_beacon_secondary = s_beacon_primary;
                    return;
                }
            }
            for (int i = 0; i < 3; ++i) {
                const float bx = 10.0f + i * 52.0f;
                const float by = 52.0f;
                if (pointInRect(lx, ly, bx, by, 50.0f, 12.0f)) {
                    if (i == 0) s_beacon_secondary = 0;
                    else if (i == 1) s_beacon_secondary = 10;
                    else s_beacon_secondary = s_beacon_primary;
                    return;
                }
            }
            if (pointInRect(lx, ly, 168.0f, 52.0f, 42.0f, 12.0f)) {
                och::net::RemoteClient::instance().send_beacon_effects(
                    s_beacon_primary, s_beacon_secondary);
                return;
            }
        }

        if (s_kind == RK_VILLAGER) {
            for (int i = 0; i < s_trade_count; ++i) {
                const float by = 18.0f + i * (s_trade_count > 10 ? 10.0f : 11.0f);
                if (pointInRect(lx, ly, 10.0f, by, 200.0f, 10.0f)) {
                    s_trade_selected = i;
                    och::net::RemoteClient::instance().send_select_trade(i);
                    return;
                }
            }
        }
    }

    bool extraInput(unsigned int pressed) override {
        // The name field is not an inventory slot; give console controllers a
        // direct shortcut to the same OSK used by mouse/touch clicks.
        if (s_kind == RK_ANVIL && (pressed & BTN_LTRIGGER)) {
            startOsk(OSK_TARGET_ANVIL, "Rename Item", s_anvil_name, ItemInstance::MAX_NAME);
            return true;
        }
        return false;
    }

    int extraHints(ButtonHint* h) override {
        if (s_kind == RK_ANVIL) {
            h[0] = ButtonHint{ BTN_ICON_L, BTN_LTRIGGER, "Rename" };
            return 1;
        }
        return 0;
    }

    void drawUnder(MenuState& s) {
        drawTitle(s, s_title);
        drawGridLabel(s, def->ngrids - 2, "Inventory");

        if (s_kind == RK_ANVIL) {
            const float nx = floorf(px0 + kAnvilNameX);
            const float ny = floorf(py0 + kAnvilNameY);
            guiFill(nx - 1.0f, ny - 1.0f, kAnvilNameW + 2.0f, kAnvilNameH + 2.0f, 0xFF323232u);
            guiFill(nx, ny, kAnvilNameW, kAnvilNameH, 0xFF646464u);
            const char* shown = s_anvil_name[0] ? s_anvil_name : "Select to rename";
            fontDrawTextClipped(&s.font, nx + 4.0f, ny + 2.0f, shown,
                                s_anvil_name[0] ? 0xFFFFFFFFu : 0xFFB0B0B0u,
                                1.0f, kAnvilNameW - 8.0f);
            if (s_prop_count > 0 && s_props[0] > 0) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "Cost: %d", s_props[0]);
                lceDrawLabel(s, kAnvilNameX, kAnvilNameY + kAnvilNameH + 2.0f,
                             kAnvilNameW, 8.0f, buf, LCE_ALIGN_RIGHT);
            }
        } else if (s_kind == RK_ENCHANT) {
            for (int i = 0; i < 3; ++i) {
                const float ry = kEnchantY + i * (kEnchantH + kEnchantGap);
                const bool available = i < s_prop_count && s_props[i] > 0;
                guiFill(px0 + kEnchantX, py0 + ry, kEnchantW, kEnchantH,
                        available ? 0xFFC6C6C6u : 0xFF8A8A8Au);
                char buf[96];
                const int level = i < s_prop_count ? s_props[i] : 0;
                std::snprintf(buf, sizeof(buf), "Enchant option %d    Level %d", i + 1, level);
                fontDrawTextClipped(&s.font, px0 + kEnchantX + 4.0f, py0 + ry + 1.0f, buf,
                                    available ? 0xFF202020u : 0xFF505050u,
                                    1.0f, kEnchantW - 8.0f);
            }
        } else if (s_kind == RK_BEACON) {
            static const int kPrimary[5] = { 1, 3, 11, 8, 5 }; // Speed,Haste,Resist,Jump,Strength
            static const char* kPrimaryName[5] = { "Speed", "Haste", "Resist", "Jump", "Stren" };
            const int level = s_prop_count > 0 ? s_props[0] : 0;
            char buf[64];
            std::snprintf(buf, sizeof(buf), "Beacon level: %d", level);
            lceDrawLabel(s, 10.0f, 6.0f, 200.0f, 8.0f, buf, LCE_ALIGN_LEFT);
            lceDrawLabel(s, 10.0f, 16.0f, 200.0f, 8.0f, "Primary", LCE_ALIGN_LEFT);
            for (int i = 0; i < 5; ++i) {
                const float bx = 10.0f + i * 40.0f;
                const float by = 26.0f;
                const bool sel = (s_beacon_primary == kPrimary[i]);
                guiFill(px0 + bx, py0 + by, 38.0f, 12.0f, sel ? 0xFF6FAF6Fu : 0xFF8A8A8Au);
                fontDrawTextClipped(&s.font, px0 + bx + 2.0f, py0 + by + 2.0f,
                                    kPrimaryName[i], 0xFF101010u, 1.0f, 34.0f);
            }
            lceDrawLabel(s, 10.0f, 42.0f, 200.0f, 8.0f, "Secondary", LCE_ALIGN_LEFT);
            const char* secNames[3] = { "None", "Regen", "Pwr II" };
            for (int i = 0; i < 3; ++i) {
                const float bx = 10.0f + i * 52.0f;
                const float by = 52.0f;
                const bool sel = (i == 0) ? (s_beacon_secondary == 0)
                               : (i == 1) ? (s_beacon_secondary == 10)
                                          : (s_beacon_secondary != 0 && s_beacon_secondary == s_beacon_primary);
                guiFill(px0 + bx, py0 + by, 50.0f, 12.0f, sel ? 0xFF6FAF6Fu : 0xFF8A8A8Au);
                fontDrawTextClipped(&s.font, px0 + bx + 2.0f, py0 + by + 2.0f,
                                    secNames[i], 0xFF101010u, 1.0f, 46.0f);
            }
            guiFill(px0 + 168.0f, py0 + 52.0f, 42.0f, 12.0f, 0xFFC6C6C6u);
            fontDrawTextClipped(&s.font, px0 + 172.0f, py0 + 54.0f, "Done", 0xFF202020u, 1.0f, 34.0f);
        } else if (s_kind == RK_VILLAGER) {
            lceDrawLabel(s, 10.0f, 6.0f, 200.0f, 8.0f, "Trades (tap to select)", LCE_ALIGN_LEFT);
            for (int i = 0; i < s_trade_count; ++i) {
                const float by = 18.0f + i * (s_trade_count > 10 ? 10.0f : 11.0f);
                const bool sel = (i == s_trade_selected);
                guiFill(px0 + 10.0f, py0 + by, 200.0f, 10.0f,
                        sel ? 0xFF6FAF6Fu : (s_trades[i].disabled ? 0xFF707070u : 0xFF9A9A9Au));
                char buf[96];
                const auto& t = s_trades[i];
                std::snprintf(buf, sizeof(buf), "#%d in:%d%s -> out:%d x%d  %d/%d",
                              i + 1, (int)t.input1.block_id, t.has_second ? "+2" : "",
                              (int)t.output.block_id, (int)t.output.count, (int)t.uses, (int)t.max_uses);
                fontDrawTextClipped(&s.font, px0 + 12.0f, py0 + by + 1.0f, buf,
                                    0xFF101010u, 1.0f, 196.0f);
            }
        }
    }

    void remoteSetSlot(int slot, int blockId, int count, int damage) {
        if (slot >= 0 && slot < 64) {
            if (blockId < 0 || count <= 0) s_remote_slots[slot].setNull();
            else s_remote_slots[slot] = ItemInstance(static_cast<short>(blockId), static_cast<short>(count), static_cast<short>(damage));
        }
        if (slot < 0 || slot >= menu.count) return;
        if (blockId < 0 || count <= 0) { menu.slots[slot].setNull(); return; }
        menu.slots[slot] = ItemInstance(static_cast<short>(blockId), static_cast<short>(count), static_cast<short>(damage));
    }
};

static LceRemoteSimpleScreen s_craft(layoutFor(RK_CRAFT));
static LceRemoteSimpleScreen s_anvil(layoutFor(RK_ANVIL));
static LceRemoteSimpleScreen s_enchant(layoutFor(RK_ENCHANT));
static LceRemoteSimpleScreen s_beacon(layoutFor(RK_BEACON));
static LceRemoteSimpleScreen s_villager(layoutFor(RK_VILLAGER));

static LceRemoteSimpleScreen& screenFor(RemoteKind k) {
    switch (k) {
        case RK_ANVIL: return s_anvil;
        case RK_ENCHANT: return s_enchant;
        case RK_BEACON: return s_beacon;
        case RK_VILLAGER: return s_villager;
        case RK_CRAFT:
        default: return s_craft;
    }
}

static void openKind(RemoteKind k, unsigned char windowId, const char* title) {
    s_kind = k;
    s_remote = true;
    s_remote_window_id = windowId;
    const LayoutDef* def = layoutFor(k);
    s_remote_slot_count = def->containerSlots;
    s_title = title && title[0] ? title : (k == RK_ANVIL ? "Anvil" : k == RK_ENCHANT ? "Enchant" : k == RK_BEACON ? "Beacon" : k == RK_VILLAGER ? "Villager" : "Crafting");
    for (int i = 0; i < 64; ++i) s_remote_slots[i].setNull();
    for (int i = 0; i < 16; ++i) s_props[i] = 0;
    s_prop_count = 0;
    s_anvil_name[0] = '\0';
    s_beacon_primary = 0;
    s_beacon_secondary = 0;
    s_trade_count = 0;
    s_trade_selected = 0;
    screenFor(k).openAsBlockScreen();
    g_remoteSimpleContainerOpen = true;
}

Screen& lceRemoteCraftScreen() { return s_craft; }
bool g_remoteCraftOpen = false; // legacy symbol, unused by new path

void lceRemoteCraftOpen(unsigned char windowId, const char* title) { g_remoteCraftOpen = false; openKind(RK_CRAFT, windowId, title); }
void lceRemoteCraftClose(unsigned char windowId) {
    if (!s_remote || s_remote_window_id != windowId) return;
    screenFor(s_kind).removed();
    g_remoteSimpleContainerOpen = false;
    s_remote = false; s_kind = RK_NONE; s_remote_window_id = 0; s_remote_slot_count = 0; s_prop_count = 0;
}
bool lceRemoteCraftIsOpen() { return s_remote && g_remoteSimpleContainerOpen && s_kind == RK_CRAFT; }
unsigned char lceRemoteCraftWindowId() { return s_remote_window_id; }
void lceRemoteCraftSetSlot(int slot, int blockId, int count, int damage) { if (!s_remote || s_kind != RK_CRAFT) return; screenFor(s_kind).remoteSetSlot(slot, blockId, count, damage); }
void lceRemoteCraftClearSlot(int slot) { lceRemoteCraftSetSlot(slot, -1, 0, 0); }

void lceRemoteSimpleOpen(const char* type, unsigned char windowId, const char* title) {
    RemoteKind k = RK_NONE;
    if (!type) return;
    if (type[0] == 'm') { // minecraft:*
        const char* t = type;
        if (std::strcmp(t, "minecraft:anvil") == 0) k = RK_ANVIL;
        else if (std::strcmp(t, "minecraft:enchanting_table") == 0) k = RK_ENCHANT;
        else if (std::strcmp(t, "minecraft:beacon") == 0) k = RK_BEACON;
        else if (std::strcmp(t, "minecraft:villager") == 0) k = RK_VILLAGER;
        else if (std::strcmp(t, "minecraft:crafting_table") == 0) k = RK_CRAFT;
    }
    if (k == RK_NONE) return;
    openKind(k, windowId, title);
}

void lceRemoteSimpleClose(unsigned char windowId) {
    if (!s_remote || s_remote_window_id != windowId) return;
    screenFor(s_kind).removed();
    g_remoteSimpleContainerOpen = false;
    s_remote = false; s_kind = RK_NONE; s_remote_window_id = 0; s_remote_slot_count = 0; s_prop_count = 0;
}
bool lceRemoteSimpleIsOpen() { return s_remote && g_remoteSimpleContainerOpen && s_kind != RK_CRAFT; }
bool lceRemoteSimpleAnyOpen() { return s_remote && g_remoteSimpleContainerOpen; }
unsigned char lceRemoteSimpleWindowId() { return s_remote_window_id; }
int lceRemoteSimpleContainerSlots() { return s_remote_slot_count; }
void lceRemoteSimpleSetSlot(int slot, int blockId, int count, int damage) { if (!s_remote) return; screenFor(s_kind).remoteSetSlot(slot, blockId, count, damage); }
void lceRemoteSimpleClearSlot(int slot) { lceRemoteSimpleSetSlot(slot, -1, 0, 0); }

void lceRemoteSimpleSetProperty(int property, int value) {
    if (!s_remote || property < 0 || property >= 16) return;
    s_props[property] = value;
    if (property + 1 > s_prop_count) s_prop_count = property + 1;
    if (s_kind == RK_BEACON) {
        // 1.8 beacon: 0=levels, 1=primary, 2=secondary.
        if (property == 1) s_beacon_primary = value;
        if (property == 2) s_beacon_secondary = value;
    }
}

void lceRemoteSimpleSetTradeList(const void* tradeListPacket) {
    if (!tradeListPacket) { s_trade_count = 0; s_trade_selected = 0; return; }
    const auto& pkt = *static_cast<const och::net::proto47::TradeListPacket*>(tradeListPacket);
    s_trade_count = (int)pkt.trades.size();
    if (s_trade_count > 12) s_trade_count = 12;
    for (int i = 0; i < s_trade_count; ++i) s_trades[i] = pkt.trades[(std::size_t)i];
    if (s_trade_selected >= s_trade_count) s_trade_selected = 0;
}

bool lceRemoteAnvilIsOpen() {
    return s_remote && g_remoteSimpleContainerOpen && s_kind == RK_ANVIL;
}

void lceRemoteAnvilSetName(const char* utf8) {
    if (!lceRemoteAnvilIsOpen() || !utf8) return;
    std::snprintf(s_anvil_name, sizeof(s_anvil_name), "%s", utf8);
    och::net::RemoteClient::instance().send_anvil_item_name(s_anvil_name);
}
