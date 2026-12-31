
#include "world/level/local_players.h"
#include "world/item/enchanted_book_item.h"
#include "platform/input.h"
#include "platform/time.h"
#include <cmath>

#include "client/gui/screens/control_scheme.h"
#include "client/gui/screens/abstract_container_screen.h"
#if defined(PLATFORM_3DS)
#include "client/gui/screens/ctr_panel.h"
#endif
#include "client/player/player.h"
#include "client/gui/hud.h"
#include "gpu/sprite.h"
#include "gpu/gui_atlas.h"
#include "platform/audio/sound.h"
#include "world/item/creative_items.h"
#include "world/level/dimension.h"
#include "world/entity/local_player.h"
#include "world/level/level.h"
#include "client/gui/game_hints.h"
#if defined(PLATFORM_PS2)
#include "platform/path.h"
#include "gpu/texture.h"
#endif

extern Level g_level;

[[maybe_unused]] static float P(float v) { return floorf(v * LCE_K + 0.5f); }

enum { G_PAL, G_USE };

#if defined(PLATFORM_PS2)
// OptiCraft Heritage Legacy creative layout (CreativeLayout.h): the 565x434
// panel art is drawn at 227x174 on the 455x256 canvas. Mapped onto ERLZ's
// 480x272 canvas with the same on-screen size.
static const float CELL = 20.12f;
static const float GRID_W = CELL * CREATIVE_COLS;
static const float PANEL_W = 227.0f * LCE_H_SX;
static const float PANEL_H = 174.0f * LCE_H_SY;
static const float GRID_X = 13.46f, GRID_Y = 46.17f;
static const float USE_X  = 23.21f, USE_Y  = 155.65f;
static const LceGrid kGrids[] = {
    { CRE_PALETTE_START, CREATIVE_COLS, CREATIVE_ROWS, GRID_X, GRID_Y, CELL, false, true },
    { CRE_USE_START,     9,             1,             USE_X,  USE_Y,  CELL, false, true },
};
#else
UI_DIM(CELL, UI_BIG ? 18.0f : 34.0f);
UI_DIM(GRID_W, CELL * CREATIVE_COLS);
UI_DIM(SB_GAP, UI_BIG ? 3.0f : 8.0f);
UI_DIM(SB_W, UI_BIG ? 14.0f : 27.0f);
UI_DIM(PANEL_W, GRID_W + 2.0f * (SB_GAP + SB_W + SB_GAP));
UI_DIM(GRID_X, (PANEL_W - GRID_W) / 2.0f);
UI_DIM(GRID_Y, UI_BIG ? 38.0f : 64.0f);
UI_DIM(USE_X, GRID_X + (GRID_W - CELL * 9) / 2.0f);
UI_DIM(USE_Y, GRID_Y + CELL * CREATIVE_ROWS + 6.0f);
#if defined(PLATFORM_3DS)
static const LceGrid kGrids[] = {
    { CRE_PALETTE_START, CREATIVE_COLS, CREATIVE_ROWS, CTR_BAR_X, 95.0f, CELL, false },
    { CRE_USE_START,     9,             1,             CTR_BAR_X, CTR_BAR_Y, CELL, false },
};
#else
static const LceGrid kGrids[] = {
    { CRE_PALETTE_START, CREATIVE_COLS, CREATIVE_ROWS, GRID_X, GRID_Y, CELL, false },
    { CRE_USE_START,     9,             1,             USE_X,  USE_Y,  CELL, false },
};

LARGE_GRIDS(kGridsLarge,
    { CRE_PALETTE_START, CREATIVE_COLS, CREATIVE_ROWS, 20.0f, 38.0f, 18.0f, false },
    { CRE_USE_START, 9, 1, 29.0f, 44.0f + 18.0f * CREATIVE_ROWS, 18.0f, false });
#endif
#endif
static_assert(CRE_PALETTE_END - CRE_PALETTE_START == CREATIVE_PAGE, "menu slots != one page");

#if defined(PLATFORM_PS2)
static const float TAB_H   = 41.0f;
#else
UI_DIM(PANEL_H, USE_Y + CELL + 8.0f);
UI_DIM(TAB_H, UI_BIG ? 22.0f : 41.0f);
#endif

static const float TAB_C = 4.0f;
UI_DIM(TAB_DC, (UI_BIG ? 1.0f : 2.0f) * TAB_C);
static float tabX(int t)   { return floorf(PANEL_W * t / CREATIVE_TABS); }
static float tabW(int t)   { return t == CREATIVE_TABS - 1 ? PANEL_W - tabX(t) : tabX(t + 1) - tabX(t); }

UI_DIM(LABEL_X, GRID_X);
UI_DIM(LABEL_Y, TAB_H + LCE_TITLE_Y);
UI_DIM(LABEL_W, GRID_W);
static const float LABEL_H = 8.0f;

#if defined(PLATFORM_PS2)
static const float ARROW_H = 6.0f, UP_Y = 31.0f;
static const float TRACK_Y = 50.0f, TRACK_H = 82.0f, DOWN_Y = 132.0f;
static const float TRACK_IN_X = 0.0f, TRACK_IN_W = 14.0f;
static const float THUMB = 11.0f;
static const float PANEL_BORDER = 0.0f;
static const float SB_X = 214.0f, SB_W = 14.0f;
#else
UI_DIM(ARROW_H, UI_BIG ? 10.0f : 19.0f);
UI_DIM(UP_Y, GRID_Y - ARROW_H);
UI_DIM(TRACK_Y, GRID_Y);
UI_DIM(TRACK_H, CELL * CREATIVE_ROWS + 2.0f);
UI_DIM(DOWN_Y, TRACK_Y + TRACK_H);

UI_DIM(TRACK_IN_X, UI_BIG ? 2.0f : 5.0f);
UI_DIM(TRACK_IN_W, UI_BIG ? 10.0f : 20.0f);

UI_DIM(THUMB, UI_BIG ? 14.0f : 28.0f);

UI_DIM(PANEL_BORDER, 3.0f * LA_PANEL_DRAW / LA_PANEL_CORNER);
UI_DIM(SB_X, floorf((GRID_X + GRID_W + PANEL_W - PANEL_BORDER) / 2.0f - TRACK_IN_X - TRACK_IN_W / 2.0f + 0.5f));
#endif

#if defined(PLATFORM_PS2)
namespace {
Texture s_panelArt, s_iconArt, s_uiArt;
int s_artState = 0;
bool creativeArtEnsure() {
    if (!s_artState) {
        const bool a = textureLoad16(assetPath("data/images/gui/heritage_creative.png"), &s_panelArt, TEX_FMT_4444);
        const bool b = textureLoad16(assetPath("data/images/gui/heritage_creative_icons.png"), &s_iconArt, TEX_FMT_4444);
        const bool c = textureLoad16(assetPath("data/images/gui/heritage_creative_ui.png"), &s_uiArt, TEX_FMT_4444);
        s_artState = (a && b && c) ? 1 : -1;
    }
    return s_artState > 0;
}
}
#endif

struct Cell { float x, y, w, h; };
UI_DIM(HK, UI_BIG ? 0.5f : 1.0f);

struct LceCreativeScreen : LceContainerScreen {
    int  tab = 0;
    int  page[CREATIVE_TABS] = {};
    bool carrying = false;
    int  lastUse = 0;
    int  fromX = 0, fromY = 0;

    LceCreativeScreen()
        : LceContainerScreen(PANEL_W, PANEL_H, kGrids, 2, -1, G_USE, G_USE) { LARGE(220.0f, 70.0f + 18.0f * CREATIVE_ROWS, kGridsLarge);
#if defined(PLATFORM_PS2)
        px0 = floorf((480.0f - PANEL_W) * 0.5f + 0.5f);
        py0 = 34.0f;   // (256 - 174) * 2 / 5 mapped to the 272 canvas
#endif
    }

    void initMenu(ContainerMenu& m) { creativeMenuInit(m); carrying = false; }

    int tutorialState() const { return HINT_STATE_CREATIVE_INV; }
    bool whatsThisOn() const { return false; }
    void setClosed() {
        g_creativeOpen = false;
        if (g_uiParentIsInventory) {
            g_uiParentIsInventory = false;
            g_invOpen = true;
            lceInventoryOpen();
        }
    }

    int sectionInDirection(int g, Tap dir, int* tx, int* ty) {
        int ng = g;
        if (dir == TAP_UP || dir == TAP_DOWN) ng = g == G_PAL ? G_USE : G_PAL;
        updateSlotPosition(g, ng, dir, tx, ty, 0);
        return ng;
    }

    void loadOwn() {
        for (int i = 0; i < CREATIVE_PAGE; ++i) menu.slots[CRE_PALETTE_START + i] = entry(base() + i);
    }
    ItemInstance entry(int i) const {
        const CreativeEntry* e = CreativeItems::at(tab, i);
        ItemInstance it = e ? ItemInstance(e->id, e->count, e->aux) : ItemInstance();
        if (e && e->ench) {
            Enchantment* en = Enchantment::byId(e->ench - 1);
            if (en) it = EnchantedBookItem::createForEnchantment(EnchantmentInstance(en, en->getMaxLevel()));
        }
        if (!e) it.setNull();

        else if (e->id == ITEM_MAP) it.data = (short)g_level.getAuxValueForMap(g_level.player->getXuid(), g_dimension, 0, 0, 3);
        return it;
    }

    int base() const {
#if defined(PLATFORM_ANDROID)
        if (inputTouchActive()) return (int)(pos[tab] / CELL + 0.001f) * CREATIVE_COLS;
#endif
#if defined(PLATFORM_3DS)
        return page[tab] * CREATIVE_COLS;
#endif
        return page[tab] * CREATIVE_PAGE;
    }
#if defined(PLATFORM_3DS)
    int pages() const {
        const int rows = (CreativeItems::tabCount(tab) + CREATIVE_COLS - 1) / CREATIVE_COLS - CREATIVE_ROWS + 1;
        return rows > 1 ? rows : 1;
    }
    bool hasTabs() const { return true; }
    bool scrollGrid(int grid, int rows) {
        const int was = page[tab];
        if (grid == G_PAL) setPage(was + rows);
        return page[tab] != was;
    }
    void goTab(int t) {
        if (t >= 0 && t < CREATIVE_TABS) { if (t != tab) setTab(t); return; }
        menu.carried.setNull();
        removed();
        ctrGoTab(-1);
    }
#else
    int pages() const { return CreativeItems::pageCount(tab); }
#endif
#if defined(PLATFORM_ANDROID)

    float pos[CREATIVE_TABS] = {};
    float slideEnd() const {
        const int rows = (CreativeItems::tabCount(tab) + CREATIVE_COLS - 1) / CREATIVE_COLS - CREATIVE_ROWS;
        return rows > 0 ? rows * CELL : 0.0f;
    }
    ItemInstance rowBelow(int j) { return entry(base() + CREATIVE_PAGE + j); }
    void slide() {
        slideUp = 0.0f;
        if (slideEnd() <= 0.0f) return;
        if (!inputTouchSlide(false, &pos[tab], slideEnd(), CELL, px0 + GRID_X, py0 + GRID_Y, GRID_W, CELL * CREATIVE_ROWS)) return;
        slideUp = pos[tab] - base() / CREATIVE_COLS * CELL;
        if (slideUp < 0.1f) slideUp = 0.0f;
        page[tab] = (int)ceilf(pos[tab] / (CELL * CREATIVE_ROWS) - 0.001f);
    }
    void slideTo(float f) { pos[tab] = floorf((f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f) * slideEnd() / CELL + 0.5f) * CELL; }
#endif

    void setTab(int t) {
        tab = (t + CREATIVE_TABS) % CREATIVE_TABS;
        uiSound(UI_SFX_FOCUS);
    }
    void setPage(int p) {
        const int n = pages();
        page[tab] = p < 0 ? 0 : p >= n ? n - 1 : p;
#if defined(PLATFORM_ANDROID)
        pos[tab] = fminf(page[tab] * CELL * CREATIVE_ROWS, slideEnd());
#endif
    }

    bool preClick(int button, bool) {
        if (button != 1) return false;
        creativeClearHotbar(menu);
        writeBack();
        return true;
    }

    void click(int slot, int button, bool quick) {
        if (slot < CRE_PALETTE_END) {
            if (button != 0) return;
            int cx = slot % CREATIVE_COLS, cy = slot / CREATIVE_COLS;
            int to = creativeClickPalette(menu, slot, quick, lastUse, &carrying);
            writeBack();
            if (to >= 0) { fromX = cx; fromY = cy; lastUse = to; pointAt(G_USE, to, 0); }
            return;
        }
        const bool trip = carrying;
        lastUse = slot - CRE_USE_START;
        creativeClickHotbar(menu, slot, button, quick, &carrying);
        writeBack();
        if (trip) pointAt(G_PAL, fromX, fromY);
    }

    void clickPanel(float x, float y, int button, bool) {
        if (button != 0) return;
        const float lx = x - px0, ly = y - py0;
#if defined(PLATFORM_3DS)
        if (ctrTabAt(x, y) > -2) goTab(ctrTabAt(x, y));
        else if (lx >= 280 && ly >= 95 && ly < 196) setPage(page[tab] + (ly < 145 ? -CREATIVE_ROWS : CREATIVE_ROWS));
        return;
#endif
        if (ly < TAB_H) {
            for (int t = 0; t < CREATIVE_TABS; ++t)
                if (lx >= tabX(t) && lx < tabX(t) + tabW(t)) { if (t != tab) setTab(t); return; }
            return;
        }
        if (lx < SB_X || lx >= SB_X + SB_W) return;
        const int n = CreativeItems::pageCount(tab);
#if defined(PLATFORM_ANDROID)
        if (inputTouchActive()) {
            if (ly >= UP_Y && ly < UP_Y + ARROW_H)              inputTouchSlideBy(-CELL * CREATIVE_ROWS);
            else if (ly >= DOWN_Y && ly < DOWN_Y + ARROW_H)     inputTouchSlideBy(CELL * CREATIVE_ROWS);
            else if (ly >= TRACK_Y && ly < TRACK_Y + TRACK_H)   slideTo((ly - TRACK_Y) / TRACK_H);
            return;
        }
#endif
        if (ly >= UP_Y && ly < UP_Y + ARROW_H)            setPage(page[tab] - 1);
        else if (ly >= DOWN_Y && ly < DOWN_Y + ARROW_H)   setPage(page[tab] + 1);
        else if (ly >= TRACK_Y && ly < TRACK_Y + TRACK_H && n > 1) {
            float f = (ly - TRACK_Y) / TRACK_H;
            setPage((int)floorf(f * (n - 1) + 0.5f));
        }
    }

#if defined(PLATFORM_ANDROID)

    void dragTake(int slot) {
        if (slot >= CRE_PALETTE_END) { creativeClickHotbar(menu, slot, 0, false, &carrying); writeBack(); return; }
        menu.carried = menu.slots[slot];
        menu.carried.count = 1;
    }
    void dragDrop(int slot) {
        if (slot < CRE_PALETTE_END) menu.carried.setNull();
        else { lastUse = slot - CRE_USE_START; creativeClickHotbar(menu, slot, 0, false, &carrying); writeBack(); }
    }
    void dragBack(int from) {
        if (from < CRE_PALETTE_END) menu.carried.setNull();
        else LceContainerScreen::dragBack(from);
        carrying = false;
    }
    bool dragPanel(float x0, float y0, float, float y) {
        const float lx = x0 - px0, ly = y0 - py0;
        const int n = CreativeItems::pageCount(tab);
        if (lx < SB_X || lx >= SB_X + SB_W || ly < TRACK_Y || ly >= TRACK_Y + TRACK_H || n < 2) return false;
        slideTo((y - py0 - TRACK_Y - THUMB / 2.0f) / (TRACK_H - THUMB));
        return true;
    }
#endif

#if defined(PLATFORM_3DS)
    static bool startScrolls() { return false; }
#else
    static bool startScrolls() { return !controlSchemeIsPadLayout() && !controlSchemeIsStylus(controlSchemeActive()); }
#endif
    void handleInput(MenuState& s, unsigned int pressed, unsigned int held) {
#if defined(PLATFORM_ANDROID)
        slide();
#endif
        if ((held & BTN_START) && startScrolls()) {
            const int dir = pressed & BTN_DOWN ? 1 : pressed & BTN_UP ? -1 : 0, was = page[tab];
            if (dir) setPage(was + dir);
            if (page[tab] != was) uiSound(UI_SFX_FOCUS);
            pressed &= ~(BTN_UP | BTN_DOWN);
        }
        LceContainerScreen::handleInput(s, pressed, held);
    }

    bool extraInput(unsigned int pressed) {
#if defined(PLATFORM_PS2)
        // Heritage creative: L2/R2 switch category tabs, L1/R1 scroll the list.
        // The menu alias also mirrors L1/R1 onto LTRIGGER/RTRIGGER, so handle
        // the real shoulder bits first and ignore the alias.
        bool l1 = (pressed & BTN_L1) != 0, r1 = (pressed & BTN_R1) != 0;
        if (l1) setPage(page[tab] - 1);
        else if (pressed & BTN_LTRIGGER) setTab(tab - 1);
        if (r1) setPage(page[tab] + 1);
        else if (pressed & BTN_RTRIGGER) setTab(tab + 1);
#elif defined(PLATFORM_3DS)
        if (pressed & BTN_LTRIGGER) { const int t = tab - 1; goTab(t); if (t < 0) return true; }
        if (pressed & BTN_RTRIGGER) { const int t = tab + 1; goTab(t); if (t == CREATIVE_TABS) return true; }
#else
        if (pressed & BTN_LTRIGGER) setTab(tab - 1);
        if (pressed & BTN_RTRIGGER) setTab(tab + 1);
#endif
        extern unsigned char g_padRx, g_padRy;
        static int s_dir = 0;
        PLAYER_STATE(s_dir)
        static float s_next = 0.0f;
        PLAYER_STATE(s_next)
        const int ry = g_padRy, DZ = 48;
        const int dir = (g_padRx || g_padRy) ? (ry < 128 - DZ ? -1 : ry > 128 + DZ ? 1 : 0) : 0;
        const float now = nowSeconds();
        if (dir && (dir != s_dir || now >= s_next)) {
            setPage(page[tab] + dir);
            s_next = now + (dir != s_dir ? 0.35f : 0.2f);
        }
        s_dir = dir;
#if defined(PLATFORM_PC)

        const int w = inputPcWheel();
#if defined(PLATFORM_ANDROID)
        if (dragged && (dragging || dragPanel(dragX, dragY, ptrX, ptrY))) return false;
#endif
        if (w) setPage(page[tab] - w);
#endif
        return false;
    }

    int scrollHint(ButtonHint* h, int n) {
#if defined(PLATFORM_PS2)
        (void)h;
        return n;
#else
        if (startScrolls() && CreativeItems::pageCount(tab) > 1) {
            h[n++] = (ButtonHint){ BTN_ICON_START, BTN_START, "" };
            h[n++] = (ButtonHint){ BTN_ICON_DPAD, BTN_UP | BTN_DOWN, "Scroll" };
        }
        return n;
#endif
    }

    int hints(ButtonHint* h) {
#if defined(PLATFORM_PS2)
        // Heritage GuiLegacyCreative::buildHintRow:
        //   Cross Take, Square Clear Quick, Triangle Quick Move, Circle Exit
        // (while carrying a stack the base container row Place All / Exit).
        if (carrying || !menu.carried.isNull())
            return LceContainerScreen::hints(h);
        int n = 0;
        const int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        const bool over = under >= CRE_PALETTE_START && under < CRE_PALETTE_END && !menu.slots[under].isNull();
        if (over) h[n++] = menuFaceHint(true, "Take");
        h[n++] = (ButtonHint){ BTN_ICON_SQUARE, BTN_SQUARE, "Clear Quick" };
        if (over) h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, BTN_TRIANGLE, "Quick Move" };
        h[n++] = menuFaceHint(false, "Exit");
        return n;
#else
        int n = 0;
        int under = slotUnder(ptrX, ptrY, 0, 0, 0);
        const char* a = 0;
        const char* y = 0;
        if (under >= CRE_PALETTE_START && under < CRE_PALETTE_END && !menu.slots[under].isNull()) {
            a = "Take";
            if (menu.slots[under].isStackable()) y = "Take All";
        } else if (under >= CRE_USE_START) {
            return scrollHint(h, LceContainerScreen::hints(h));
        } else if (outsidePanel(ptrX, ptrY) && !menu.carried.isNull()) {
            a = menu.carried.count > 1 ? "Drop All" : "Drop";
        }
        if (a) h[n++] = menuFaceHint(true, a);
        h[n++] = menuFaceHint(false, "Exit");
        h[n++] = (ButtonHint){ BTN_ICON_SQUARE, BTN_SQUARE, "Clear Quick Select" };
        if (y) h[n++] = (ButtonHint){ BTN_ICON_TRIANGLE, BTN_TRIANGLE, y };
        return scrollHint(h, n);
#endif
    }

    static void nine(MenuState& s, const Cell& c, float corner, float x, float y, float w, float h,
                     float destCorner = -1.0f) {
        const float U = UI_SCALE;
        if (destCorner < 0.0f) destCorner = corner;
        drawNinePatch(s, c.x, c.y, c.w, c.h, corner, x / U, y / U, w / U, h / U, destCorner / U,
                      0xFFFFFFFFu, &s.guiAtlas);
    }
    static void sprite(MenuState& s, const Cell& c, float x, float y) {
        textureBind(&s.guiAtlas);
        spriteDraw(&s.guiAtlas, floorf(x), floorf(y), c.w * HK, c.h * HK, c.x, c.y, c.w, c.h, 0xFFFFFFFFu);
    }

#if defined(PLATFORM_3DS)
    void drawUnder(MenuState& s) {
        ctrTabs(s, tab);
        ctrText(s, px0 + 9, py0 + 67, CreativeItems::tabName(tab), 0xFFFFFFFFu, 304, LCE_ALIGN_LEFT);
        ctrScroll(px0 + 280, py0 + 95, 101, page[tab] > 0, page[tab] < pages() - 1);
        title = "Item Selection";
    }
#else
    void drawPanel(MenuState& s) {
#if defined(PLATFORM_PS2)
        if (creativeArtEnsure()) {
            const float X = px0, Y = py0;
            const float kx = PANEL_W / 565.0f, ky = PANEL_H / 434.0f;
            textureBind(&s_panelArt);
            spriteDraw(&s_panelArt, floorf(X), floorf(Y), PANEL_W, PANEL_H,
                       0.0f, 0.0f, (float)s_panelArt.realW, (float)s_panelArt.realH, 0xFFFFFFFFu);

            // Selected tab art (first/last use the edge pieces, the last one
            // mirrored left-right).
            float artX, artW, artH;
            int srcX, srcW, srcH;
            if (tab == 0) {
                artX = 0.0f; artW = 71.0f; artH = 65.0f; srcX = 80; srcW = 71; srcH = 65;
            } else if (tab == CREATIVE_TABS - 1) {
                artX = 565.0f - 71.0f; artW = 71.0f; artH = 65.0f; srcX = 160; srcW = 71; srcH = 65;
            } else {
                artX = 70.4f * tab - 1.8f; artW = 74.0f; artH = 67.0f; srcX = 0; srcW = 74; srcH = 67;
            }
            textureBind(&s_uiArt);
            spriteDraw(&s_uiArt, floorf(X + artX * kx + 0.5f), floorf(Y + 0.5f),
                       artW * kx, artH * ky,
                       (float)srcX, 0.0f, (float)srcW, (float)srcH, 0xFFFFFFFFu);

            // Tab icons (8 cells of 64x64 in a 4x2 atlas).
            textureBind(&s_iconArt);
            const float iw = 64.0f * kx, ih = 64.0f * ky;
            for (int t = 0; t < CREATIVE_TABS; ++t) {
                const float cx = 70.4f * t + 35.2f, cy = 29.0f;
                const float lift = t == tab ? 1.0f * LCE_H_SY : 0.0f;
                spriteDraw(&s_iconArt, floorf(X + cx * kx - iw * 0.5f + 0.5f),
                           floorf(Y + cy * ky - ih * 0.5f - lift + 0.5f),
                           iw, ih, (float)((t % 4) * 64), (float)((t / 4) * 64),
                           64.0f, 64.0f, 0xFFFFFFFFu);
            }

            // Category title, centred above the grid.
            const char* title = CreativeItems::tabName(tab);
            const int tw = fontTextWidth(&s.font, title);
            fontDrawText(&s.font, floorf(X + (PANEL_W - (float)tw) * 0.5f + 0.5f),
                         floorf(Y + 31.0f * LCE_H_SY), title, 0xFF404040u, 1.0f);

            const int n = CreativeItems::pageCount(tab);
            if (n > 1) {
                const float at = page[tab] / (float)(n - 1);
                const float trackCx = 533.0f * kx;
                const float cy0 = 50.0f * LCE_H_SY, cy1 = 132.0f * LCE_H_SY;
                const float sz = 11.0f * LCE_H_SX;
                const float cy = cy0 + (cy1 - cy0) * at;
                textureBind(&s_uiArt);
                spriteDraw(&s_uiArt, floorf(X + trackCx - sz * 0.5f + 0.5f),
                           floorf(Y + cy - 10.8f * LCE_H_SY * 0.5f + 0.5f),
                           sz, 10.8f * LCE_H_SY, 0.0f, 72.0f, 48.0f, 48.0f, 0xFFFFFFFFu);

                const float aw = 9.0f * LCE_H_SX, ah = 5.0f * LCE_H_SY;
                const float ax = X + 214.0f * LCE_H_SX - aw * 0.5f;
                const float ayUp = Y + 38.0f * LCE_H_SY - ah * 0.5f;
                const float ayDn = Y + 145.0f * LCE_H_SY - ah * 0.5f;
                if (page[tab] > 0)
                    spriteDraw(&s_uiArt, floorf(ax + 0.5f), floorf(ayUp + 0.5f), aw, ah,
                               56.0f, 96.0f, 40.0f, 21.0f, 0xFFFFFFFFu);
                if (page[tab] < n - 1)
                    spriteDraw(&s_uiArt, floorf(ax + 0.5f), floorf(ayDn + 0.5f), aw, ah,
                               56.0f, 72.0f, 40.0f, 21.0f, 0xFFFFFFFFu);
                fontDrawTextShadow(&s.font, floorf(X + PANEL_W + 3.0f * LCE_H_SX),
                                   floorf(Y + 34.0f * LCE_H_SY), "L1", 0xFFE0E0E0u, 1.0f);
                fontDrawTextShadow(&s.font, floorf(X + PANEL_W + 3.0f * LCE_H_SX),
                                   floorf(Y + 141.0f * LCE_H_SY), "R1", 0xFFE0E0E0u, 1.0f);
            }
            fontDrawTextShadow(&s.font, floorf(X - 14.0f * LCE_H_SX),
                               floorf(Y + 8.0f * LCE_H_SY), "L2", 0xFFE0E0E0u, 1.0f);
            fontDrawTextShadow(&s.font, floorf(X + PANEL_W + 3.0f * LCE_H_SX),
                               floorf(Y + 8.0f * LCE_H_SY), "R2", 0xFFE0E0E0u, 1.0f);
            return;
        }
#endif
        static const Cell kOff = { LA_C_CTAB_OFF }, kOffLast = { LA_C_CTAB_OFF_LAST },
            kOnL = { LA_C_CTAB_ON_LEFT }, kOnM = { LA_C_CTAB_ON_MIDDLE }, kOnR = { LA_C_CTAB_ON_RIGHT },
            kTop = { LA_C_BODY_TOP }, kUp = { LA_C_CSCROLL_UP }, kDown = { LA_C_CSCROLL_DOWN },
            kThumb = { LA_C_CTHUMB };
        static const Cell kIcon[CREATIVE_TABS] = {
            { LA_C_ICON_STRUCTURES }, { LA_C_ICON_DECORATION }, { LA_C_ICON_REDSTONE_TRANSPORT },
            { LA_C_ICON_MATERIALS }, { LA_C_ICON_FOOD }, { LA_C_ICON_TOOLS }, { LA_C_ICON_BREWING },
            { LA_C_ICON_MISC } };
        const float X = px0, Y = py0, U = UI_SCALE;

        for (int t = 0; t < CREATIVE_TABS; ++t)
            nine(s, t == CREATIVE_TABS - 1 ? kOffLast : kOff, TAB_C, X + tabX(t), Y, tabW(t), TAB_H, TAB_DC);
        const float BY = Y + TAB_H;
        drawNinePatch(s, LA_PANEL, LA_PANEL_CORNER, X / U, BY / U, PANEL_W / U, (PANEL_H - TAB_H) / U,
                      LA_PANEL_DRAW / U, 0xFFFFFFFFu, &s.guiAtlas);
        textureBind(&s.guiAtlas);
        {
            const float C = LA_PANEL_CORNER, D = LA_PANEL_DRAW;
            spriteDraw(&s.guiAtlas, X, BY, D, D, kTop.x, kTop.y, C, C, 0xFFFFFFFFu);
            spriteDraw(&s.guiAtlas, X + D, BY, PANEL_W - 2.0f * D, D, kTop.x + C, kTop.y, C, C, 0xFFFFFFFFu);
            spriteDraw(&s.guiAtlas, X + PANEL_W - D, BY, D, D, kTop.x + 2.0f * C, kTop.y, C, C, 0xFFFFFFFFu);
        }
        {
            const Cell& on = tab == 0 ? kOnL : tab == CREATIVE_TABS - 1 ? kOnR : kOnM;
            const float top = Y - P(2.0f), bottom = BY + (UI_BIG ? 3.0f : 6.0f);
            nine(s, on, TAB_C, X + tabX(tab), top, tabW(tab) + (tab == CREATIVE_TABS - 1 ? 0.0f : UI_BIG ? 1.0f : 2.0f), bottom - top, TAB_DC);
        }

        for (int t = 0; t < CREATIVE_TABS; ++t) {
            const Cell& ic = kIcon[t];
            const float faceL = UI_BIG ? 3.0f : 6.0f, faceR = tabW(t) - (UI_BIG ? 2.0f : 4.0f), faceT = UI_BIG ? 3.0f : 6.0f, faceB = TAB_H;
            const float lift = t == tab ? P(2.0f) : 0.0f;
            sprite(s, ic, X + tabX(t) + floorf((faceL + faceR - ic.w * HK) / 2.0f),
                   Y - lift + floorf((faceT + faceB - ic.h * HK) / 2.0f));
        }
        lceDrawLabel(s, X + LABEL_X, Y + LABEL_Y, LABEL_W, LABEL_H, CreativeItems::tabName(tab), LCE_ALIGN_CENTRE);

        const int n = CreativeItems::pageCount(tab);
        const bool off = n <= 1;
        const unsigned int a = off ? 0x80000000u : 0xFF000000u;
        const float tx = X + SB_X + TRACK_IN_X, ty = Y + TRACK_Y;
        guiFill(tx, ty, TRACK_IN_W, TRACK_H, a | 0x323232u);
        guiFill(tx + 2 * HK, ty + 2 * HK, TRACK_IN_W - 2 * HK, TRACK_H - 2 * HK, a | 0xEBEBEBu);
        guiFill(tx + 2 * HK, ty + 2 * HK, TRACK_IN_W - 4 * HK, TRACK_H - 4 * HK, a | 0x8C8C8Cu);
        {

            const float travel = TRACK_H - THUMB;
            float at = off ? 0.0f : page[tab] / (float)(n - 1);
#if defined(PLATFORM_ANDROID)
            if (!off && inputTouchActive()) at = pos[tab] / slideEnd();
#endif
            const float thy = ty - P(2.0f) + (off ? 0.0f : floorf(travel * at + 0.5f));
            textureBind(&s.guiAtlas);
            spriteDraw(&s.guiAtlas, tx + (TRACK_IN_W - THUMB) / 2.0f, thy, kThumb.w * HK, kThumb.h * HK,
                       kThumb.x, kThumb.y, kThumb.w, kThumb.h, a | 0xFFFFFFu);
        }
        if (page[tab] > 0)
            sprite(s, kUp, tx + (TRACK_IN_W - kUp.w * HK) / 2.0f, Y + UP_Y + floorf((ARROW_H - kUp.h * HK) / 2.0f));
        if (page[tab] < n - 1)
            sprite(s, kDown, tx + (TRACK_IN_W - kDown.w * HK) / 2.0f, Y + DOWN_Y + floorf((ARROW_H - kDown.h * HK) / 2.0f));
    }
#endif
};

static LceCreativeScreen s_screen;
PLAYER_STATE(s_screen)
Screen& lceCreativeScreen() { return s_screen; }

void lceCreativeOpen() {
    s_screen.tab = 0;
    for (int i = 0; i < CREATIVE_TABS; i++) s_screen.page[i] = 0;
#if defined(PLATFORM_ANDROID)
    for (float& p : s_screen.pos) p = 0.0f;
#endif
    s_screen.reopen();
}
#if defined(PLATFORM_3DS)
void lceCreativeSetTab(int t) { s_screen.tab = t; }
#endif
void lceCreativeRemoved() { s_screen.removed(); }
int  lceCreativeHints(ButtonHint* h) { return s_screen.hints(h); }
