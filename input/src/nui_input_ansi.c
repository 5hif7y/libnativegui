// Terminal (VT / xterm) input parser: bytes typed in a terminal -> NuiInputEvents.
// Used by the POSIX backend; platform-independent, so it can parse any byte
// stream (a pty, a socket, a test). See nui_input_parse_ansi in nui_input.h.
//
// Understood: UTF-8 text; Enter (CR, LF, CR LF), Tab, Backspace (BS, DEL),
// Ctrl+letter and Ctrl+Space; ESC as a key (alone, or before ESC) and as
// Alt (ESC + key); CSI cursor / editing / function keys with xterm modifier
// parameters (ESC [ 1 ; 5 A = Ctrl+Up); SS3 keys (ESC O A, ESC O P = F1);
// mouse reports in SGR (1006), urxvt (1015) and X10 forms, wheel included.
// Anything else is consumed and ignored.
#include "../include/nui_input.h"
#include <string.h>

#define CSI_MAX 64  // longer "sequences" are garbage

static void push_key(int keycode, uint32_t mod) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = NUI_INPUT_EVENT_KEY_DOWN;
    e.timestamp = nui_input_get_ticks();
    e.data.key.keycode = (uint16_t)keycode;
    e.data.key.mod = mod;
    nui_input_push_event(&e);
}

static void push_text(const unsigned char* s, int n) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = NUI_INPUT_EVENT_TEXT_INPUT;
    e.timestamp = nui_input_get_ticks();
    memcpy(e.data.text, s, (size_t)n);
    nui_input_push_event(&e);
}

static void push_mouse(uint32_t type, int button, int x, int y, uint32_t mod) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    e.timestamp = nui_input_get_ticks();
    if (type == NUI_INPUT_EVENT_MOUSE_MOVE) {
        e.data.mouse_move.x = (int16_t)x;
        e.data.mouse_move.y = (int16_t)y;
    } else {
        e.data.mouse_btn.x = (int16_t)x;
        e.data.mouse_btn.y = (int16_t)y;
        e.data.mouse_btn.button = (uint8_t)button;
        e.data.mouse_btn.clicks = 1;
        e.data.mouse_btn.mod = (uint8_t)mod;
    }
    nui_input_push_event(&e);
}

static void push_wheel(float dx, float dy, int x, int y) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = NUI_INPUT_EVENT_MOUSE_WHEEL;
    e.timestamp = nui_input_get_ticks();
    e.data.wheel.dx = dx;
    e.data.wheel.dy = dy;
    e.data.wheel.x = (int16_t)x;
    e.data.wheel.y = (int16_t)y;
    nui_input_push_event(&e);
}

// Key code of a printable ASCII character: letters as 'A'..'Z' (like
// libnativegui), anything else as itself.
static int ascii_key(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
}

// A single-byte key (control or printable); text for printable ones.
static void push_byte_key(unsigned char c, uint32_t mod, int with_text) {
    if (c == '\r' || c == '\n') push_key(NUI_INPUT_KEY_ENTER, mod);
    else if (c == '\t') push_key(NUI_INPUT_KEY_TAB, mod);
    else if (c == 0x7F || c == 0x08) push_key(NUI_INPUT_KEY_BACKSPACE, mod);
    else if (c == 0x1B) push_key(NUI_INPUT_KEY_ESCAPE, mod);
    else if (c == 0) push_key(NUI_INPUT_KEY_SPACE, mod | NUI_INPUT_MOD_CTRL);
    else if (c < 0x20) push_key(c + 0x40, mod | NUI_INPUT_MOD_CTRL);   // Ctrl+A.., Ctrl+\ ] ^ _
    else {
        if (c >= 'A' && c <= 'Z') mod |= NUI_INPUT_MOD_SHIFT;
        push_key(ascii_key(c), mod);
        if (with_text) push_text(&c, 1);
    }
}

// xterm modifier parameter: 1 + (1 shift, 2 alt, 4 ctrl).
static uint32_t xterm_mod(int p) {
    uint32_t m = 0;
    if (p < 2) return 0;
    p -= 1;
    if (p & 1) m |= NUI_INPUT_MOD_SHIFT;
    if (p & 2) m |= NUI_INPUT_MOD_ALT;
    if (p & 4) m |= NUI_INPUT_MOD_CTRL;
    return m;
}

// CSI n ~ keys.
static int tilde_key(int n) {
    switch (n) {
        case 1: case 7: return NUI_INPUT_KEY_HOME;
        case 2: return NUI_INPUT_KEY_INSERT;
        case 3: return NUI_INPUT_KEY_DELETE;
        case 4: case 8: return NUI_INPUT_KEY_END;
        case 5: return NUI_INPUT_KEY_PAGEUP;
        case 6: return NUI_INPUT_KEY_PAGEDOWN;
    }
    if (n >= 11 && n <= 15) return NUI_INPUT_KEY_F1 + (n - 11);       // F1..F5
    if (n >= 17 && n <= 21) return NUI_INPUT_KEY_F1 + 5 + (n - 17);   // F6..F10
    if (n == 23 || n == 24) return NUI_INPUT_KEY_F1 + 10 + (n - 23);  // F11, F12
    return 0;
}

// CSI / SS3 keys ending in a letter.
static int letter_key(unsigned char c) {
    switch (c) {
        case 'A': return NUI_INPUT_KEY_UP;
        case 'B': return NUI_INPUT_KEY_DOWN;
        case 'C': return NUI_INPUT_KEY_RIGHT;
        case 'D': return NUI_INPUT_KEY_LEFT;
        case 'H': return NUI_INPUT_KEY_HOME;
        case 'F': return NUI_INPUT_KEY_END;
        case 'P': return NUI_INPUT_KEY_F1;
        case 'Q': return NUI_INPUT_KEY_F1 + 1;
        case 'R': return NUI_INPUT_KEY_F1 + 2;
        case 'S': return NUI_INPUT_KEY_F1 + 3;
        case 'M': return NUI_INPUT_KEY_ENTER;   // SS3 M: keypad Enter
    }
    return 0;
}

// Mouse report: b = button code (xterm encoding, without the X10 +32),
// x, y 1-based, release = the SGR 'm' final.
static void mouse_report(int b, int x, int y, int release) {
    uint32_t mod = 0;
    if (b & 4) mod |= NUI_INPUT_MOD_SHIFT;
    if (b & 8) mod |= NUI_INPUT_MOD_ALT;
    if (b & 16) mod |= NUI_INPUT_MOD_CTRL;
    int base = b & 3;
    x -= 1;
    y -= 1;
    if (b & 64) {           // wheel: 64 up, 65 down, 66 left, 67 right
        if (release) return;
        if (base == 0) push_wheel(0.0f, 1.0f, x, y);
        else if (base == 1) push_wheel(0.0f, -1.0f, x, y);
        else if (base == 2) push_wheel(-1.0f, 0.0f, x, y);
        else push_wheel(1.0f, 0.0f, x, y);
        return;
    }
    int button = base == 0 ? 1 : base == 1 ? 2 : base == 2 ? 3 : 0;
    if (b & 32) {           // motion (with or without a button held)
        push_mouse(NUI_INPUT_EVENT_MOUSE_MOVE, 0, x, y, mod);
        return;
    }
    if (release || button == 0) push_mouse(NUI_INPUT_EVENT_MOUSE_UP, button ? button : 1, x, y, mod);
    else push_mouse(NUI_INPUT_EVENT_MOUSE_DOWN, button, x, y, mod);
}

// Parses an escape sequence at s (s[0] == ESC). Returns the bytes used, or
// 0 when incomplete (and not flushing).
static int parse_escape(const unsigned char* s, int n, int flush) {
    if (n < 2) {
        if (!flush) return 0;
        push_key(NUI_INPUT_KEY_ESCAPE, 0);
        return 1;
    }
    unsigned char c1 = s[1];
    if (c1 == '[') {
        int j = 2;
        while (j < n && j < CSI_MAX && s[j] >= 0x20 && s[j] <= 0x3F) j++;
        if (j >= n) {
            if (!flush && j < CSI_MAX) return 0;
            push_key(NUI_INPUT_KEY_ESCAPE, 0);     // cut short: the rest is typed text
            return 1;
        }
        unsigned char fin = s[j];
        if (fin < 0x40 || fin > 0x7E) {     // malformed
            push_key(NUI_INPUT_KEY_ESCAPE, 0);
            return 1;
        }
        // X10 mouse: ESC [ M b x y (three raw bytes, each + 32).
        if (fin == 'M' && j == 2) {
            if (n < 6) {
                if (!flush) return 0;
                return n;
            }
            mouse_report(s[3] - 32, s[4] - 32, s[5] - 32, (s[3] & 3) == 3);
            return 6;
        }
        // Numeric parameters.
        int p[4] = { 0, 0, 0, 0 }, np = 0, priv = 0;
        int k = 2;
        if (k < j && (s[k] == '<' || s[k] == '?' || s[k] == '>' || s[k] == '=')) priv = s[k++];
        if (k < j) np = 1;
        for (; k < j; k++) {
            if (s[k] >= '0' && s[k] <= '9') { if (np <= 4) p[np - 1] = p[np - 1] * 10 + (s[k] - '0'); }
            else if (s[k] == ';') np++;
        }
        if (priv == '<' && (fin == 'M' || fin == 'm') && np >= 3) {
            mouse_report(p[0], p[1], p[2], fin == 'm');           // SGR (1006)
        } else if (!priv && fin == 'M' && np == 3) {
            mouse_report(p[0] - 32, p[1], p[2], ((p[0] - 32) & 3) == 3); // urxvt (1015)
        } else if (!priv && fin == '~') {
            int key = tilde_key(p[0]);
            if (key) push_key(key, xterm_mod(np >= 2 ? p[1] : 0));
        } else if (!priv && fin == 'Z') {
            push_key(NUI_INPUT_KEY_TAB, NUI_INPUT_MOD_SHIFT);                   // back-tab
        } else if (!priv) {
            int key = letter_key(fin);
            if (key && fin != 'M') push_key(key, xterm_mod(np >= 2 ? p[1] : 0));
        }
        return j + 1;       // focus reports, unknown sequences: ignored
    }
    if (c1 == 'O') {
        if (n < 3) {
            if (!flush) return 0;
            push_byte_key('O', NUI_INPUT_MOD_ALT, 0);
            return 2;
        }
        int key = letter_key(s[2]);
        if (key) push_key(key, 0);
        return 3;
    }
    if (c1 == 0x1B) {       // ESC ESC: the first one is the Escape key
        push_key(NUI_INPUT_KEY_ESCAPE, 0);
        return 1;
    }
    if (c1 < 0x80) {        // Alt + key
        push_byte_key(c1, NUI_INPUT_MOD_ALT, 0);
        return 2;
    }
    // ESC followed by a UTF-8 multibyte lead is Alt + that character (e.g.
    // ESC C3 B1 = Alt+n-with-tilde). Decode the whole sequence and emit it as
    // the character, instead of a bare Escape (which cancels dialogs / closes
    // apps) followed by the bytes as stray text (P2T-11).
    int need = (c1 & 0xE0) == 0xC0 ? 2 : (c1 & 0xF0) == 0xE0 ? 3 : (c1 & 0xF8) == 0xF0 ? 4 : 0;
    if (need >= 2) {
        if (1 + need > n) {                 // the rest has not arrived yet
            if (!flush) return 0;
            push_key(NUI_INPUT_KEY_ESCAPE, 0);   // truncated on flush: fall back
            return 1;
        }
        int ok = 1;
        for (int k = 1; k < need; k++)
            if ((s[1 + k] & 0xC0) != 0x80) ok = 0;
        if (ok) {
            push_text(s + 1, need);
            return 1 + need;
        }
    }
    push_key(NUI_INPUT_KEY_ESCAPE, 0); // ESC then a stray/invalid non-ASCII byte
    return 1;
}

int nui_input_parse_ansi(const char* data, int len, int flush) {
    const unsigned char* s = (const unsigned char*)data;
    int i = 0;
    if (!s || len <= 0) return 0;
    while (i < len) {
        unsigned char c = s[i];
        if (c == 0x1B) {
            int used = parse_escape(s + i, len - i, flush);
            if (used == 0) break;
            i += used;
            continue;
        }
        if (c < 0x80) {
            push_byte_key(c, 0, 1);
            // CR LF is one Enter.
            i += (c == '\r' && i + 1 < len && s[i + 1] == '\n') ? 2 : 1;
            continue;
        }
        int need = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (need == 0) { i++; continue; }           // stray continuation byte
        if (i + need > len) {
            if (!flush) break;                      // wait for the rest
            i++;                                    // flushing: this lead can't
            continue;                               // complete; drop only it so
                                                    // later bytes (F1 'o' 'k' ->
                                                    // o, k) are not lost (P2T-10)
        }
        int ok = 1;
        for (int k = 1; k < need; k++)
            if ((s[i + k] & 0xC0) != 0x80) ok = 0;
        if (!ok) { i++; continue; }
        // The byte shape is valid; reject ill-formed values — overlong forms
        // (C0 8D), surrogates (ED A0 80) and code points above U+10FFFF — and
        // drop just the lead byte, so an invalid sequence does not swallow the
        // following valid bytes as one bogus character (P2T-10).
        uint32_t cp = (uint32_t)(s[i] & (0x7F >> need));
        for (int k = 1; k < need; k++) cp = (cp << 6) | (s[i + k] & 0x3F);
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ||
            (need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) || (need == 4 && cp < 0x10000)) {
            i++;
            continue;
        }
        push_text(s + i, need);
        i += need;
    }
    return i;
}
