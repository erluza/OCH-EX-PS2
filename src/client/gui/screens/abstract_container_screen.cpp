
#include "world/level/local_players.h"
#if defined(PLATFORM_3DS)
#include "render/c3d/ctr_screens.h"
#include "client/gui/screens/ctr_panel.h"
#endif
#include "client/achievements.h"
#include "render/render_manager.h"
#include "world/item/enchantment/enchantment.h"
#include "world/item/potion_item.h"
#include <cstring>
#include "platform/input.h"
#include "platform/time.h"
#include <cmath>

#include "client/gui/screens/abstract_container_screen.h"
#include "net/client_sync.h"
#include "net/proto47.h"

extern bool g_remoteWorld;
#include "world/item/armor_item.h"
#include "client/player/player.h"
#include "client/gui/hud.h"
#include "gpu/sprite.h"
#include "gpu/gui_atlas.h"
#include "platform/audio/sound.h"
#include "world/inventory/inventory.h"
#include "world/level/level.h"
#include "world/entity/local_player.h"
#include "client/gui/game_hints.h"
#include "client/gui/screens/lce/lce_assets.h"
#if defined(PLATFORM_ANDROID)
#include "platform/android/android.h"
int g_panelSize = 0;

float g_openPanelW = 0.0f;
void guiPanelFocus(float y, float w, float h) {
    g_openPanelW = w;
    if (g_panelSize && inputTouchActive()) glesUiFocus(w, y + h / 2.0f, h);
}

bool guiPanelMakesRoom(float w) {
    int sw, sh; float l, t, r, b;
    androidScreen(&sw, &sh);
    glesToCanvas(0, 0, &l, &t); glesToCanvas((float)sw, (float)sh, &r, &b);
    return HINT_POPUP_X - 8.0f - w >= fmaxf(l, 0.0f) + 4.0f && HINT_POPUP_X + HINT_POPUP_W <= r - 4.0f;
}
static bool bigPanels() { return 22 * glesUiPlainScale() < 0.12f * androidDpi(); }
#endif

static unsigned int rgbToAbgr(int rgb) {
    return 0xFF000000u | ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF);
}

static void colourList(char* out, int cap, const char* head, const unsigned char* c, int n) {
    static const char* const kDye[16] = { "Black", "Red", "Green", "Brown", "Blue", "Purple", "Cyan", "Light Gray",
                                          "Gray", "Pink", "Lime", "Yellow", "Light Blue", "Magenta", "Orange", "White" };
    int len = snprintf(out, cap, "%s", head);
    for (int i = 0; i < n && len < cap; i++) len += snprintf(out + len, cap - len, i ? ", %s" : "%s", kDye[c[i] & 15]);
}
static int fireworkText(const ItemInstance& it, char (*store)[64], unsigned int* colour, int maxLines) {
    static const char* const kType[5] = { "Small Ball", "Large Ball", "Star-shaped", "Creeper-shaped", "Burst" };
    Firework f;
    int n = 0;
    if (!fireworkGet(it.extra, &f)) return 0;
    const char* in = "";
    if (it.id == ITEM_FIREWORKS) { snprintf(store[n++], 64, "Flight Duration: %d", f.flight); in = "  "; }
    for (int i = 0; i < f.n && n + 5 <= maxLines; i++) {
        const FireworkStar& s = f.star[i];
        snprintf(store[n++], 64, "%s", s.type < 5 ? kType[s.type] : "Unknown Shape");
        colourList(store[n++], 64, in, s.color, s.nColors);
        if (s.nFade) { char head[16]; snprintf(head, sizeof head, "%sFade to ", in); colourList(store[n++], 64, head, s.fade, s.nFade); }
        if (s.trail)   snprintf(store[n++], 64, "%sTrail", in);
        if (s.flicker) snprintf(store[n++], 64, "%sTwinkle", in);
    }
    for (int i = 0; i < n; i++) colour[i] = 0xFFAAAAAAu;
    return n;
}

static void drawItemTooltip(MenuState& s, Font& font, const ItemInstance& it, float tx, float ty) {
    const float U = UI_SCALE;
    const char* name = getHoverName(it);
    if (!name || !name[0]) return;
    const int MAXL = 20;
    char store[MAXL][64];
    unsigned int colour[MAXL];
    int n = 0;

    if (it.id == ITEM_POTION) {
        char extra[256] = "";
        int harmful = PotionItem::hoverText(it.data, extra, sizeof extra);
        for (char* p = extra; *p && n < MAXL; ) {
            char* nl = strchr(p, '\n');
            if (nl) *nl = 0;
            snprintf(store[n], sizeof store[n], "%s", p);
            colour[n] = (harmful >> n) & 1 ? 0xFF5555FFu : 0xFFAAAAAAu;
            n++;
            if (!nl) break;
            p = nl + 1;
        }
    }
    if (it.id == ITEM_WRITTEN_BOOK && bookAuthor(it)[0]) {
        snprintf(store[n], sizeof store[n], "by %s", bookAuthor(it));
        colour[n++] = 0xFFAAAAAAu;
    }
    if (it.id == ITEM_FIREWORKS || it.id == ITEM_FIREWORKS_CHARGE) n = fireworkText(it, store, colour, MAXL);

    for (int i = 0; i < it.enchCount && n < MAXL; i++) {
        if (it.storedEnch != (it.id == ITEM_ENCHANTED_BOOK)) break;
        const Enchantment* e = Enchantment::byId(it.ench[i][0]);
        if (!e) continue;
        e->getFullname(it.ench[i][1], store[n], sizeof store[n]);
        colour[n++] = 0xFFFFFFFFu;
    }
#if defined(PLATFORM_3DS)
    (void)U; (void)s; (void)tx; (void)ty;
    for (int i = 0; i < n; i++) fontDrawTextShadow(&font, 46, CTR_Y0 + 8 + 10 * i, store[i], colour[i], 1.0f);
#else
    float tw = (float)fontTextWidth(&font, name);
    for (int i = 0; i < n; i++) { float lw = (float)fontTextWidth(&font, store[i]); if (lw > tw) tw = lw; }
    float pw = tw + 8.0f, ph = 16.0f + 10.0f * n;
    const float right = 480.0f;
    if (tx + pw > right) tx = right - pw;
    drawNinePatch(s, LA_TIP, LA_TIP_CORNER, tx / U, ty / U, pw / U, ph / U,
                  LA_TIP_CORNER / U, 0xFFFFFFFFu, &s.guiAtlas);
    Item* item = it.getItem();
    int title = it.hasCustomHoverName() ? 0xFFB82E : item ? item->getRarityColor(it) : Item::RARITY_COMMON;
    fontDrawText(&font, tx + 4.0f, ty + 4.0f, name, rgbToAbgr(title), 1.0f);
    for (int i = 0; i < n; i++)
        fontDrawText(&font, tx + 4.0f, ty + 14.0f + 10.0f * i, store[i], colour[i], 1.0f);
#endif
}

extern Level g_level;

static const float POINTER_STEP   = 13.0f * 0.6f * LCE_K;
static const float POINTER_SIZE   = 26.0f * LCE_K;
static const int   RAMP_TICKS     = 7;
static const int   TAP_TICKS      = 15;
static const float TAP_THRESHOLD  = 0.3f;

static const float STICK_DEADZONE = 0.2f;

static const int   SNAP_IDLE_STEPS = 8;

LceContainerScreen::LceContainerScreen(float w, float h, const LceGrid* g, int n,
                                       int inv, int use, int start)
#if defined(PLATFORM_3DS)
    : panelW(320.0f + 0 * w), panelH(240.0f + 0 * h), px0(CTR_X0), py0(CTR_Y0),
#else
    : panelW(w), panelH(h), px0(floorf((480.0f - w) / 2.0f)),

      py0(fminf(floorf((272.0f - h) / 2.0f), UI_PANEL_BOTTOM - h)),
#endif
      ptrX(0), ptrY(0), grids(g), ngrids(n), invGrid(inv), useGrid(use), startGrid(start),
      inputTicks(0), idleSteps(0), tap(TAP_NO_INPUT), curGrid(-1), curX(-1), curY(-1),
      active(false) {
#if defined(PLATFORM_TV)
    fits[0] = { w, h, g };
    fits[1].g = 0;
#endif
}

void LceContainerScreen::fit() {
#if defined(PLATFORM_TV)
    const int k = UI_BIG && fits[1].g ? 1 : 0;
    if (grids == fits[k].g) return;
    grids = fits[k].g;
    panelW = fits[k].w; panelH = fits[k].h;
    px0 = floorf((480.0f - panelW) / 2.0f);
    py0 = fminf(floorf((272.0f - panelH) / 2.0f), UI_PANEL_BOTTOM - panelH);
    if (active) { if (curGrid < 0) { curGrid = startGrid; curX = curY = 0; } centreOf(curGrid, curX, curY); }
#endif
}

void LceContainerScreen::slotRect(int i, float* x, float* y, float* cell) const {
    for (int k = 0; k < ngrids; ++k) {
        const LceGrid& g = grids[k];
        int j = i - g.first;
#if defined(PLATFORM_3DS)
        j -= topOf(k) * g.cols;
#endif
        if (j < 0 || j >= g.cols * g.rows) continue;
        *x = px0 + g.x + g.cell * (j % g.cols);
        *y = py0 + g.y + g.cell * (j / g.cols);
        if (cell) *cell = g.cell;
        return;
    }
    *x = *y = -100.0f; if (cell) *cell = 0.0f;
}

void LceContainerScreen::centreOf(int grid, int cx, int cy) {
    const LceGrid& g = grids[grid];
    ptrX = px0 + g.x + g.cell * cx + floorf(g.cell / 2.0f);
    ptrY = py0 + g.y + g.cell * cy + floorf(g.cell / 2.0f);
}

int LceContainerScreen::slotUnder(float x, float y, int* grid, int* sx, int* sy) const {
    for (int k = 0; k < ngrids; ++k) {
        const LceGrid& g = grids[k];
        float gx = px0 + g.x, gy = py0 + g.y;
        if (x < gx || y < gy || x > gx + g.cell * g.cols || y > gy + g.cell * g.rows) continue;
        int cx = (int)((x - gx) / g.cell), cy = (int)((y - gy) / g.cell);
        if (cx >= g.cols) cx = g.cols - 1;
        if (cy >= g.rows) cy = g.rows - 1;
        if (grid) { *grid = k; *sx = cx; *sy = cy; }
#if defined(PLATFORM_3DS)
        cy += topOf(k);
#endif
        return g.first + cy * g.cols + cx;
    }
    return -1;
}

bool LceContainerScreen::outsidePanel(float x, float y) const {
    return x < px0 || x > px0 + panelW || y < py0 || y > py0 + panelH;
}

bool LceContainerScreen::isPlayerSlot(int i) const {
    const LceGrid& b = grids[useGrid];
    if (i >= b.first && i < b.first + 9) return true;
    if (invGrid < 0) return false;
    const LceGrid& a = grids[invGrid];
    return i >= a.first && i < a.first + 27;
}
int LceContainerScreen::storageIndex(int i) const {
    int first = g_level.player->inventory->firstGridSlot();
    const LceGrid& use = grids[useGrid];
    if (i >= use.first && i < use.first + 9) return first + (i - use.first);
    return first + 9 + (i - grids[invGrid].first);
}

void LceContainerScreen::load() {
    Inventory* inv = g_level.player->inventory;
    for (int i = 0; i < menu.count; ++i) {
        if (!isPlayerSlot(i)) continue;
        ItemInstance* it = inv->getItem(storageIndex(i));
        menu.slots[i] = it ? *it : ItemInstance();
        if (menu.slots[i].isNull()) menu.slots[i].setNull();
    }
    loadOwn();
    for (int i = 0; i < menu.count; ++i) loaded[i] = menu.slots[i];
}

void LceContainerScreen::writeBack() {
    Inventory* inv = g_level.player->inventory;
    for (int i = 0; i < menu.count; ++i) {
        ItemInstance& now = menu.slots[i];
        const ItemInstance& was = loaded[i];
        if (now.matches(&was) && now.count == was.count) continue;
        if (isPlayerSlot(i)) inv->setItem(storageIndex(i), now.isNull() ? nullptr : &now);
        else                 writeOwn(i);
    }
    for (int i = 0; i < menu.count; ++i) loaded[i] = menu.slots[i];
}

LceContainerScreen* LceContainerScreen::s_open = 0;
PLAYER_STATE_AS(s_open, LceContainerScreen::s_open)

namespace {
// The screen whose handleInput() ran most recently. Block containers also
// publish themselves through s_open; the plain player inventory does not.
LceContainerScreen* s_activeInput = 0;

och::net::proto47::SlotData remoteEmptySlotData() {
    och::net::proto47::SlotData d;
    d.block_id = -1;
    d.count = 0;
    d.damage = 0;
    return d;
}

och::net::proto47::SlotData remoteSlotData(const ItemInstance& it) {
    och::net::proto47::SlotData d = remoteEmptySlotData();
    if (!it.isNull() && it.id != 0 && it.count > 0) {
        d.block_id = static_cast<std::int16_t>(it.id);
        d.count = static_cast<std::uint8_t>(it.count > 255 ? 255 : it.count);
        d.damage = static_cast<std::uint16_t>(it.data);
    }
    return d;
}

// Protocol 47's C0E "clicked item" is the stack returned by the common
// Container.slotClick() implementation, not always the visible slot stack.
// Only modes 0/1 on a real slot return that slot's pre-click stack; number-key,
// middle-clone, drop, drag and double-click packets carry an empty slot, and
// mode 0 on -999 (outside) also carries empty.
och::net::proto47::SlotData remoteClickedData(std::uint8_t mode, int slot,
                                              const ItemInstance& slotItem) {
    if ((mode == 0 || mode == 1) && slot >= 0 && !slotItem.isNull())
        return remoteSlotData(slotItem);
    return remoteEmptySlotData();
}
}  // namespace

void LceContainerScreen::setRemoteCarried(int blockId, int count, int damage) {
    LceContainerScreen* self = (s_open && s_open->active) ? s_open : s_activeInput;
    if (!self || !self->active) return;
    if (blockId < 0 || count <= 0) self->menu.carried.setNull();
    else self->menu.carried = ItemInstance(static_cast<short>(blockId),
                                          static_cast<short>(count),
                                          static_cast<short>(damage));
}

void LceContainerScreen::removed() {
    if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
        const std::uint8_t wid = och::net::RemoteClient::instance().active_window_id();
        if (wid != 0) {
            if (!menu.carried.isNull()) {
                // Left-click outside (-999, mode 0) drops the whole cursor
                // stack. The packet's clicked item is empty for outside clicks.
                och::net::RemoteClient::instance().send_click_window(
                    wid, -999, 0, 0, remoteEmptySlotData());
            }
            och::net::RemoteClient::instance().send_close_window(wid);
        }
    } else if (g_level.player && !menu.carried.isNull()) {
        g_level.player->drop(new ItemInstance(menu.carried));
    }
    menu.carried.setNull();
    active = false;
}

void LceContainerScreen::open() {
    fit();
    if (active) return;
    active = true;
    initMenu(menu);
#if defined(PLATFORM_3DS)
    gridTop[0] = gridTop[1] = 0;
#endif

    curGrid = startGrid; curX = 0; curY = 0;
    centreOf(startGrid, 0, 0);
    inputTicks = 0; idleSteps = 0; tap = TAP_NO_INPUT;
    remoteDragArmed = remoteDragDragging = false;
    remoteDragCount = 0;
    remoteDragButton = 0;
#if defined(PLATFORM_ANDROID)
    dragging = dragged = dragOver = false;
#endif
}

void LceContainerScreen::pointAt(int grid, int cx, int cy) {
    curGrid = grid; curX = cx; curY = cy;
    centreOf(grid, cx, cy);
    idleSteps = SNAP_IDLE_STEPS;
}

void LceContainerScreen::click(int slot, int button, bool quick) {
    const bool valid = slot >= 0 && slot < menu.count;
    const int colour = valid ? menu.slots[slot].customColor : -1, id = valid ? menu.slots[slot].id : 0;
    static int s_lastSlot = -9999;
    static int s_lastBtn = -1;
    static float s_lastTime = -1000.0f;
    if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
        std::uint8_t mode = quick ? 1 : 0;
        const std::uint8_t btn = button ? 1 : 0;
        // Double-click (mode 6, button 0) for quick pickup on repeated left
        // click. Use wall-clock time: inputTicks is the stick-ramp counter and
        // is reset every frame for mouse/keyboard input.
        const float nowClick = nowSeconds();
        if (!quick && button == 0 && valid && slot == s_lastSlot && s_lastBtn == 0 &&
            (nowClick - s_lastTime) <= 0.25f) {
            mode = 6;
        }
        s_lastSlot = valid ? slot : -999;
        s_lastBtn = button;
        s_lastTime = nowClick;
        const och::net::proto47::SlotData clicked =
            remoteClickedData(mode, valid ? slot : -999,
                              valid ? menu.slots[slot] : ItemInstance());
        const std::uint8_t wid = och::net::RemoteClient::instance().active_window_id();
        const std::int16_t protoSlot = valid ? static_cast<std::int16_t>(slot) : static_cast<std::int16_t>(-999);
        och::net::RemoteClient::instance().send_click_window(wid, protoSlot, btn, mode, clicked);
        // For remote windows, trust server S30/S2F authoritative slot updates.
        // Keep only simple mode-0 local prediction for responsiveness.
        if (mode != 0) {
            if (valid && menu.slots[slot].id == id && menu.slots[slot].customColor != colour) achievementsOnDyed(id);
            return;
        }
        menu.clicked(slot, button, quick);
        if (valid && menu.slots[slot].id == id && menu.slots[slot].customColor != colour) achievementsOnDyed(id);
        return; // server will resync; avoid writing remote slots into local inventory
    } else {
        s_lastSlot = -9999; s_lastBtn = -1; s_lastTime = -1000.0f;
    }
    menu.clicked(slot, button, quick);
    if (valid && menu.slots[slot].id == id && menu.slots[slot].customColor != colour) achievementsOnDyed(id);
    writeBack();
}

void LceContainerScreen::drawPanel(MenuState& s) {
#if defined(PLATFORM_3DS)
    (void)s;
    ctrPanel(px0, py0, hasTabs() ? 203 : 240);
    return;
#endif
#if defined(PLATFORM_PS2)
    // OptiCraft Heritage Legacy Console panel: light grey face, 3 px white
    // top/left bevel and dark grey bottom/right bevel, 1 px black outline with
    // the four corner pixels cut.
    (void)s;
    const float l = floorf(px0), t = floorf(py0), w = floorf(panelW), h = floorf(panelH);
    const float r = l + w, b = t + h;
    guiFill(l, t, w, h, 0xFFD3D3D3u);
    guiFill(l, t, w - 3.0f, 3.0f, 0xFFFFFFFFu);
    guiFill(l, t, 3.0f, h - 3.0f, 0xFFFFFFFFu);
    guiFill(l + 3.0f, b - 3.0f, w - 3.0f, 3.0f, 0xFF717171u);
    guiFill(r - 3.0f, t + 3.0f, 3.0f, h - 3.0f, 0xFF717171u);
    guiFill(l + 1.0f, t - 1.0f, w - 2.0f, 1.0f, 0xFF000000u);
    guiFill(l + 1.0f, b, w - 2.0f, 1.0f, 0xFF000000u);
    guiFill(l - 1.0f, t + 1.0f, 1.0f, h - 2.0f, 0xFF000000u);
    guiFill(r, t + 1.0f, 1.0f, h - 2.0f, 0xFF000000u);
    guiFill(l, t, 1.0f, 1.0f, 0xFF000000u);
    guiFill(r - 1.0f, t, 1.0f, 1.0f, 0xFF000000u);
    guiFill(l, b - 1.0f, 1.0f, 1.0f, 0xFF000000u);
    guiFill(r - 1.0f, b - 1.0f, 1.0f, 1.0f, 0xFF000000u);
    return;
#else
    const float U = UI_SCALE;
    float y = py0, h = panelH;
#if defined(PLATFORM_ANDROID)
    if (h > glesUiTall()) { h = glesUiTall(); y += floorf((panelH - h) / 2.0f); }
#endif
    drawNinePatch(s, LA_PANEL, LA_PANEL_CORNER, px0 / U, y / U, panelW / U, h / U,
                  LA_PANEL_DRAW / U, 0xFFFFFFFFu, &s.guiAtlas);
#endif
}

namespace {

#if defined(PLATFORM_PS2)
// Heritage drawLegacyPanel slot: white bottom/right bevel, dark top/left
// bevel, light grey sunken interior.
void drawLegacySlotPs2(float x, float y, float cell) {
    const float l = floorf(x), t = floorf(y);
    guiFill(l, t, cell, cell, 0xFFFFFFFFu);
    guiFill(l, t, cell - 1.0f, cell - 1.0f, 0xFF525252u);
    guiFill(l + 1.0f, t + 1.0f, cell - 2.0f, cell - 2.0f, 0xFFA3A3A3u);
}
#endif

}

void LceContainerScreen::close() {
    removed();

    uiSound(UI_SFX_BACK);
    setClosed();
    if (s_open == this) s_open = 0;
}

static LceContainerScreen::Tap tapInputType(float x, float y) {
    const float T = TAP_THRESHOLD;
    if (fabsf(x) < T && fabsf(y) < T) return LceContainerScreen::TAP_NO_INPUT;
    if (x < -T && fabsf(y) < T)       return LceContainerScreen::TAP_LEFT;
    if (x >  T && fabsf(y) < T)       return LceContainerScreen::TAP_RIGHT;
    if (y < -T && fabsf(x) < T)       return LceContainerScreen::TAP_DOWN;
    if (y >  T && fabsf(x) < T)       return LceContainerScreen::TAP_UP;
    return LceContainerScreen::TAP_NONE;
}

void LceContainerScreen::updateSlotPosition(int grid, int newGrid, Tap dir, int* tx, int* ty,
                                            int xOffset) {
    const int cols = grids[newGrid].cols, rows = grids[newGrid].rows;
    int off = *tx - xOffset;
    if (newGrid != grid) {
        if (dir == TAP_UP)   *ty = rows - 1;
        if (dir == TAP_DOWN) *ty = 0;
        if (*ty < 0) *ty = 0;
        *tx = off < 0 ? 0 : off >= cols ? cols - 1 : off;
    } else {
        *tx = off < 0 ? cols - 1 : off >= cols ? 0 : off;
    }
}

static float stickAxis(float v) {
    float a = fabsf(v);
    if (a < STICK_DEADZONE) return 0.0f;
    a = (a - STICK_DEADZONE) / (1.0f - STICK_DEADZONE);
    if (a > 1.0f) a = 1.0f;
    return v < 0.0f ? -a : a;
}

#if defined(PLATFORM_3DS)
bool LceContainerScreen::scrollGrid(int grid, int rows) {
    if (grid > 1) return false;
    const int most = gridRows(grid) - grids[grid].rows, was = gridTop[grid];
    int to = was + rows;
    to = to > most ? most : to;
    gridTop[grid] = to < 0 ? 0 : to;
    return gridTop[grid] != was;
}

int LceContainerScreen::nextGrid(Tap dir, int* tx, int* ty) const {
    const bool upDown = dir == TAP_UP || dir == TAP_DOWN;
    const float sign = dir == TAP_UP || dir == TAP_LEFT ? -1.0f : 1.0f;
    float best = 1e9f;
    int grid = curGrid;
    const LceGrid& c = grids[curGrid];
    const float x0 = c.x + c.cell * (curX + 0.5f), y0 = c.y + c.cell * (curY + 0.5f);
    for (int k = 0; k < ngrids; ++k)
        for (int j = 0; j < grids[k].cols * grids[k].rows; ++j) {
            const LceGrid& g = grids[k];
            const int cx = j % g.cols, cy = j / g.cols;
            const float dx = g.x + g.cell * (cx + 0.5f) - x0, dy = g.y + g.cell * (cy + 0.5f) - y0;
            float along = (upDown ? dy : dx) * sign;
            const float off = fabsf(upDown ? dx : dy);
            if ((k == curGrid && cx == curX && cy == curY) || fabsf(along) < 6.0f || (!upDown && off > 40.0f)) continue;
            if (along < 0.0f) along += 1000.0f;
            const float d = along + off * (upDown ? 0.5f : 4.0f);
            if (d < best) { best = d; grid = k; *tx = cx; *ty = cy; }
        }
    if (best == 1e9f) { *tx = curX; *ty = curY; }
    return grid;
}
void LceContainerScreen::stowCarried() {
    if (menu.carried.isNull()) return;
    ItemInstance left = menu.carried;
    menu.carried.setNull();
    if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
        // Outside left-click drops the whole carried stack; C0E clicked item
        // is empty for slot -999.
        och::net::RemoteClient::instance().send_click_window(
            och::net::RemoteClient::instance().active_window_id(),
            -999, 0, 0, remoteEmptySlotData());
        return;
    }
    if (!g_level.player->inventory->add(left)) g_level.player->drop(new ItemInstance(left));
}
#endif

void LceContainerScreen::pointerTick() {
    InputPad pad; inputSticks(&pad);
    float ix = stickAxis(((int)pad.lx - 128) / 128.0f);
    float iy = -stickAxis(((int)pad.ly - 128) / 128.0f);
    bool stickInput = false;
#if defined(PLATFORM_3DS)

    {
        static int held = 0;
        PLAYER_STATE(held)
        static Tap way = TAP_NO_INPUT;
        PLAYER_STATE(way)
        const Tap now = fabsf(ix) < 0.4f && fabsf(iy) < 0.4f ? TAP_NO_INPUT
                      : fabsf(ix) > fabsf(iy) ? (ix < 0 ? TAP_LEFT : TAP_RIGHT) : (iy < 0 ? TAP_DOWN : TAP_UP);
        if (now != way) { way = now; held = 0; }
        if (now != TAP_NO_INPUT && (held == 0 || (held >= 18 && (held - 18) % 6 == 0))) tap = now;
        held++;
        ix = iy = 0.0f;
    }
#endif

    if (ix != 0.0f || iy != 0.0f) {
        float dirX = ix > 0.0f ? 1.0f : ix < 0.0f ? -1.0f : 0.0f;
        float dirY = iy > 0.0f ? 1.0f : iy < 0.0f ? -1.0f : 0.0f;
        Tap t = tapInputType(ix, iy);
        if (tap == TAP_NO_INPUT) tap = t;
        else if (tap >= TAP_UP && t != tap && t != TAP_NO_INPUT) tap = TAP_NONE;

        float fx = ix * ix * dirX * POINTER_STEP, fy = iy * iy * dirY * POINTER_STEP;
        float scale = 1.0f;
        if (inputTicks < RAMP_TICKS) { ++inputTicks; scale = (float)inputTicks / RAMP_TICKS; }
        else if (inputTicks < TAP_TICKS) ++inputTicks;
        else tap = TAP_NONE;
        ptrX += fx * scale;
        ptrY -= fy * scale;

        if (dirX != 0.0f) ptrX += dirX * 0.999999f;
        if (dirY != 0.0f) ptrY -= dirY * 0.999999f;
        ptrX = floorf(ptrX); ptrY = floorf(ptrY);
        idleSteps = 0;
        stickInput = true;
    } else {
        inputTicks = 0;
        ++idleSteps;
    }

#if defined(MENU_POINTER)

    {
        float mx, my;
        if (inputPcPointer(&mx, &my)) { ptrX = floorf(mx); ptrY = floorf(my); idleSteps = 0; }
    }
#endif

    const float minX = px0 - POINTER_SIZE, maxX = px0 + panelW + POINTER_SIZE;
    const float minY = py0 - POINTER_SIZE, maxY = py0 + panelH + POINTER_SIZE / 2.0f;
    if (ptrX < minX) ptrX = minX; else if (ptrX > maxX) ptrX = maxX;
    if (ptrY < minY) ptrY = minY; else if (ptrY > maxY) ptrY = maxY;

    int g, sx, sy;
    if (slotUnder(ptrX, ptrY, &g, &sx, &sy) < 0) {
#if defined(PLATFORM_3DS)
        if (tap >= TAP_UP) { pointAt(startGrid, 0, 0); tap = TAP_NO_INPUT; return; }
#endif
        tap = TAP_NONE; curGrid = -1; curX = curY = -1;
        return;
    }
    if (g != curGrid || sx != curX || sy != curY) {
        if (stickInput) tap = TAP_NONE;
        curGrid = g; curX = sx; curY = sy;
    }
    if (stickInput) return;

    int dx = curX, dy = curY;
    switch (tap) {
        case TAP_UP:    dy -= 1; break;
        case TAP_DOWN:  dy += 1; break;
        case TAP_LEFT:  dx -= 1; break;
        case TAP_RIGHT: dx += 1; break;
        default: break;
    }
    if (tap >= TAP_UP) {
        int ng = curGrid;
        if (dx < 0 || dx >= grids[ng].cols || dy < 0 || dy >= grids[ng].rows)
#if defined(PLATFORM_3DS)
        {
            if (scrollGrid(ng, dy < 0 ? -1 : dy >= grids[ng].rows ? 1 : 0)) dy = curY;
            else ng = nextGrid(tap, &dx, &dy);
        }
#else
            ng = sectionInDirection(ng, tap, &dx, &dy);
#endif
        curGrid = ng; curX = dx; curY = dy;
        centreOf(ng, dx, dy);
        idleSteps = SNAP_IDLE_STEPS;
    } else if (idleSteps >= SNAP_IDLE_STEPS) {
        centreOf(curGrid, curX, curY);
    }
    tap = TAP_NO_INPUT;
}

#if defined(PLATFORM_ANDROID)
void LceContainerScreen::dragBack(int from) {
    if (menu.carried.isNull() || from < 0 || !menu.mayPlace(from, menu.carried)) return;
    if (menu.slots[from].isNull() || menu.slots[from].matches(&menu.carried)) click(from, 0, false);
}

void LceContainerScreen::touchPointer() {
    if (dragOver) dragging = dragged = dragOver = false;
    inputPcPointer(&ptrX, &ptrY);
    const int phase = inputTouchDrag(&dragX, &dragY);
    if (phase & 1) {
        dragged = true;
        dragFrom = -1;
        const int from = slotUnder(dragX, dragY, 0, 0, 0);
        if (menu.carried.isNull() && from >= 0 && !menu.slots[from].isNull()) {
            uiSound(UI_SFX_PRESS);
            dragTake(from);
            dragFrom = from;
        }
        dragging = !menu.carried.isNull();
    }
    if (dragged && !dragging) dragPanel(dragX, dragY, ptrX, ptrY);
    if (phase & 2) {
        if (dragging && !menu.carried.isNull()) {
            const int to = slotUnder(ptrX, ptrY, 0, 0, 0);
            uiSound(UI_SFX_PRESS);
            if (to >= 0) dragDrop(to);
            else if (outsidePanel(ptrX, ptrY)) {
                if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
                    const std::uint8_t wid = och::net::RemoteClient::instance().active_window_id();
                    och::net::RemoteClient::instance().send_click_window(
                        wid, -999, 0, 0, remoteEmptySlotData());
                } else {
                    ItemInstance d = menu.clickedOutside(0);
                    if (!d.isNull()) g_level.player->drop(new ItemInstance(d));
                    writeBack();
                }
            }
            dragBack(dragFrom);
        }
        dragOver = true;
    }
}
#endif

void LceContainerScreen::handleInput(MenuState& s, unsigned int pressed, unsigned int ) {
    (void)s;

    if (!g_level.player || !valid()) { removed(); setClosed(); if (s_open == this) s_open = 0; return; }
    open();
    load();
    s_activeInput = this;

    if (pressed & BTN_UP)    tap = TAP_UP;
    if (pressed & BTN_DOWN)  tap = TAP_DOWN;
    if (pressed & BTN_LEFT)  tap = TAP_LEFT;
    if (pressed & BTN_RIGHT) tap = TAP_RIGHT;
#if defined(PLATFORM_3DS)
    {
        float x, y;
        int g, cx, cy;
        const int rows = ctrDragRows(&x, &y);
        if (rows && slotUnder(x, y, &g, &cx, &cy) >= 0) {
            const bool moved = scrollGrid(g, rows);
            if (moved || scrollGrid(g, -1)) { if (!moved) scrollGrid(g, 1); ctrDragTake(); }
        }
    }
#endif
#if defined(PLATFORM_ANDROID)
    if (inputTouchActive()) touchPointer();
    else
#endif
    for (int i = 0; i < g_renderer.FrameSteps(); ++i) pointerTick();

#if defined(PLATFORM_PC)
    // Keyboard/mouse container actions beyond the gamepad pick/quick/close
    // path: Q drop, number-key swap, creative middle-clone and mode-5 drag.
    if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
        InputPcExtra pc;
        inputPcTake(&pc);
        const int keySlot = slotUnder(ptrX, ptrY, 0, 0, 0);
        const std::uint8_t wid = och::net::RemoteClient::instance().active_window_id();

        if (pc.dropPressed) {
            if (keySlot >= 0) {
                // Mode 4: drop one item from the hovered slot. The clicked-item
                // field is empty for drop mode.
                och::net::RemoteClient::instance().send_click_window(
                    wid, static_cast<std::int16_t>(keySlot), 0, 4, remoteEmptySlotData());
            } else if (!menu.carried.isNull()) {
                // Cursor is carrying a stack: left-click outside drops it all.
                och::net::RemoteClient::instance().send_click_window(
                    wid, -999, 0, 0, remoteEmptySlotData());
            }
            // Q is also mapped to Back by the PC input layer; consume it here
            // so dropping does not close the container.
            return;
        }

        if (pc.slotSet >= 0 && keySlot >= 0) {
            // Mode 2: swap hovered slot with hotbar slot pc.slotSet. The
            // returned slotClick() stack is null for number-key mode.
            och::net::RemoteClient::instance().send_click_window(
                wid, static_cast<std::int16_t>(keySlot),
                static_cast<std::uint8_t>(pc.slotSet), 2, remoteEmptySlotData());
            return;
        }

        // Mode 3: creative middle-click clone in an open non-player container.
        // The player-inventory/creative screen has its own local palette path.
        if (pc.mouseMiddlePressed && wid != 0 && keySlot >= 0 &&
            keySlot < menu.count &&
            g_level.player->inventory && g_level.player->inventory->isCreative()) {
            och::net::RemoteClient::instance().send_click_window(
                wid, static_cast<std::int16_t>(keySlot), 2, 3, remoteEmptySlotData());
            return;
        }

        // Mode 5 drag state machine. A press while carrying starts a possible
        // drag; the release either sends start/add.../end packets or, if the
        // pointer never moved over a slot, performs the deferred normal click.
        if (wid != 0 && (pc.mouseLeftPressed || pc.mouseRightPressed) &&
            !(pressed & BTN_TRIANGLE) && !menu.carried.isNull()) {
            remoteDragArmed = true;
            remoteDragDragging = false;
            remoteDragButton = pc.mouseRightPressed ? 1 : 0;
            remoteDragCount = 0;
            remoteDragStartX = ptrX;
            remoteDragStartY = ptrY;
            return;
        }

        if (remoteDragArmed && wid != 0) {
            const bool buttonDown = remoteDragButton == 0 ? pc.mouseLeftDown : pc.mouseRightDown;
            const bool buttonReleased = remoteDragButton == 0 ? pc.mouseLeftReleased
                                                              : pc.mouseRightReleased;
            if (buttonDown) {
                const float dx = ptrX - remoteDragStartX;
                const float dy = ptrY - remoteDragStartY;
                if (!remoteDragDragging && dx * dx + dy * dy >= 4.0f)
                    remoteDragDragging = true;

                if (remoteDragDragging) {
                    const int dragSlot = slotUnder(ptrX, ptrY, 0, 0, 0);
                    bool eligible = dragSlot >= 0 && dragSlot < menu.count &&
                                    !menu.carried.isNull() &&
                                    menu.mayPlace(dragSlot, menu.carried);
                    if (eligible) {
                        const ItemInstance& target = menu.slots[dragSlot];
                        if (!target.isNull() &&
                            (!target.matches(&menu.carried) ||
                             target.count >= menu.slotMax(dragSlot))) {
                            eligible = false;
                        }
                    }
                    if (eligible) {
                        bool already = false;
                        for (int i = 0; i < remoteDragCount; ++i)
                            if (remoteDragSlots[i] == dragSlot) { already = true; break; }
                        if (!already && remoteDragCount < ContainerMenu::MAX_SLOTS)
                            remoteDragSlots[remoteDragCount++] = dragSlot;
                    }
                }
            }

            if (buttonReleased || !buttonDown) {
                if (remoteDragCount > 0) {
                    const std::uint8_t startButton = remoteDragButton == 0 ? 0 : 4;
                    const std::uint8_t addButton   = remoteDragButton == 0 ? 1 : 5;
                    const std::uint8_t endButton   = remoteDragButton == 0 ? 2 : 6;
                    och::net::RemoteClient& rc = och::net::RemoteClient::instance();
                    rc.send_click_window(wid, -999, startButton, 5, remoteEmptySlotData());
                    for (int i = 0; i < remoteDragCount; ++i) {
                        rc.send_click_window(wid,
                                             static_cast<std::int16_t>(remoteDragSlots[i]),
                                             addButton, 5, remoteEmptySlotData());
                    }
                    rc.send_click_window(wid, -999, endButton, 5, remoteEmptySlotData());
                } else {
                    // A click without a drag was deferred at press time.
                    const int under = slotUnder(ptrX, ptrY, 0, 0, 0);
                    const int button = remoteDragButton;
                    if (outsidePanel(ptrX, ptrY)) {
                        och::net::RemoteClient::instance().send_click_window(
                            wid, -999, static_cast<std::uint8_t>(button), 0,
                            remoteEmptySlotData());
                    } else if (under >= 0) {
                        click(under, button, false);
                    } else {
                        clickPanel(ptrX, ptrY, button, false);
                    }
                }
                remoteDragArmed = false;
                remoteDragDragging = false;
                remoteDragCount = 0;
                return;
            }
        }
    }
#endif

    int button = -1; bool quick = false;
    if (pressed & BTN_CROSS)    button = 0;
    if (pressed & BTN_SQUARE)   button = 1;
    if (pressed & BTN_TRIANGLE) { button = 0; quick = true; }
    if (button >= 0) {
        uiSound(UI_SFX_PRESS);
        int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        if (preClick(button, quick)) {

        } else if (outsidePanel(ptrX, ptrY)) {
            if (g_remoteWorld && och::net::RemoteClient::instance().stats().joined) {
                const std::uint8_t wid = och::net::RemoteClient::instance().active_window_id();
                // Outside clicks use slot -999 and an empty clicked-item slot;
                // button 0 drops the whole cursor stack, button 1 drops one.
                och::net::RemoteClient::instance().send_click_window(
                    wid, -999, static_cast<std::uint8_t>(button), 0, remoteEmptySlotData());
            } else {
                ItemInstance d = menu.clickedOutside(button);
                if (!d.isNull()) g_level.player->drop(new ItemInstance(d));
                writeBack();
            }
        } else if (under >= 0) {
            click(under, button, quick);
        } else {
            clickPanel(ptrX, ptrY, button, quick);
        }
    }

    if (extraInput(pressed)) return;

    if ((pressed & BTN_RTRIGGER) && whatsThisOn()) {
        const int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        if (under >= 0 && !menu.slots[under].isNull()) {
            hintsWhatsThis(menu.slots[under].id, menu.slots[under].data);
            uiSound(UI_SFX_PRESS);
        }
    }

    if (pressed & (BTN_CIRCLE | BTN_SELECT)) close();
}

const char* LceContainerScreen::quickMoveLabel(int) { return "Quick Move"; }

int LceContainerScreen::hints(ButtonHint* h) {
    int n = 0;
    const char *a = 0, *x = 0, *y = 0;
    if (active && g_level.player) {
        const ItemInstance& car = menu.carried;
        int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        if (under >= 0) {
            const ItemInstance& it = menu.slots[under];
            bool may = car.isNull() || menu.mayPlace(under, car);
            if (!car.isNull()) {

                int cap = menu.slotMax(under);
                if (car.getMaxStackSize() < cap) cap = car.getMaxStackSize();
                int room = it.isNull() ? menu.slotMax(under) : cap - it.count;
                bool placeOne = may && room > 0, placeAll = may && room > 1 && car.count > 1;
                if (!it.isNull()) {
                    if (it.matches(&car)) {
                        if (room == 1) a = "Place";
                        else if (room > 1) {
                            if (placeAll)      { a = "Place All"; x = "Place One"; }
                            else if (placeOne) a = car.count > 1 ? "Place One" : "Place";
                        }
                    } else if (may) {
                        a = "Swap";
                    }

                    if (menu.mayCombine(under, car)) x = ArmorItem::asArmor(it) ? "Dye" : "Repair";
                } else if (car.count == 1) {
                    if (may) a = "Place";
                } else if (placeAll) {
                    a = "Place All"; x = "Place One";
                } else if (placeOne) {
                    a = "Place One";
                }
            } else if (!it.isNull()) {
                if (it.count == 1) a = "Take";
                else { a = "Take All"; x = "Take Half"; }
            }
            if (!it.isNull()) y = quickMoveLabel(under);
        } else if (outsidePanel(ptrX, ptrY) && !car.isNull()) {
            if (car.count > 1) { a = "Drop All"; x = "Drop One"; }
            else a = "Drop";
        }
    }
#if defined(PLATFORM_PS2)
    // Heritage order: Cross action, Square secondary, Triangle quick move,
    // Circle Exit last.
    if (a) h[n++] = menuFaceHint(true, a);
    if (x) h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   BTN_SQUARE,   x };
    if (y) h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, BTN_TRIANGLE, y };
    h[n++] = menuFaceHint(false, "Exit");
#else
    if (a) h[n++] = menuFaceHint(true, a);
    h[n++] = menuFaceHint(false, "Exit");
    if (x) h[n++] = (ButtonHint){ BTN_ICON_SQUARE,   BTN_SQUARE,   x };
    if (y) h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, BTN_TRIANGLE, y };
#endif
    n += extraHints(&h[n]);

#if !defined(PLATFORM_PS2)
    if (active && g_level.player && whatsThisOn()) {
        const int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        if (under >= 0 && !menu.slots[under].isNull())
            h[n++] = (ButtonHint){ menuShoulderIcon(true), BTN_RTRIGGER, "What's This?" };
    }
#endif
    return n;
}

void LceContainerScreen::renderBackground(MenuState& s) {
    (void)s;
    g_renderer.StateSetDepthTestEnable(false);
}

void LceContainerScreen::drawLabel(MenuState& s, float x, float y, float w, float h,
                                   const char* text, bool right) {
#if defined(PLATFORM_3DS)
    (void)s; (void)x; (void)y; (void)w; (void)h; (void)text; (void)right;
    return;
#endif
    lceDrawLabel(s, px0 + x, py0 + y, w, h, text, right ? LCE_ALIGN_RIGHT : LCE_ALIGN_LEFT);
}

void LceContainerScreen::drawTitle(MenuState& s, const char* text) {
#if defined(PLATFORM_3DS)
    (void)s;
    title = text;
    return;
#endif
    lceDrawLabel(s, px0 + grids[invGrid].x, py0 + LCE_TITLE_Y, panelW, 8.0f, text, LCE_ALIGN_LEFT);
}

void LceContainerScreen::drawGridLabel(MenuState& s, int grid, const char* text) {
#if defined(PLATFORM_3DS)
    (void)s; (void)grid; (void)text;
    return;
#endif
    const LceGrid& g = grids[grid];
    lceDrawLabel(s, px0 + g.x, py0 + g.y - LCE_LABEL_GAP, panelW, 8.0f, text, LCE_ALIGN_LEFT);
}

void lceDrawLabel(MenuState& s, float x, float y, float w, float h, const char* text, int align) {
    if (!s.haveFont || !text) return;
    float tw = (float)fontTextWidth(&s.font, text), tx = x;
    if (align == LCE_ALIGN_RIGHT)  tx = x + w - tw;
    if (align == LCE_ALIGN_CENTRE) tx = x + (w - tw) / 2.0f;
    tx = floorf(tx);
    float ty = floorf(y + (h - 8.0f) / 2.0f);

    fontDrawText(&s.font, tx, ty, text, 0xFF323232u, 1.0f);
}

void LceContainerScreen::renderContent(MenuState& s) {
    if (!g_level.player || !s.haveGui) return;

    if (!valid()) return;
    fit();
#if defined(PLATFORM_ANDROID)

    const float TALL = 245.0f;
    guiPanelFocus(py0, panelW, panelH);
    if (!g_panelSize && inputTouchActive() && bigPanels())
        glesUiFocus(panelW, py0 + floorf(panelH / 2.0f), panelH == TALL ? 240.0f : panelH);
#endif

#if !defined(PLATFORM_3DS)
    {
        const float centre = floorf((480.0f - panelW) / 2.0f);
        const float left   = floorf(HINT_POPUP_X - 8.0f - panelW);
#if defined(PLATFORM_ANDROID)
        const bool room = guiPanelMakesRoom(panelW);
#else
        const bool room = left >= (UI_BIG ? 80.0f : 4.0f);
#endif
        const float target = (hintsPopupUp() && room) ? left : centre;
        const float d = target - px0;
        const float step = d > 24.0f ? 24.0f : d < -24.0f ? -24.0f : d;
        px0 += step;
        ptrX += step;
    }
#endif
    open();
    load();
    Font& font = s.font;
    const float U = UI_SCALE;
#if defined(PLATFORM_PS2)
    (void)U;
#endif

    drawPanel(s);
#if defined(PLATFORM_3DS)
    ctrItemsScreen();
#endif
    drawUnder(s);

    const int hover = slotUnder(ptrX, ptrY, 0, 0, 0);
#if defined(PLATFORM_ANDROID)
    if (slideUp > 0.0f) {
        const LceGrid& g = grids[0];
        inputTouchClip(px0 + g.x, py0 + g.y, g.cell * g.cols, g.cell * g.rows, slideUp);
        for (int j = 0; j < g.cols; ++j) {
            const float x = px0 + g.x + g.cell * j, y = py0 + g.y + g.cell * g.rows, icon = g.cell >= 34.0f ? 32.0f : 16.0f;
            drawNinePatch(s, LA_SLOT, LA_SLOT_CORNER, x / U, y / U, g.cell / U, g.cell / U, (g.big ? 2.0f : 1.0f) / U, 0xFFFFFFFFu, &s.guiAtlas);
            const ItemInstance it = rowBelow(j);
            if (!it.isNull()) drawGuiItem(font, it, floorf(x + (g.cell - icon) / 2.0f), floorf(y + (g.cell - icon) / 2.0f), icon);
        }
    }
#endif
    for (int k = 0; k < ngrids; ++k) {
        const LceGrid& g = grids[k];
        const float bevel = g.big ? 2.0f : 1.0f;
#if defined(PLATFORM_PS2)
        const float icon = g.cell >= 34.0f ? 32.0f : 17.0f;
        (void)bevel;
#else
        const float icon = g.cell >= 34.0f ? 32.0f : 16.0f;
#endif
        for (int j = 0; j < g.cols * g.rows; ++j) {
            int i = g.first + j;
#if defined(PLATFORM_3DS)
            i += topOf(k) * g.cols;
            {
                float x, y; slotRect(i, &x, &y, 0);
                if (!g.frameless) ctrSlot(x, y, g.cell - 1.0f);
                const float in = floorf((g.cell - 1.0f - icon) / 2.0f);
                if (!menu.slots[i].isNull()) drawGuiItem(font, menu.slots[i], x + in, y + in, icon);
                else                         drawEmptySlot(s, i, x + in, y + in);
                continue;
            }
#endif
            float x, y; slotRect(i, &x, &y, 0);
            if (!g.frameless) {
#if defined(PLATFORM_PS2)
                drawLegacySlotPs2(x, y, g.cell);
#else
                drawNinePatch(s, LA_SLOT, LA_SLOT_CORNER, x / U, y / U, g.cell / U, g.cell / U,
                              bevel / U, 0xFFFFFFFFu, &s.guiAtlas);
#endif
            }
#if !defined(PLATFORM_PS2)
            if (i == hover && slotHighlights(i))
                guiFill(x + bevel, y + bevel, g.cell - 2.0f * bevel, g.cell - 2.0f * bevel, 0xB4EBEBEBu);
#endif
#if defined(PLATFORM_PS2)
            float ix = floorf(x + (g.cell - icon) / 2.0f + 0.5f), iy = floorf(y + (g.cell - icon) / 2.0f + 0.5f);
#else
            float ix = floorf(x + (g.cell - icon) / 2.0f), iy = floorf(y + (g.cell - icon) / 2.0f);
#endif
            if (!menu.slots[i].isNull()) drawGuiItem(font, menu.slots[i], ix, iy, icon);
            else                         drawEmptySlot(s, i, ix, iy);
        }
#if defined(PLATFORM_ANDROID)
        if (k == 0 && slideUp > 0.0f) inputTouchClipEnd();
#endif
    }

#if defined(PLATFORM_3DS)
    if (hover >= 0 && slotHighlights(hover)) {
        float x, y, cell; slotRect(hover, &x, &y, &cell);
        ctrCursor(x, y, cell - 1.0f);
    }
    if (!menu.carried.isNull())
        drawGuiItem(font, menu.carried, fminf(ptrX - 8.0f, px0 + 288.0f), fmaxf(ptrY - 24.0f, py0), 32.0f);
    {
        CtrTop up;
        ctrTopBack(s);
        const ItemInstance under = hover >= 0 && !menu.slots[hover].isNull() ? menu.slots[hover] : menu.carried;
        const ItemInstance block = topItem();
        if (topShowsItem()) ctrTopItem(s, block.isNull() ? under : block, title);
        drawTop(s);
        Item* item = under.isNull() ? 0 : under.getItem();
        const int rgb = under.isNull() ? 0xFFFFFF : under.hasCustomHoverName() ? 0xFFB82E : item ? item->getRarityColor(under) : Item::RARITY_COMMON;
        ctrTopName(s, !under.isNull() ? getHoverName(under) : hover >= 0 ? slotName(hover) : "", rgbToAbgr(rgb));
        if (!under.isNull()) drawItemTooltip(s, font, under, 0, 0);
    }
#else

    const float ctlX = ptrX - floorf(POINTER_SIZE / 2.0f), ctlY = ptrY - floorf(POINTER_SIZE / 2.0f);
#if defined(PLATFORM_ANDROID)
    if (inputTouchActive()) {
        const float size = ngrids && grids[0].cell >= 34.0f ? 48.0f : 32.0f;
        if (!menu.carried.isNull()) drawGuiItem(font, menu.carried, floorf(ptrX - size / 2.0f), floorf(ptrY - size / 2.0f), size);
    } else
#endif
#if defined(PLATFORM_PS2)
    if (!menu.carried.isNull())
        drawGuiItem(font, menu.carried, floorf(ptrX - 8.5f), floorf(ptrY - 8.5f), 17.0f);
#else
    if (!menu.carried.isNull())
        drawGuiItem(font, menu.carried, floorf(ctlX + 7.0f * LCE_K + 3.0f),
                    floorf(ctlY + 3.0f * LCE_K + 3.0f), 16.0f);
#endif

#if defined(PLATFORM_PC) || defined(REMOTE_POINTER)
    inputPcOwnCursor();
#endif
#if defined(PLATFORM_ANDROID)
    if (!inputTouchActive())
#endif
    {
#if defined(PLATFORM_PS2)
        const Texture* cur = lceHeritageCursor();
        const float sz = 20.0f * LCE_H_SX;
        if (cur) {
            textureBind(cur);
            spriteDraw(cur, floorf(ptrX - sz * 0.5f), floorf(ptrY - sz * 0.5f), sz, sz,
                       0.0f, 0.0f, (float)cur->realW, (float)cur->realH, 0xFFFFFFFFu);
        } else
#endif
        {
            const struct { float x, y, w, h; } p = { LA_POINTER };
            textureBind(&s.guiAtlas);
            spriteDraw(&s.guiAtlas, floorf(ptrX - p.w / 2.0f), floorf(ptrY - p.h / 2.0f), p.w, p.h,
                       p.x, p.y, p.w, p.h, 0xFFFFFFFFu);
        }
    }
#if defined(PLATFORM_ANDROID)
    if (inputTouchActive() && !menu.carried.isNull()) {}
    else
#endif
    if (hover >= 0 && !menu.slots[hover].isNull() && s.haveFont)
        drawItemTooltip(s, font, menu.slots[hover], floorf(ctlX + 24.0f * LCE_K), floorf(ctlY - 12.0f * LCE_K));
#endif

    g_renderer.StateSetDepthTestEnable(true);
}
