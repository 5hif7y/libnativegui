#include "../include/nui_input.h"

#ifdef _WIN32
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef MOUSE_HWHEELED
#define MOUSE_HWHEELED 0x0008
#endif

static uint64_t get_time_ms(void) {
    return GetTickCount64();
}

uint64_t nui_input_get_ticks(void) {
    return get_time_ms();
}

static HHOOK g_hook = NULL;
static NuiInputSubsystem g_subsys = NUI_INPUT_SUBSYS_GUI;
static HANDLE hConsoleInput = INVALID_HANDLE_VALUE;
static DWORD g_orig_console_mode = 0;
static int g_have_console = 0;          // GetConsoleMode worked on stdin
static int g_mouse_wanted = 1;          // nui_input_set_mouse

// Console input mode for TUI mode: window (resize) events, mouse events
// unless the mouse is turned off, and Quick Edit off. With Quick Edit on,
// conpty (Windows Terminal, native-terminal) stopped passing the program's
// output on after a frame or two, and a legacy console window pauses the
// program while the user selects text; terminals that host conpty do their
// own selection anyway. ENABLE_EXTENDED_FLAGS makes the Quick Edit bit count.
static DWORD tui_console_mode(DWORD orig) {
    DWORD mode = (orig | ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS) & ~(DWORD)ENABLE_QUICK_EDIT_MODE;
    if (g_mouse_wanted) mode |= ENABLE_MOUSE_INPUT;
    else mode &= ~(DWORD)ENABLE_MOUSE_INPUT;
    return mode;
}
static volatile LONG g_quit_requested = 0;
static DWORD g_mouse_buttons = 0;       // console button state of the last record
static WCHAR g_high_surrogate = 0;      // first half of a UTF-16 pair (WM_CHAR / console)

static LRESULT CALLBACK CallWndProcHook(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        CWPSTRUCT* cwp = (CWPSTRUCT*)lParam;
        if (cwp->message == WM_CLOSE) {
            NuiInputEvent e;
            memset(&e, 0, sizeof(e));
            e.timestamp = get_time_ms();
            e.window_id = (uint32_t)(uintptr_t)cwp->hwnd;
            e.type = NUI_INPUT_EVENT_QUIT;
            nui_input_push_event(&e);
        } else if (cwp->message == WM_SIZE) {
            NuiInputEvent e;
            memset(&e, 0, sizeof(e));
            e.timestamp = get_time_ms();
            e.window_id = (uint32_t)(uintptr_t)cwp->hwnd;
            e.type = NUI_INPUT_EVENT_WINDOW_RESIZED;
            e.data.window.w = (int16_t)(cwp->lParam & 0xFFFF);
            e.data.window.h = (int16_t)((cwp->lParam >> 16) & 0xFFFF);
            nui_input_push_event(&e);
        }
    }
    return CallNextHookEx(g_hook, nCode, wParam, lParam);
}

// Runs on a thread of its own: only raises a flag (the queue is not
// thread-safe) and wakes the wait; nui_input_pump_events pushes the QUIT.
static BOOL WINAPI console_ctrl_handler(DWORD dwCtrlType) {
    if (dwCtrlType == CTRL_C_EVENT || dwCtrlType == CTRL_BREAK_EVENT || dwCtrlType == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&g_quit_requested, 1);

        if (hConsoleInput != INVALID_HANDLE_VALUE) {
            INPUT_RECORD ir[1];
            memset(ir, 0, sizeof(ir));
            ir[0].EventType = KEY_EVENT;
            ir[0].Event.KeyEvent.bKeyDown = FALSE; // Just a dummy event to wake up the wait
            DWORD written = 0;
            WriteConsoleInput(hConsoleInput, ir, 1, &written);
        }

        return TRUE; // Tell OS we handled it
    }
    return FALSE;
}

// Visible console size (the window, not the scroll-back buffer).
static int console_size(int* w, int* h) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleScreenBufferInfo(hOut, &csbi)) return 0;
    *w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    *h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    return 1;
}

void nui__input_backend_init(NuiInputSubsystem subsys) {
    g_subsys = subsys;
    if (subsys == NUI_INPUT_SUBSYS_GUI) {
        if (!g_hook) {
            g_hook = SetWindowsHookEx(WH_CALLWNDPROC, CallWndProcHook, NULL, GetCurrentThreadId());
        }
    } else if (subsys == NUI_INPUT_SUBSYS_TUI) {
        hConsoleInput = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode;
        g_have_console = GetConsoleMode(hConsoleInput, &mode) ? 1 : 0;
        if (g_have_console) {
            g_orig_console_mode = mode;
            SetConsoleMode(hConsoleInput, tui_console_mode(mode));
        }
        g_quit_requested = 0;
        g_mouse_buttons = 0;

        SetConsoleCtrlHandler(console_ctrl_handler, TRUE);

        // Push initial resize event so apps know the real starting terminal size
        int w, h;
        if (console_size(&w, &h)) {
            NuiInputEvent e;
            memset(&e, 0, sizeof(e));
            e.type = NUI_INPUT_EVENT_WINDOW_RESIZED;
            e.timestamp = get_time_ms();
            e.data.window.w = (int16_t)w;
            e.data.window.h = (int16_t)h;
            nui_input_push_event(&e);
        }
    }
}

void nui_input_set_mouse(int enable) {
    g_mouse_wanted = enable ? 1 : 0;
    if (g_subsys == NUI_INPUT_SUBSYS_TUI && g_have_console)
        SetConsoleMode(hConsoleInput, tui_console_mode(g_orig_console_mode));
}

void nui__input_backend_quit(void) {
    if (g_subsys == NUI_INPUT_SUBSYS_GUI && g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = NULL;
    } else if (g_subsys == NUI_INPUT_SUBSYS_TUI) {
        SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
        if (g_have_console) SetConsoleMode(hConsoleInput, g_orig_console_mode);
        g_have_console = 0;
    }
}

intptr_t nui_input_get_wait_handle(void) {
    // A redirected stdin (pipe, file) is not a waitable console handle.
    if (g_subsys == NUI_INPUT_SUBSYS_TUI && g_have_console) return (intptr_t)hConsoleInput;
    return -1;
}

static uint32_t gui_mods(void) {
    uint32_t m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= NUI_INPUT_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= NUI_INPUT_MOD_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) m |= NUI_INPUT_MOD_ALT;
    return m;
}

static uint32_t console_mods(DWORD state) {
    uint32_t m = 0;
    if (state & SHIFT_PRESSED) m |= NUI_INPUT_MOD_SHIFT;
    if (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) m |= NUI_INPUT_MOD_CTRL;
    if (state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) m |= NUI_INPUT_MOD_ALT;
    return m;
}

// Pushes a TEXT_INPUT for one UTF-16 unit, pairing surrogates; control
// characters (Enter, Tab, Ctrl+letter...) are keys, not text.
static void push_utf16_text(WCHAR c, uint64_t timestamp, uint32_t window_id) {
    WCHAR buf[2];
    int n = 0;
    if (c >= 0xD800 && c <= 0xDBFF) { g_high_surrogate = c; return; }
    if (c >= 0xDC00 && c <= 0xDFFF) {
        if (!g_high_surrogate) return;
        buf[n++] = g_high_surrogate;
    }
    g_high_surrogate = 0;
    if (c < 0x20 || c == 0x7F) return;
    buf[n++] = c;
    NuiInputEvent te;
    memset(&te, 0, sizeof(te));
    te.timestamp = timestamp;
    te.window_id = window_id;
    te.type = NUI_INPUT_EVENT_TEXT_INPUT;
    WideCharToMultiByte(CP_UTF8, 0, buf, n, te.data.text, (int)sizeof(te.data.text) - 1, NULL, NULL);
    nui_input_push_event(&te);
}

static void push_button(NuiInputEventType type, int button, int x, int y, int clicks, uint32_t mod, uint64_t timestamp, uint32_t window_id) {
    NuiInputEvent be;
    memset(&be, 0, sizeof(be));
    be.timestamp = timestamp;
    be.window_id = window_id;
    be.type = type;
    be.data.mouse_btn.x = (int16_t)x;
    be.data.mouse_btn.y = (int16_t)y;
    be.data.mouse_btn.button = (uint8_t)button;
    be.data.mouse_btn.clicks = (uint8_t)clicks;
    be.data.mouse_btn.mod = (uint8_t)mod;
    nui_input_push_event(&be);
}

static void translate_msg(const MSG* msg) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(NuiInputEvent));
    e.timestamp = get_time_ms();
    e.window_id = (uint32_t)(uintptr_t)msg->hwnd;
    int x = (int16_t)(msg->lParam & 0xFFFF);
    int y = (int16_t)((msg->lParam >> 16) & 0xFFFF);

    switch (msg->message) {
        case WM_QUIT:
            e.type = NUI_INPUT_EVENT_QUIT;
            nui_input_push_event(&e);
            break;
        case WM_MOUSEMOVE:
            e.type = NUI_INPUT_EVENT_MOUSE_MOVE;
            e.data.mouse_move.x = (int16_t)x;
            e.data.mouse_move.y = (int16_t)y;
            nui_input_push_event(&e);
            break;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK:
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: {
            int button = (msg->message <= WM_LBUTTONDBLCLK) ? 1 : (msg->message >= WM_MBUTTONDOWN) ? 2 : 3;
            int dbl = msg->message == WM_LBUTTONDBLCLK || msg->message == WM_MBUTTONDBLCLK || msg->message == WM_RBUTTONDBLCLK;
            push_button(NUI_INPUT_EVENT_MOUSE_DOWN, button, x, y, dbl ? 2 : 1, gui_mods(), e.timestamp, e.window_id);
            break;
        }
        case WM_LBUTTONUP:
        case WM_MBUTTONUP:
        case WM_RBUTTONUP: {
            int button = msg->message == WM_LBUTTONUP ? 1 : msg->message == WM_MBUTTONUP ? 2 : 3;
            push_button(NUI_INPUT_EVENT_MOUSE_UP, button, x, y, 1, gui_mods(), e.timestamp, e.window_id);
            break;
        }
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            POINT pt;
            pt.x = x; // screen coordinates
            pt.y = y;
            ScreenToClient(msg->hwnd, &pt);
            float notches = (float)(short)HIWORD(msg->wParam) / (float)WHEEL_DELTA;
            e.type = NUI_INPUT_EVENT_MOUSE_WHEEL;
            if (msg->message == WM_MOUSEWHEEL) e.data.wheel.dy = notches;
            else e.data.wheel.dx = notches;
            e.data.wheel.x = (int16_t)pt.x;
            e.data.wheel.y = (int16_t)pt.y;
            nui_input_push_event(&e);
            break;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            e.type = NUI_INPUT_EVENT_KEY_DOWN;
            e.data.key.keycode = (uint16_t)msg->wParam;
            e.data.key.scancode = (uint16_t)((msg->lParam >> 16) & 0xFF);
            e.data.key.mod = gui_mods();
            nui_input_push_event(&e);
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            e.type = NUI_INPUT_EVENT_KEY_UP;
            e.data.key.keycode = (uint16_t)msg->wParam;
            e.data.key.scancode = (uint16_t)((msg->lParam >> 16) & 0xFF);
            e.data.key.mod = gui_mods();
            nui_input_push_event(&e);
            break;
        case WM_CHAR:
            push_utf16_text((WCHAR)msg->wParam, e.timestamp, e.window_id);
            break;
    }
}

static void translate_console_mouse(const MOUSE_EVENT_RECORD* m, uint64_t timestamp) {
    int x = m->dwMousePosition.X, y = m->dwMousePosition.Y;
    uint32_t mod = console_mods(m->dwControlKeyState);
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.timestamp = timestamp;

    if (m->dwEventFlags & (MOUSE_WHEELED | MOUSE_HWHEELED)) {
        float notches = (float)(short)HIWORD(m->dwButtonState) / (float)WHEEL_DELTA;
        e.type = NUI_INPUT_EVENT_MOUSE_WHEEL;
        if (m->dwEventFlags & MOUSE_WHEELED) e.data.wheel.dy = notches;
        else e.data.wheel.dx = notches;
        e.data.wheel.x = (int16_t)x;
        e.data.wheel.y = (int16_t)y;
        nui_input_push_event(&e);
        return;
    }
    if (m->dwEventFlags & MOUSE_MOVED) {
        e.type = NUI_INPUT_EVENT_MOUSE_MOVE;
        e.data.mouse_move.x = (int16_t)x;
        e.data.mouse_move.y = (int16_t)y;
        nui_input_push_event(&e);
    }
    // One DOWN / UP per button whose state changed: console records carry
    // the state of every button, not which one was pressed.
    static const struct { DWORD bit; int button; } map[3] = {
        { FROM_LEFT_1ST_BUTTON_PRESSED, 1 },
        { FROM_LEFT_2ND_BUTTON_PRESSED, 2 },
        { RIGHTMOST_BUTTON_PRESSED, 3 },
    };
    DWORD now = m->dwButtonState & (FROM_LEFT_1ST_BUTTON_PRESSED | FROM_LEFT_2ND_BUTTON_PRESSED | RIGHTMOST_BUTTON_PRESSED);
    int dbl = (m->dwEventFlags & DOUBLE_CLICK) != 0;
    for (int i = 0; i < 3; i++) {
        DWORD was = g_mouse_buttons & map[i].bit, is = now & map[i].bit;
        if (is && (!was || dbl))
            push_button(NUI_INPUT_EVENT_MOUSE_DOWN, map[i].button, x, y, dbl ? 2 : 1, mod, timestamp, 0);
        else if (!is && was)
            push_button(NUI_INPUT_EVENT_MOUSE_UP, map[i].button, x, y, 1, mod, timestamp, 0);
    }
    g_mouse_buttons = now;
}

void nui_input_pump_events(void) {
    if (g_subsys == NUI_INPUT_SUBSYS_GUI) {
        MSG msg;
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            translate_msg(&msg); // WM_QUIT included
        }
    } else if (g_subsys == NUI_INPUT_SUBSYS_TUI) {
        if (InterlockedExchange(&g_quit_requested, 0)) {
            NuiInputEvent e;
            memset(&e, 0, sizeof(e));
            e.timestamp = get_time_ms();
            e.type = NUI_INPUT_EVENT_QUIT;
            nui_input_push_event(&e);
        }
        DWORD events_avail = 0;
        while (GetNumberOfConsoleInputEvents(hConsoleInput, &events_avail) && events_avail > 0) {
            INPUT_RECORD ir[32];
            DWORD read_count = 0;
            if (!ReadConsoleInputW(hConsoleInput, ir, 32, &read_count) || read_count == 0) break;
            for (DWORD i = 0; i < read_count; i++) {
                NuiInputEvent e;
                memset(&e, 0, sizeof(e));
                e.timestamp = get_time_ms();

                if (ir[i].EventType == KEY_EVENT) {
                    KEY_EVENT_RECORD* k = &ir[i].Event.KeyEvent;
                    if (k->wVirtualKeyCode == 0 && k->uChar.UnicodeChar == 0) continue; // wake-up record
                    e.type = k->bKeyDown ? NUI_INPUT_EVENT_KEY_DOWN : NUI_INPUT_EVENT_KEY_UP;
                    e.data.key.keycode = k->wVirtualKeyCode;
                    e.data.key.scancode = k->wVirtualScanCode;
                    e.data.key.mod = console_mods(k->dwControlKeyState);
                    // Characters outside the BMP arrive as two records with
                    // a surrogate each and no key: text only.
                    WCHAR c = k->uChar.UnicodeChar;
                    if (!(c >= 0xD800 && c <= 0xDFFF)) nui_input_push_event(&e);
                    if (k->bKeyDown && c > 0) push_utf16_text(c, e.timestamp, 0);
                }
                else if (ir[i].EventType == MOUSE_EVENT) {
                    translate_console_mouse(&ir[i].Event.MouseEvent, e.timestamp);
                }
                else if (ir[i].EventType == WINDOW_BUFFER_SIZE_EVENT) {
                    WINDOW_BUFFER_SIZE_RECORD* w = &ir[i].Event.WindowBufferSizeEvent;
                    int cw = w->dwSize.X, ch = w->dwSize.Y;
                    console_size(&cw, &ch); // the visible window when known
                    e.type = NUI_INPUT_EVENT_WINDOW_RESIZED;
                    e.data.window.w = (int16_t)cw;
                    e.data.window.h = (int16_t)ch;
                    nui_input_push_event(&e);
                }
            }
        }
    }
}

void nui_input_wait_for_events_timeout(int timeout_ms) {
    DWORD wait = timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms;
    if (g_subsys == NUI_INPUT_SUBSYS_GUI) {
        MsgWaitForMultipleObjectsEx(0, NULL, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } else if (g_subsys == NUI_INPUT_SUBSYS_TUI) {
        // A redirected stdin is no console: nothing to read, just pace the loop.
        if (!g_have_console || WaitForSingleObject(hConsoleInput, wait) == WAIT_FAILED) {
            // Prevent 100% CPU busy loop if stdin is redirected/piped
            Sleep(timeout_ms >= 0 && timeout_ms < 50 ? (DWORD)timeout_ms : 50);
        }
    }
}

#endif // _WIN32
