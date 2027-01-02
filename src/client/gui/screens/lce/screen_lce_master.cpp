// Master Server room browser for the LCE menu.
//
// Public room list (HTTP /api/v1/rooms) + join-by-code against the OCH-EX
// master relay. Selecting a room or entering a code builds the same
// "CODE[:PASS]@host:relayPort" target the Direct Connect path understands and
// arms RemoteClient through the existing C helpers, so the actual Protocol 47
// session/chunk pipeline is unchanged.
//
// Common code for every platform. Networking is a short bounded synchronous
// fetch (the LAN master answers in milliseconds); the heavy connect happens
// later in the joining overlay, exactly like Direct Connect.

#include "client/gui/screens/lce/lce_screen.h"
#include "client/gui/screens/lce/lce_widgets.h"
#include "client/gui/screens/menu.h"
#include "platform/dialog.h"
#include "platform/input.h"

#include "net/master_directory.h"
#include "net/master_room.h"
#include "net/master_settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Defined in net/client_sync.cpp; local forward declarations avoid pulling the
// whole session header into this GUI translation unit.
namespace och { namespace net {
bool remote_client_parse_target(const char* text, char* host_out, int host_cap,
                                int* port_out);
void remote_client_arm_target(const char* host, int port);
void remote_client_cancel_enter();
void remote_client_request_enter();
}}  // namespace och::net

namespace {

const int kActionRows = 3;  // Refresh, Join by code, Master host
const int kVisibleRows = 5;
const int kMaxRooms = 12;
const float kRowStep = 24.0f;

enum Mode { MODE_LIST = 0, MODE_JOIN_BOX, MODE_ERROR_BOX };
enum OskField { OSK_NONE = 0, OSK_HOST, OSK_CODE, OSK_PASS };

och::net::master::MasterSettings s_cfg;
bool s_cfgLoaded = false;

std::vector<och::net::master::MasterRoomInfo> s_rooms;

int s_sel = 0;
int s_scroll = 0;
LceScrollFlash s_flash;
bool s_flashInit = false;

int s_mode = MODE_LIST;
char s_status[160] = "Refresh to load public rooms.";
char s_pendingCode[16] = "";
bool s_openPasswordNext = false;

bool s_oskPending = false;
int s_oskField = OSK_NONE;

void ensureLoaded() {
    if (s_cfgLoaded) return;
    s_cfg = och::net::master::master_settings_load();
    s_cfgLoaded = true;
    if (!s_flashInit) { lceScrollFlashInit(s_flash); s_flashInit = true; }
}

int rowCount() { return kActionRows + static_cast<int>(s_rooms.size()); }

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

void setStatus(const char* msg) {
    std::snprintf(s_status, sizeof(s_status), "%s", msg ? msg : "");
}

void showError(const char* msg) {
    setStatus(msg);
    s_mode = MODE_ERROR_BOX;
}

void saveCfg() { och::net::master::master_settings_save(s_cfg); }

void doRefresh() {
    setStatus("Refreshing room list...");
    const std::string hp = std::string(s_cfg.host) + ":" + std::to_string(s_cfg.http_port);
    och::net::master::DirectoryResult r =
        och::net::master::fetch_rooms(hp, 4000);
    if (!r.ok) {
        std::string msg = "Could not reach master (";
        msg += r.error.empty() ? "error" : r.error;
        msg += "). Check Host / network.";
        showError(msg.c_str());
        return;
    }
    s_rooms = std::move(r.rooms);
    if (static_cast<int>(s_rooms.size()) > kMaxRooms) s_rooms.resize(kMaxRooms);
    if (s_sel >= rowCount()) s_sel = 0;
    clampSelection();
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d public room(s). Select to join.",
                  static_cast<int>(s_rooms.size()));
    setStatus(buf);
}

void armJoin(const std::string& code, const std::string& password) {
    if (!och::net::master::valid_code(code)) {
        showError("Invalid room code (6 chars).");
        return;
    }
    char target[224];
    if (password.empty()) {
        std::snprintf(target, sizeof(target), "%s@%s:%d",
                      code.c_str(), s_cfg.host, s_cfg.relay_port);
    } else {
        std::snprintf(target, sizeof(target), "%s:%s@%s:%d",
                      code.c_str(), password.c_str(), s_cfg.host, s_cfg.relay_port);
    }

    char host[80];
    int port = s_cfg.relay_port;
    if (!och::net::remote_client_parse_target(target, host, sizeof(host), &port)) {
        showError("Could not build the relay address.");
        return;
    }
    och::net::remote_client_arm_target(host, port);

    std::snprintf(s_status, sizeof(s_status),
                  "Room %.6s via %s:%d. Press OK to connect.",
                  code.c_str(), s_cfg.host, port);
    s_mode = MODE_JOIN_BOX;
}

void beginOsk(LceState& s, int field, const char* title, const char* initial, int maxLen) {
    std::strncpy(s.menu->oskServerText, initial ? initial : "",
                 sizeof(s.menu->oskServerText) - 1);
    s.menu->oskServerText[sizeof(s.menu->oskServerText) - 1] = '\0';
    startOsk(OSK_TARGET_SERVER, title, s.menu->oskServerText, maxLen);
    if (!menuOskUp()) {
        s_oskField = OSK_NONE;
        s_oskPending = false;
        showError("Text input is unavailable on this platform.");
        return;
    }
    s_oskField = field;
    s_oskPending = true;
}

void openHostOsk(LceState& s) {
    beginOsk(s, OSK_HOST, "Master Host (IP or IP:HTTP port)", s_cfg.host, 78);
}
void openCodeOsk(LceState& s) {
    beginOsk(s, OSK_CODE, "Room Code", s_cfg.last_code, 8);
}
void openPasswordOsk(LceState& s) {
    beginOsk(s, OSK_PASS, "Room Password (blank = public)", "", 40);
}

void finalizeOsk(LceState& s) {
    s_oskPending = false;
    const int field = s_oskField;
    s_oskField = OSK_NONE;

    bool cancelled = false;
    bool accepted = true;
#if defined(PLATFORM_PC)
    const int by = keyboardEndedBy();
    accepted = (by == KEYBOARD_END_ENTER);
    if (by == KEYBOARD_END_ESC || by == KEYBOARD_END_CLICK) {
        accepted = false;
        cancelled = true;
    }
#endif

    char* text = s.menu->oskServerText;
    while (text[0] == ' ') std::memmove(text, text + 1, std::strlen(text));
    int len = static_cast<int>(std::strlen(text));
    while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == '\n' ||
                       text[len - 1] == '\r' || text[len - 1] == '\t'))
        text[--len] = '\0';

    if (cancelled) return;

    if (field == OSK_HOST) {
        if (!accepted || text[0] == '\0') return;
        // Accept "host" or "host:httpPort" (IPv4/hostname; no bracketed IPv6).
        std::string v = text;
        const auto colon = v.rfind(':');
        if (colon != std::string::npos) {
            const std::string tail = v.substr(colon + 1);
            bool numeric = !tail.empty();
            for (char c : tail)
                if (c < '0' || c > '9') numeric = false;
            if (numeric) {
                const int p = std::atoi(tail.c_str());
                if (p > 0 && p < 65536) s_cfg.http_port = p;
                v = v.substr(0, colon);
            }
        }
        std::strncpy(s_cfg.host, v.c_str(), sizeof(s_cfg.host) - 1);
        s_cfg.host[sizeof(s_cfg.host) - 1] = '\0';
        saveCfg();
        setStatus("Master host saved. Refresh to load rooms.");
        return;
    }

    if (field == OSK_CODE) {
        if (!accepted || text[0] == '\0') return;
        const std::string code = och::net::master::normalize_code(text);
        if (!och::net::master::valid_code(code)) {
            showError("Code must be 6 chars (no 0/O/1/I).");
            return;
        }
        std::strncpy(s_cfg.last_code, code.c_str(), sizeof(s_cfg.last_code) - 1);
        s_cfg.last_code[sizeof(s_cfg.last_code) - 1] = '\0';
        saveCfg();
        std::strncpy(s_pendingCode, code.c_str(), sizeof(s_pendingCode) - 1);
        s_pendingCode[sizeof(s_pendingCode) - 1] = '\0';
        // Open the password field on the next frame (avoid chaining two OSKs
        // in the same input close).
        s_openPasswordNext = true;
        return;
    }

    if (field == OSK_PASS) {
        // Password may be empty for a public code join; only an explicit
        // cancel aborts (handled above).
        armJoin(s_pendingCode, std::string(text));
        return;
    }
}

const char* actionLabel(int row, char* buf, int cap) {
    if (row == 0) return "Refresh rooms";
    if (row == 1) return "Join by code";
    std::snprintf(buf, cap, "Host: %s", s_cfg.host);
    return buf;
}

void selectedDetail(int row, char* out, int cap) {
    if (row == 0)
        std::snprintf(out, cap, "Fetch public rooms from the master.");
    else if (row == 1)
        std::snprintf(out, cap, "Enter the 6-char code (password if private).");
    else if (row == 2)
        std::snprintf(out, cap, "Directory http port %d, relay port %d.",
                      s_cfg.http_port, s_cfg.relay_port);
    else {
        const int i = row - kActionRows;
        if (i >= 0 && i < static_cast<int>(s_rooms.size())) {
            const auto& r = s_rooms[i];
            std::snprintf(out, cap, "Code %s   %d/%d   %s",
                          r.code.c_str(), r.players, r.max_players,
                          r.platform.empty() ? "?" : r.platform.c_str());
        } else {
            out[0] = '\0';
        }
    }
}

class MasterRoomsScreen : public LceScreen {
public:
    void renderContent(LceState& s) override;
    void handleInput(LceState& s, unsigned int pressed, unsigned int held) override;
};

void MasterRoomsScreen::renderContent(LceState& s) {
    ensureLoaded();

    const float frameW = LCE_JOIN_W + 2.0f * LCE_JOIN_PAD;
    const float frameX = (LCE_SCREEN_W - frameW) * 0.5f;
    const float paneX = frameX + LCE_JOIN_PAD;
    const float listY = LCE_JOIN_LIST_Y;

    lceLogo();
    lcePanel(frameX, LCE_JOIN_FRAME_Y, frameW, LCE_JOIN_FRAME_H);
    lcePanelRecess(paneX, listY, LCE_JOIN_W, LCE_JOIN_LIST_H, LCE_JOIN_WELL_FOCUS);
    lceTextFlatCentered(paneX + LCE_JOIN_W * 0.5f, listY + 5.0f,
                        "Master Server", LCE_JOIN_HDR_COL, LCE_TEXT_1);

    const float rowX = paneX + LCE_JOIN_ROW_DX;
    const float rowsTop = listY + LCE_JOIN_HDR_H;

    char label[96];
    for (int i = 0; i < kVisibleRows; ++i) {
        const int idx = s_scroll + i;
        if (idx >= rowCount()) break;
        const float ry = rowsTop + i * kRowStep;
        if (idx < kActionRows) {
            lceRow(rowX, ry, actionLabel(idx, label, sizeof(label)),
                   s_sel == idx, true, false);
        } else {
            const auto& r = s_rooms[idx - kActionRows];
            std::snprintf(label, sizeof(label), "%s  %s",
                          r.code.c_str(), r.name.c_str());
            lceRow(rowX, ry, label, s_sel == idx, true, false);
        }
    }

    lceScrollArrows(paneX + LCE_JOIN_W - LCE_JOIN_PAD,
                    listY + LCE_JOIN_LIST_H - LCE_JOIN_ARROW_H + LCE_JOIN_ARROW_TY,
                    s_scroll > 0,
                    s_scroll + kVisibleRows < rowCount(),
                    &s_flash, s.timeSec);

    char detail[128];
    selectedDetail(s_sel, detail, sizeof(detail));
    lceTextClipped(rowX, rowsTop + kVisibleRows * kRowStep + 2.0f,
                   detail, 0xFF666666u, LCE_TEXT_1,
                   LCE_JOIN_W - 2.0f * LCE_JOIN_ROW_DX, false);

    const bool roomFocused = s_sel >= kActionRows;
    lceTooltips("Select", "Back", roomFocused ? "Join" : 0,
                0, 0, 0, 0, 0, 0, s.padHeld);

    // Footer status (green normally, reused by error box text).
    lceTextClipped(rowX, listY + LCE_JOIN_LIST_H - 12.0f,
                   s_status, 0xFF2E7D32u, LCE_TEXT_1,
                   LCE_JOIN_W - 2.0f * LCE_JOIN_ROW_DX, false);

    if (s_mode == MODE_JOIN_BOX) {
        static const char* const kOk[1] = { "OK" };
        lceMessageBox("Join Master Room", s_status, kOk, 1, 0);
    } else if (s_mode == MODE_ERROR_BOX) {
        static const char* const kOk[1] = { "OK" };
        lceMessageBox("Master", s_status, kOk, 1, 0);
    }

    if (s_oskPending) {
        const float ow = 330.0f;
        const float ox = (LCE_SCREEN_W - ow) * 0.5f;
        const float oy = 108.0f;
        lcePanel(ox, oy, ow, 64.0f);

        const char* title = "Master";
        const char* placeholder = "";
        if (s_oskField == OSK_HOST) { title = "Master Host"; placeholder = "192.168.1.20[:10000]"; }
        else if (s_oskField == OSK_CODE) { title = "Room Code"; placeholder = "ABC234"; }
        else if (s_oskField == OSK_PASS) { title = "Password"; placeholder = "blank = public"; }

        lceEditBox(ox + 14.0f, oy + 12.0f, ow - 28.0f, 16.0f, title,
                   s.menu->oskServerText, placeholder, true);
#if defined(PLATFORM_PC)
        lceTextFlatCentered(LCE_SCREEN_W * 0.5f, oy + 52.0f,
                            "Enter: OK    Esc: Cancel", 0xFFDDDDDDu, LCE_TEXT_1);
#endif
    }
}

void MasterRoomsScreen::handleInput(LceState& s, unsigned int pressed, unsigned int held) {
    (void)held;
    ensureLoaded();

    if (s_oskPending) {
        finalizeOsk(s);
        return;
    }

    // Deferred chained OSK (code -> password), opened on a fresh frame.
    if (s_openPasswordNext) {
        s_openPasswordNext = false;
        openPasswordOsk(s);
        return;
    }

    if (s_mode != MODE_LIST) {
        if (pressed & BTN_CIRCLE) {
            if (s_mode == MODE_JOIN_BOX) och::net::remote_client_cancel_enter();
            s_mode = MODE_LIST;
            return;
        }
        if (pressed & BTN_CROSS) {
            if (s_mode == MODE_JOIN_BOX) {
                s_mode = MODE_LIST;
                och::net::remote_client_request_enter();
            } else {
                s_mode = MODE_LIST;  // error acknowledgement
            }
            return;
        }
        return;
    }

    if (pressed & BTN_CIRCLE) {
        lceGoBack(s);
        return;
    }

    lceListCursor(pressed, rowCount(), kVisibleRows, &s_sel, &s_scroll,
                  &s_flash, s.timeSec);
    clampSelection();

    if (!(pressed & BTN_CROSS)) return;

    if (s_sel == 0) {
        doRefresh();
    } else if (s_sel == 1) {
        openCodeOsk(s);
    } else if (s_sel == 2) {
        openHostOsk(s);
    } else {
        const int i = s_sel - kActionRows;
        if (i >= 0 && i < static_cast<int>(s_rooms.size())) {
            // Listed rooms are public (private rooms never appear in the list).
            armJoin(s_rooms[i].code, std::string());
        }
    }
}

MasterRoomsScreen s_masterScreen;

}  // namespace

LceScreen& lceMasterScreen() { return s_masterScreen; }
