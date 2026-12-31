
#include "client/gui/screens/lce/lce_screen.h"
#include "gpu/gui_atlas.h"
#include "client/gui/screens/lce/lce_theme.h"
#include "client/gui/screens/lce/lce_widgets.h"

#include "client/gui/screens/menu.h"
#include "platform/input.h"
#include "render/render_manager.h"

void appRequestExit();

namespace {

const char* kItems[] = {
    "Play Game",
    "Multiplayer",
    "Achievements",
    "Help & Options",
    "Exit Game",
};
const int kCount = (int)(sizeof(kItems) / sizeof(kItems[0]));

#if defined(PLATFORM_PS2)
const float kMainBtnY0 = 122.0f;
const char* const kMainVersion = "OCH-EX PS2 0.1";
#endif

class MainScreen : public LceScreen {
public:
    void renderContent(LceState& s);
    void handleInput(LceState& s, unsigned int pressed, unsigned int held);
};

void MainScreen::renderContent(LceState& s) {
    lceLogo();
    if (s.splash) {

        float cx, cy, box;
        lceSplashSpot(&cx, &cy, &box);
        lceSplash(cx, cy, s.splash, s.timeSec, box);
    }

    for (int i = 0; i < kCount; i++) {
#if defined(PLATFORM_PS2)
        lceButton(LCE_MENU_BTN_X, kMainBtnY0 + i * LCE_MENU_BTN_STEP, kItems[i],
                  s.mainSel == i, true, LCE_MENU_BTN_W, LCE_MENU_BTN_H);
#else
        lceButton(LCE_BTN_X, LCE_BTN_Y0 + i * LCE_BTN_STEP, kItems[i],
                  s.mainSel == i, true);
#endif
    }

#if defined(PLATFORM_PS2)
    if (MenuState* m = g_lce.menu) {
        const ButtonHint hints[2] = {
            { BTN_ICON_DPAD, 0, "Navigate" },
            menuFaceHint(true, "Select"),
        };
        buttonHintsDraw(*m, hints, 2, UI_HINTS_Y, 1.0f);
        const int vw = lceTextWidth(kMainVersion, LCE_TEXT_1);
        lceText(LCE_SCREEN_W - 2.0f - (float)vw, 261.0f, kMainVersion, 0xFFFFFFFFu, 1.0f);
    }
#else
    lceTooltips("Select", 0, 0, 0, 0, 0, 0, 0, 0, s.padHeld);
#endif
}

void MainScreen::handleInput(LceState& s, unsigned int pressed, unsigned int held) {
    (void)held;
    if (pressed & BTN_UP)   s.mainSel = (s.mainSel + kCount - 1) % kCount;
    if (pressed & BTN_DOWN) s.mainSel = (s.mainSel + 1) % kCount;

    if (pressed & BTN_CROSS) {
        switch (s.mainSel) {
            case 0: lceGoTo(s, LCE_STARTGAME);    break;
            case 1: lceGoTo(s, LCE_SERVERS);      break;
            case 2: lceGoTo(s, LCE_ACHIEVEMENTS); break;
            case 3: lceGoTo(s, LCE_HELPOPTIONS);  break;
            default: appRequestExit();            break;
        }
    }
}

MainScreen s_screen;

}

LceScreen& lceMainScreen() { return s_screen; }
