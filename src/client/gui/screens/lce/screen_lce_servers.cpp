// Multiplayer server list + Direct Connect for the LCE menu.
//
// Common code for every platform: navigation uses the shared LCE widgets,
// text entry goes through the platform OSK (startOsk) and the server list is
// persisted by external_servers (savePath("external_servers.txt"), which is
// writable on PC and every console backend).
//
// Selecting a server only ARMS the network target (RemoteClient); the actual
// Protocol-47 connection is pumped by the in-game hook once the player enters
// a world that hosts the remote terrain.

#include "client/gui/screens/lce/lce_screen.h"
#include "client/gui/screens/lce/lce_widgets.h"
#include "client/gui/screens/menu.h"
#include "platform/dialog.h"
#include "platform/input.h"
#include "world/level/storage/external_servers.h"

#include <cstdio>
#include <cstring>

// Defined in net/client_sync.cpp. Forward-declared to avoid pulling the whole
// session/chunk headers into this GUI translation unit.
namespace och { namespace net {
bool remote_client_parse_target(const char* text, char* host_out, int host_cap,
                                int* port_out);
void remote_client_arm_target(const char* host, int port);
void remote_client_clear_pending_room();
void remote_client_request_enter();
void remote_client_cancel_enter();
}}  // namespace och::net

namespace {

const int kRowDirect = 0;
const int kRowAdd = 1;
const int kRowPlayerName = 2;
const int kRowMaster = 3;
const int kHeadRows = 4;       // Direct, Add, Player Name, Master Server
const int kVisibleRows = 4;    // list rows; the strip below shows the address

enum Mode { MODE_LIST = 0, MODE_REMOVE_BOX, MODE_JOIN_BOX, MODE_ERROR_BOX };
enum OskField {
    OSK_NONE = 0,
    OSK_DIRECT,
    OSK_ADD_NAME,
    OSK_ADD_ADDR,
    OSK_PLAYER_NAME
};

ExternalServerList s_list;
bool s_loaded = false;

int s_sel = 0;
int s_scroll = 0;
LceScrollFlash s_flash;

int s_mode = MODE_LIST;
int s_boxSel = 0;
int s_removeIndex = -1;

char s_status[160] = "";
char s_addName[32] = "";
char s_lastAddr[128] = "127.0.0.1:25565";

bool s_oskPending = false;
int s_oskField = OSK_NONE;

void ensureLoaded() {
    if (s_loaded) return;
    externalServersLoad(&s_list);
    s_loaded = true;
    lceScrollFlashInit(s_flash);
}

int rowCount() { return kHeadRows + s_list.count; }

void clampSelection() {
    const int n = rowCount();
    if (s_sel < 0) s_sel = 0;
    if (s_sel >= n) s_sel = n - 1;
    if (s_sel < 0) s_sel = 0;
    if (s_scroll < 0) s_scroll = 0;
    const int maxScroll = n > kVisibleRows ? n - kVisibleRows : 0;
    if (s_scroll > maxScroll) s_scroll = maxScroll;
    if (s_sel < s_scroll) s_scroll = s_sel;
    if (s_sel >= s_scroll + kVisibleRows) s_scroll = s_sel - kVisibleRows + 1;
}

bool selectedIsServer() {
    return s_sel >= kHeadRows && s_sel < rowCount();
}

int selectedServerIndex() { return s_sel - kHeadRows; }

void rowLabel(int row, char* out, int cap) {
    if (row == kRowDirect) {
        std::snprintf(out, cap, "Direct Connect");
    } else if (row == kRowAdd) {
        std::snprintf(out, cap, "Add Server");
    } else if (row == kRowPlayerName) {
        // Keep the prefix short: lceRow reserves icon space and clips long text.
        std::snprintf(out, cap, "Name: %s", g_playerName);
    } else if (row == kRowMaster) {
        std::snprintf(out, cap, "Master Server");
    } else {
        const int i = row - kHeadRows;
        if (i >= 0 && i < s_list.count)
            std::snprintf(out, cap, "%s", s_list.servers[i].name);
        else
            std::snprintf(out, cap, "?");
    }
}

void selectedDetail(char* out, int cap) {
    if (s_sel == kRowDirect)
        std::snprintf(out, cap, "Type an address like 127.0.0.1:25565");
    else if (s_sel == kRowAdd)
        std::snprintf(out, cap, "Save a server name and address");
    else if (s_sel == kRowPlayerName)
        std::snprintf(out, cap, "Name shown to the server (letters, digits, _)");
    else if (s_sel == kRowMaster)
        std::snprintf(out, cap, "Browse public rooms or join by code");
    else if (selectedIsServer()) {
        const ExternalServer& sv = s_list.servers[selectedServerIndex()];
        std::snprintf(out, cap, "%s:%d", sv.addr, sv.port);
    } else
        out[0] = '\0';
}

void showError(const char* msg);

void beginOsk(LceState& s, int field, const char* title, const char* initial,
              int maxLen) {
    std::strncpy(s.menu->oskServerText, initial ? initial : "",
                 sizeof(s.menu->oskServerText) - 1);
    s.menu->oskServerText[sizeof(s.menu->oskServerText) - 1] = '\0';
    startOsk(OSK_TARGET_SERVER, title, s.menu->oskServerText, maxLen);
    // Some backends can refuse to open the OSK; do not leave a pending field
    // that would consume stale keyboard result state on the next frame.
    if (!menuOskUp()) {
        s_oskField = OSK_NONE;
        s_oskPending = false;
        showError("Text input is unavailable on this platform.");
        return;
    }
    s_oskField = field;
    s_oskPending = true;
}

void openDirectOsk(LceState& s) {
    beginOsk(s, OSK_DIRECT, "Direct Connect (host:port)", s_lastAddr, 96);
}

void openAddNameOsk(LceState& s) {
    beginOsk(s, OSK_ADD_NAME, "Server name", "", 31);
}

void openAddAddrOsk(LceState& s) {
    beginOsk(s, OSK_ADD_ADDR, "Server address (host:port)", s_lastAddr, 96);
}

void openPlayerNameOsk(LceState& s) {
    beginOsk(s, OSK_PLAYER_NAME, "Player Name", g_playerName,
             PLAYER_NAME_MAX);
}

void showError(const char* msg) {
    std::snprintf(s_status, sizeof(s_status), "%s", msg);
    s_mode = MODE_ERROR_BOX;
    s_boxSel = 0;
}

void armAndShowJoin(const char* host, int port, const char* label) {
    och::net::remote_client_arm_target(host, port);
    std::snprintf(s_status, sizeof(s_status),
                  "%s  Press OK to connect directly.", label);
    s_mode = MODE_JOIN_BOX;
    s_boxSel = 0;
}

void applyDirect(LceState& s, const char* text) {
    (void)s;
    char host[80];
    int port = 25565;
    if (!och::net::remote_client_parse_target(text, host, sizeof(host), &port)) {
        showError("Enter a valid host:port (port defaults to 25565).");
        return;
    }
    std::snprintf(s_lastAddr, sizeof(s_lastAddr), "%s:%d", host, port);
    char label[128];
    std::snprintf(label, sizeof(label), "Direct: %s:%d.", host, port);
    armAndShowJoin(host, port, label);
}

void applyAddAddress(LceState& s, const char* text) {
    char host[80];
    int port = 25565;
    if (!och::net::remote_client_parse_target(text, host, sizeof(host), &port)) {
        showError("Invalid server address. Use host:port.");
        return;
    }
    // Saving a server stores only host:port; an optional "CODE:PASS@" prefix
    // was a one-shot join descriptor and must not leak into a later join.
    och::net::remote_client_clear_pending_room();
    if (s_addName[0] == '\0') std::snprintf(s_addName, sizeof(s_addName), "Server");

    if (externalServersAdd(&s_list, s_addName, host, port)) {
        // Add already appended the entry (unique id) and attempted to persist;
        // keep the in-memory list as-is instead of re-reading the file.
        clampSelection();
        std::snprintf(s_status, sizeof(s_status), "Server \"%s\" added.", s_addName);
    } else {
        showError("Server list is full (16) or the entry is invalid.");
        return;
    }
    s_mode = MODE_LIST;
}

void connectSelected() {
    if (!selectedIsServer()) return;
    const ExternalServer& sv = s_list.servers[selectedServerIndex()];
    char label[96];
    std::snprintf(label, sizeof(label), "%s", sv.name);
    armAndShowJoin(sv.addr, sv.port, label);
}

void finalizeOsk(LceState& s) {
    s_oskPending = false;
    const int field = s_oskField;
    s_oskField = OSK_NONE;

    bool accepted = true;
#if defined(PLATFORM_PC)
    const int by = keyboardEndedBy();
    // ENTER confirms; ESC / clicking away cancels without applying.
    accepted = (by == KEYBOARD_END_ENTER);
    if (by == KEYBOARD_END_ESC || by == KEYBOARD_END_CLICK) accepted = false;
#endif

    char* text = s.menu->oskServerText;
    while (text[0] == ' ') std::memmove(text, text + 1, std::strlen(text));
    int len = (int)std::strlen(text);
    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\n' ||
                       text[len - 1] == '\r' || text[len - 1] == '\t'))
        text[--len] = '\0';

    if (!accepted || text[0] == '\0') return;  // cancelled / empty

    if (field == OSK_DIRECT) {
        applyDirect(s, text);
    } else if (field == OSK_ADD_NAME) {
        std::strncpy(s_addName, text, sizeof(s_addName) - 1);
        s_addName[sizeof(s_addName) - 1] = '\0';
        openAddAddrOsk(s);
    } else if (field == OSK_ADD_ADDR) {
        applyAddAddress(s, text);
    } else if (field == OSK_PLAYER_NAME) {
        // playerNameSet() applies the same offline-profile sanitisation the
        // login packet uses, then optionsSaveLater() persists PlayerName=.
        playerNameSet(text);
        optionsSaveLater();
        std::snprintf(s_status, sizeof(s_status),
                      "Player name set to \"%s\".", g_playerName);
        s_mode = MODE_LIST;
    }
}

void handleBoxInput(LceState& s, unsigned int pressed) {
    if (s_mode == MODE_REMOVE_BOX) {
        if (pressed & BTN_UP) s_boxSel = (s_boxSel + 1) % 2;
        if (pressed & BTN_DOWN) s_boxSel = (s_boxSel + 1) % 2;
        if (pressed & BTN_CIRCLE) { s_mode = MODE_LIST; return; }
        if (pressed & BTN_CROSS) {
            if (s_boxSel == 1 && s_removeIndex >= 0 &&
                s_removeIndex < s_list.count) {
                externalServersRemove(&s_list, s_removeIndex);
                if (s_sel >= rowCount()) s_sel = rowCount() - 1;
                clampSelection();
            }
            s_removeIndex = -1;
            s_mode = MODE_LIST;
        }
        return;
    }

    // Error acknowledgement: either face button dismisses it.
    if (s_mode == MODE_ERROR_BOX) {
        if (pressed & (BTN_CROSS | BTN_CIRCLE)) s_mode = MODE_LIST;
        return;
    }

    // Join confirmation: Cross/OK enters directly; Circle/Back cancels and
    // forgets the armed target instead of leaving a latent connection.
    if (s_mode == MODE_JOIN_BOX) {
        if (pressed & BTN_CIRCLE) {
            och::net::remote_client_cancel_enter();
            s_mode = MODE_LIST;
            return;
        }
        if (pressed & BTN_CROSS) {
            s_mode = MODE_LIST;
            och::net::remote_client_request_enter();
        }
    }
}

class ServersScreen : public LceScreen {
public:
    void renderContent(LceState& s) override;
    void handleInput(LceState& s, unsigned int pressed, unsigned int held) override;
};

void ServersScreen::renderContent(LceState& s) {
    ensureLoaded();

    const float frameW = LCE_JOIN_W + 2.0f * LCE_JOIN_PAD;
    const float frameX = (LCE_SCREEN_W - frameW) * 0.5f;
    const float paneX = frameX + LCE_JOIN_PAD;
    const float y = LCE_JOIN_LIST_Y;

    lceLogo();
    lcePanel(frameX, LCE_JOIN_FRAME_Y, frameW, LCE_JOIN_FRAME_H);
    lcePanelRecess(paneX, y, LCE_JOIN_W, LCE_JOIN_LIST_H, LCE_JOIN_WELL_FOCUS);
    lceTextFlatCentered(paneX + LCE_JOIN_W * 0.5f, y + LCE_JOIN_HDR_TY,
                        "Multiplayer", LCE_JOIN_HDR_COL, LCE_TEXT_1);

    const float rowX = paneX + LCE_JOIN_ROW_DX;
    char label[80];
    for (int i = 0; i < kVisibleRows; ++i) {
        const int idx = s_scroll + i;
        if (idx >= rowCount()) break;
        const float ry = y + LCE_JOIN_HDR_H + i * LCE_ROW_STEP;
        rowLabel(idx, label, sizeof(label));
        lceRow(rowX, ry, label, s_sel == idx, true, false);
    }

    lceScrollArrows(paneX + LCE_JOIN_W - LCE_JOIN_PAD,
                    y + LCE_JOIN_LIST_H - LCE_JOIN_ARROW_H + LCE_JOIN_ARROW_TY,
                    s_scroll > 0, s_scroll + kVisibleRows < rowCount(),
                    &s_flash, s.timeSec);

    char detail[110];
    selectedDetail(detail, sizeof(detail));
    lceTextClipped(rowX, y + LCE_JOIN_HDR_H + kVisibleRows * LCE_ROW_STEP + 2.0f,
                   detail, 0xFF666666u, LCE_TEXT_1,
                   LCE_JOIN_W - 2.0f * LCE_JOIN_ROW_DX, false);

    if (s_status[0] != '\0' && s_mode == MODE_LIST)
        lceTextClipped(rowX, y + LCE_JOIN_LIST_H - 12.0f, s_status,
                       0xFF2E7D32u, LCE_TEXT_1,
                       LCE_JOIN_W - 2.0f * LCE_JOIN_ROW_DX, false);

    const bool serverFocused = selectedIsServer();
    lceTooltips("Select", "Back", serverFocused ? "Remove" : 0, 0, 0, 0, 0, 0, 0,
                s.padHeld);

    if (s_mode == MODE_REMOVE_BOX) {
        char text[96];
        if (s_removeIndex >= 0 && s_removeIndex < s_list.count)
            std::snprintf(text, sizeof(text), "Remove \"%s\"?",
                          s_list.servers[s_removeIndex].name);
        else
            std::snprintf(text, sizeof(text), "Remove this server?");
        static const char* const kRemove[2] = { "Cancel", "Remove" };
        lceMessageBox("Remove Server", text, kRemove, 2, s_boxSel);
    } else if (s_mode == MODE_JOIN_BOX) {
        static const char* const kOk[1] = { "OK" };
        lceMessageBox("Join Server", s_status, kOk, 1, 0);
    } else if (s_mode == MODE_ERROR_BOX) {
        static const char* const kOk[1] = { "OK" };
        lceMessageBox("Address Error", s_status, kOk, 1, 0);
    }

    // Visible text field while the platform OSK captures input. The buffer is
    // updated live by menu_common's OSK pump (and on console the native OSK
    // covers this panel).
    if (s_oskPending) {
        const float ow = 330.0f;
        const float ox = (LCE_SCREEN_W - ow) * 0.5f;
        const float oy = 108.0f;
        lcePanel(ox, oy, ow, 64.0f);

        const char* title = "Server";
        const char* placeholder = "";
        if (s_oskField == OSK_DIRECT) {
            title = "Direct Connect";
            placeholder = "host:port";
        } else if (s_oskField == OSK_ADD_NAME) {
            title = "Server Name";
            placeholder = "My Server";
        } else if (s_oskField == OSK_ADD_ADDR) {
            title = "Server Address";
            placeholder = "host:port";
        } else if (s_oskField == OSK_PLAYER_NAME) {
            title = "Player Name";
            placeholder = "letters, digits, _";
        }
        lceEditBox(ox + 14.0f, oy + 12.0f, ow - 28.0f, 16.0f, title,
                   s.menu->oskServerText, placeholder, true);
#if defined(PLATFORM_PC)
        lceTextFlatCentered(LCE_SCREEN_W * 0.5f, oy + 52.0f,
                            "Enter: OK    Esc: Cancel", 0xFFDDDDDDu, LCE_TEXT_1);
#endif
    }
}

void ServersScreen::handleInput(LceState& s, unsigned int pressed,
                                unsigned int held) {
    (void)held;
    ensureLoaded();

    if (s_oskPending) {
        finalizeOsk(s);
        return;
    }

    if (s_mode != MODE_LIST) {
        handleBoxInput(s, pressed);
        return;
    }

    if (pressed & BTN_CIRCLE) {
        lceGoBack(s);
        return;
    }

    // SQUARE = delete on consoles; TRIANGLE also accepted because PC maps E
    // to TRIANGLE in menus (C maps to SQUARE on keyboard too).
    if ((pressed & (BTN_SQUARE | BTN_TRIANGLE)) && selectedIsServer()) {
        s_removeIndex = selectedServerIndex();
        s_boxSel = 0;
        s_mode = MODE_REMOVE_BOX;
        return;
    }

    lceListCursor(pressed, rowCount(), kVisibleRows, &s_sel, &s_scroll,
                  &s_flash, s.timeSec);
    clampSelection();

    if (pressed & BTN_CROSS) {
        if (s_sel == kRowDirect) {
            openDirectOsk(s);
        } else if (s_sel == kRowAdd) {
            openAddNameOsk(s);
        } else if (s_sel == kRowPlayerName) {
            openPlayerNameOsk(s);
        } else if (s_sel == kRowMaster) {
            lceGoTo(s, LCE_MASTER);
        } else if (selectedIsServer()) {
            connectSelected();
        }
    }
}

ServersScreen s_screen;

}  // namespace

LceScreen& lceServersScreen() { return s_screen; }
