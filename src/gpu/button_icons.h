
#ifndef MCPSP_GPU_BUTTON_ICONS_H
#define MCPSP_GPU_BUTTON_ICONS_H

#include "gpu/sprite.h"
#include "gpu/texture.h"
#include "platform/platform.h"
#if defined(PLATFORM_WII)
extern int g_wiiPad;
extern bool g_wiiPlaying, g_wiiNunchuk;
extern int g_wiiRemoteMap;
extern int g_japaneseLayout;
#endif

extern Texture g_btnIcons;
extern bool    g_btnIconsHave;

enum ButtonIcon {
    BTN_ICON_L, BTN_ICON_R,
    BTN_ICON_UP, BTN_ICON_DOWN, BTN_ICON_LEFT, BTN_ICON_RIGHT,
    BTN_ICON_TRIANGLE, BTN_ICON_CIRCLE, BTN_ICON_SQUARE, BTN_ICON_CROSS,
    BTN_ICON_START, BTN_ICON_SELECT,
    BTN_ICON_L1, BTN_ICON_R1, BTN_ICON_L2, BTN_ICON_R2,
    BTN_ICON_L3, BTN_ICON_R3,

    BTN_ICON_PS_START, BTN_ICON_PS_SELECT,
    BTN_ICON_DPAD,

    BTN_ICON_ANALOG, BTN_ICON_LSTICK, BTN_ICON_RSTICK,

    BTN_ICON_ANALOG_TILT,
    BTN_ICON_COUNT
};

struct ButtonIconRect { float x, y, w, h, pressedDx, pressedDy; };

inline ButtonIconRect buttonIconRect(ButtonIcon i, bool pressed = false) {
#if defined(PLATFORM_PS2)
    // PS2 uses the Legacy Console / OptiCraft Heritage buttons_ps2 design:
    // 32x32 cells (18 logical px on screen) in a 6-column atlas, plus the
    // directional/stick glyphs in the last cells.
    (void)pressed;
    static const unsigned char kCell[BTN_ICON_COUNT] = {
        5, 6,          // L, R (shoulder fallback -> L1/R1)
        13, 14, 15, 16,// UP, DOWN, LEFT, RIGHT
        3, 1, 2, 0,    // TRIANGLE, CIRCLE, SQUARE, CROSS
        12, 11,        // START, SELECT
        5, 6, 7, 8,    // L1, R1, L2, R2
        9, 10,         // L3, R3
        12, 11,        // PS_START, PS_SELECT
        4,             // DPAD
        17, 18, 19, 20 // ANALOG, LSTICK, RSTICK, ANALOG_TILT
    };
    static_assert(sizeof(kCell) == BTN_ICON_COUNT, "kCell out of step with ButtonIcon");
    const int c = kCell[i];
    return ButtonIconRect{ (float)((c % 6) * 34), (float)((c / 6) * 34), 18.0f, 18.0f, 0.0f, 0.0f };
#endif
#if defined(PLATFORM_WII)

    static_assert(BTN_ICON_COUNT == 25, "tools/mkicons_wii.py lists 25 icons");
    int c = i, row = g_wiiPad;
    if (g_wiiPad == 0 && g_wiiPlaying) c = i == BTN_ICON_L1 ? BTN_ICON_LEFT : i == BTN_ICON_R1 ? BTN_ICON_RIGHT : i;
    if (g_wiiPad == 2 && g_wiiRemoteMap) {
        const bool left = g_wiiRemoteMap == 2;
        switch (i) {
        case BTN_ICON_CROSS:  c = BTN_ICON_R3; break;
        case BTN_ICON_R3:     c = BTN_ICON_CROSS; break;
        case BTN_ICON_R: case BTN_ICON_R2: c = left ? BTN_ICON_L : BTN_ICON_R; break;
        case BTN_ICON_L: case BTN_ICON_L2: c = left ? BTN_ICON_R : BTN_ICON_L; break;
        case BTN_ICON_L1: c = BTN_ICON_TRIANGLE; break;
        case BTN_ICON_R1: c = BTN_ICON_SQUARE; break;
        case BTN_ICON_TRIANGLE: c = BTN_ICON_SELECT; break;
        case BTN_ICON_SQUARE: row = 3; c = 25; break;
        case BTN_ICON_RSTICK: c = BTN_ICON_LSTICK; break;
        case BTN_ICON_LSTICK: c = BTN_ICON_DPAD; break;
        default: break;
        }
    }
    if (g_wiiPad == 3) {
        if (g_japaneseLayout) c = i == BTN_ICON_CROSS ? BTN_ICON_CIRCLE : i == BTN_ICON_CIRCLE ? BTN_ICON_CROSS : i;
        if (!g_wiiNunchuk) c = i == BTN_ICON_TRIANGLE ? 25 : i == BTN_ICON_SQUARE ? 26 : c;
    }
    return ButtonIconRect{ (float)(c % 16 * 16), (float)((row * 4 + (pressed ? 2 : 0) + c / 16) * 16), 16.0f, 16.0f, 0.0f, 32.0f };
#endif

    static const ButtonIconRect kRects[] = {
#if defined(PLATFORM_XBOX)
        { 66.0f,  64.0f, 10.0f, 14.0f, 0.0f, 16.0f },
        { 97.0f,  64.0f, 10.0f, 14.0f, 0.0f, 16.0f },
#else
        {  0.0f,  80.0f, 29.0f, 13.0f, 0.0f, 16.0f },
        { 32.0f,  80.0f, 29.0f, 13.0f, 0.0f, 16.0f },
#endif

        { 32.0f,  64.0f, 15.0f, 15.0f,  0.0f, 0.0f },
        {  0.0f,  64.0f, 15.0f, 15.0f,  0.0f, 0.0f },
        { 16.0f,  64.0f, 15.0f, 15.0f,  0.0f, 0.0f },
        { 48.0f,  64.0f, 15.0f, 15.0f,  0.0f, 0.0f },
        { 16.0f,  32.0f, 15.0f, 15.0f, 0.0f, 16.0f },
        { 16.0f,   0.0f, 15.0f, 15.0f, 0.0f, 16.0f },
        {  0.0f,  32.0f, 15.0f, 15.0f, 0.0f, 16.0f },
        {  0.0f,   0.0f, 15.0f, 15.0f, 0.0f, 16.0f },
#if defined(PLATFORM_XBOX)
        { 32.0f,  32.0f, 15.0f,  9.0f, 0.0f, 16.0f },
        { 32.0f,   0.0f, 15.0f,  9.0f, 0.0f, 16.0f },
        { 64.0f,  96.0f, 13.0f, 13.0f, 0.0f, 16.0f },
        { 96.0f,  96.0f, 13.0f, 13.0f, 0.0f, 16.0f },
        { 66.0f,  64.0f, 10.0f, 14.0f, 0.0f, 16.0f },
        { 97.0f,  64.0f, 10.0f, 14.0f, 0.0f, 16.0f },
#else
        { 32.0f,  33.0f, 31.0f, 13.0f, 0.0f, 16.0f },
        { 32.0f,   1.0f, 31.0f, 13.0f, 0.0f, 16.0f },
        { 64.0f,  96.0f, 29.0f, 13.0f, 0.0f, 16.0f },
        { 96.0f,  96.0f, 29.0f, 13.0f, 0.0f, 16.0f },
        { 64.0f,  64.0f, 29.0f, 15.0f, 0.0f, 16.0f },
        { 96.0f,  64.0f, 29.0f, 15.0f, 0.0f, 16.0f },
#endif
        { 98.0f,  33.0f, 13.0f, 15.0f,  0.0f, 0.0f },
        { 114.0f, 33.0f, 13.0f, 15.0f,  0.0f, 0.0f },

#if defined(PLATFORM_XBOX)
        { 32.0f,  32.0f, 15.0f,  9.0f, 0.0f, 16.0f },
        { 32.0f,   0.0f, 15.0f,  9.0f, 0.0f, 16.0f },
#else
        {  2.0f, 116.0f, 12.0f,  8.0f, 32.0f, 0.0f },
        { 18.0f, 116.0f, 12.0f,  8.0f, 32.0f, 0.0f },
#endif
        { 96.0f,  48.0f, 15.0f, 15.0f,  0.0f, 0.0f },
        { 82.0f,  50.0f, 13.0f, 13.0f,  0.0f, 0.0f },
        { 82.0f,  34.0f, 13.0f, 13.0f,  0.0f, 0.0f },
        { 66.0f,  34.0f, 13.0f, 13.0f,  0.0f, 0.0f },
        { 66.0f,  48.0f, 13.0f, 15.0f,  0.0f, 0.0f },
    };

    static_assert(sizeof(kRects) / sizeof(kRects[0]) == BTN_ICON_COUNT, "kRects out of step with ButtonIcon");
    ButtonIconRect r = kRects[i];
    if (pressed) { r.x += r.pressedDx; r.y += r.pressedDy; }
    return r;
}

inline void buttonIconDraw(ButtonIcon i, float x, float y, bool pressed = false,
                           float scale = 1.0f, unsigned int color = 0xFFFFFFFF) {
    if (!g_btnIconsHave) return;
    const ButtonIconRect r = buttonIconRect(i, pressed);
    textureBind(&g_btnIcons);
#if defined(PLATFORM_PS2)
    // PS2 cells are 32x32 source texels (stride 34) drawn into an 18 px logical
    // box (r.w x r.h).
    (void)pressed;
    spriteDraw(&g_btnIcons, x, y, r.w * scale, r.h * scale, r.x, r.y, 32.0f, 32.0f, color);
#else
    spriteDraw(&g_btnIcons, x, y, r.w * scale, r.h * scale, r.x, r.y, r.w, r.h, color);
#endif
}

#endif
