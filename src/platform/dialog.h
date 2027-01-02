
#pragma once

enum {
    KEYBOARD_CLOSED  = 0,
    KEYBOARD_VISIBLE = 1,
    KEYBOARD_QUIT    = 2,
    KEYBOARD_BUSY    = 3,
};

enum { KEYBOARD_MAX = 255 };

int  keyboardTop();
bool keyboardOpen(const unsigned short* title, const unsigned short* text, int maxLen, bool inPlace = false, int caret = -1);
const unsigned short* keyboardLive();
int  keyboardCaret();
bool keyboardCaretShown();

extern bool (*keyboardFits)(const unsigned short* text);
#if defined(PLATFORM_PC)

enum { KEYBOARD_FIELD, KEYBOARD_LINES, KEYBOARD_PAGE };
extern int g_pcKeyboardKind;
enum { KEYBOARD_END_ENTER, KEYBOARD_END_ESC, KEYBOARD_END_UP, KEYBOARD_END_DOWN,
       KEYBOARD_END_PAGEUP, KEYBOARD_END_PAGEDOWN, KEYBOARD_END_CLICK, KEYBOARD_END_PAD,
       KEYBOARD_END_LINE0 };
int keyboardEndedBy();
#if !defined(PLATFORM_ANDROID)

bool padKeyboardOpen(const unsigned short* title, const unsigned short* text, int maxLen, bool inPlace, int caret);
int  padKeyboardStatus();
void padKeyboardStep(int status);
void padKeyboardClose();

void keyboardBox(const unsigned short* title, const unsigned short* text, int caret, bool full, bool caretOn);
int  padKeyboardTop();
int  padKeyboardCaret();
bool padKeyboardCaretShown();
const unsigned short* padKeyboardText();
bool keyboardOnPad();
#else
static inline bool keyboardOnPad() { return false; }
#endif
#endif
#if defined(PLATFORM_3DS)
extern bool g_keyboardMore;
#endif
int  keyboardStatus();
bool keyboardGaveUp();
void keyboardStep(int status);
const unsigned short* keyboardResult();

void systemNickname(char* out, int cap);

enum { PLAYER_NAME_MAX = 16 };

// Offline Protocol-47 profile names use [A-Za-z0-9_] and at most 16 chars.
// The engine's font encoding is ASCII-compatible for this range; unsupported
// bytes are dropped and other ASCII punctuation/spaces become underscores.
// Always writes a NUL-terminated non-empty fallback ("Player").
inline void normalizePlayerName(char* out, int out_cap, const char* name) {
    if (out == 0 || out_cap <= 0) return;
    out[0] = '\0';

    int n = 0;
    if (name != 0) {
        while (*name == ' ' || *name == '\t' || *name == '\r' || *name == '\n')
            ++name;
        const char* end = name;
        while (*end) ++end;
        while (end > name &&
               (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' ||
                end[-1] == '\n'))
            --end;

        for (const char* p = name; p < end && n < out_cap - 1; ++p) {
            const unsigned char c = static_cast<unsigned char>(*p);
            const bool allowed =
                (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_';
            if (allowed) {
                out[n++] = static_cast<char>(c);
            } else if (c < 0x80) {
                out[n++] = '_';
            }
            // Non-ASCII font bytes cannot be represented safely in the 1.8
            // login string; skip them rather than emitting several '_' bytes.
        }
    }
    out[n] = '\0';

    if (n == 0) {
        const char* fallback = "Player";
        int i = 0;
        while (fallback[i] && i < out_cap - 1) {
            out[i] = fallback[i];
            ++i;
        }
        out[i] = '\0';
    }
}

extern char g_playerName[PLAYER_NAME_MAX + 1];
void playerNameSet(const char* name);
extern char g_guestName[PLAYER_NAME_MAX + 1];
void guestNameSet(const char* name);
