// Automated checks for nui_input (input/, formerly libnativeueis) and its bridge to
// nui_evt_set_backend, Win32 and Linux/X11: the NuiInputEvent layout, the event
// queue (order, overflow, timeouts), the terminal input parser, the POSIX
// terminal backend fed through a pipe on stdin (keys, a lone ESC, SIGINT,
// end of input), the Win32 console backend when a console is attached
// (records written with WriteConsoleInput; skipped otherwise) and the
// NuiInputEvent -> NuiEvent bridge in merge and replace mode. Needs no window.
//
// Build: CMake target nui_input_test (input/CMakeLists.txt, with libnativegui), or
//   cc -Iinclude -Iinput/include input/tests/nui_input_test.c build/input/libnui_input_evt_backend.a build/input/libnui_input.a build/libnativegui.a -lX11 -lm -o build/nui_input_test
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#endif
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_input.h"
#include "nui_input_evt.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiInputEvent make(uint32_t type) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    return e;
}

static void drain(void) {
    NuiInputEvent e;
    while (nui_input_poll_event(&e)) {}
}

// Feeds bytes to the parser (flushing) and collects what it pushed.
static int parse(const char* bytes, int len, NuiInputEvent* out, int max) {
    drain();
    int used = nui_input_parse_ansi(bytes, len, 1);
    (void)used;
    int n = 0;
    NuiInputEvent e;
    while (nui_input_poll_event(&e)) if (n < max) out[n++] = e;
    return n;
}
#define PARSE(lit, out) parse(lit, (int)sizeof(lit) - 1, out, 8)

static int is_key(const NuiInputEvent* e, int keycode, uint32_t mod) {
    return e->type == NUI_INPUT_EVENT_KEY_DOWN && e->data.key.keycode == keycode && e->data.key.mod == mod;
}

static int is_text(const NuiInputEvent* e, const char* s) {
    return e->type == NUI_INPUT_EVENT_TEXT_INPUT && strcmp(e->data.text, s) == 0;
}

static void test_layout(void) {
    CHECK(sizeof(NuiInputEvent) == 32, "NuiInputEvent is %d bytes", (int)sizeof(NuiInputEvent));
    CHECK(offsetof(NuiInputEvent, timestamp) == 8 && offsetof(NuiInputEvent, data) == 16, "NuiInputEvent offsets");
    NuiInputEvent e;
    CHECK((char*)&e.data.wheel.dy - (char*)&e.data == 4 && (char*)&e.data.wheel.x - (char*)&e.data == 8, "wheel: dx/dy where they were, x/y after");
    CHECK((char*)&e.data.mouse_btn.button - (char*)&e.data == 4 && (char*)&e.data.mouse_btn.mod - (char*)&e.data == 6, "mouse_btn: mod after clicks");
    CHECK(NUI_INPUT_MOD_SHIFT == NUI_EVT_MOD_SHIFT && NUI_INPUT_MOD_CTRL == NUI_EVT_MOD_CTRL && NUI_INPUT_MOD_ALT == NUI_EVT_MOD_ALT, "NUI_INPUT_MOD_* == NUI_EVT_MOD_*");
    CHECK(NUI_INPUT_KEY_LEFT == NUI_EVT_KEY_LEFT && NUI_INPUT_KEY_ENTER == NUI_EVT_KEY_ENTER && NUI_INPUT_KEY_DELETE == NUI_EVT_KEY_DELETE && NUI_INPUT_KEY_PAGEDOWN == NUI_EVT_KEY_PAGEDOWN, "NUI_INPUT_KEY_* == NUI_EVT_KEY_*");
}

static void test_queue(void) {
    NuiInputEvent e;
    drain();
    for (int i = 0; i < 3; i++) {
        e = make(NUI_INPUT_EVENT_KEY_DOWN);
        e.data.key.keycode = (uint16_t)('A' + i);
        nui_input_push_event(&e);
    }
    int ok = 1;
    for (int i = 0; i < 3; i++)
        if (!nui_input_poll_event(&e) || e.type != NUI_INPUT_EVENT_KEY_DOWN || e.data.key.keycode != 'A' + i) ok = 0;
    CHECK(ok, "queue: FIFO order");
    CHECK(nui_input_poll_event(&e) == 0, "queue: empty");

    // Full queue: 1023 slots (one kept free); newer events are dropped.
    for (int i = 0; i < 1100; i++) {
        e = make(NUI_INPUT_EVENT_MOUSE_MOVE);
        e.data.mouse_move.x = (int16_t)i;
        nui_input_push_event(&e);
    }
    int n = 0, in_order = 1;
    while (nui_input_poll_event(&e)) {
        if (e.data.mouse_move.x != n) in_order = 0;
        n++;
    }
    CHECK(n == 1023 && in_order, "queue: overflow keeps the first 1023 (%d)", n);

    e = make(NUI_INPUT_EVENT_QUIT);
    nui_input_push_event(&e);
    CHECK(nui_input_wait_event(&e) && e.type == NUI_INPUT_EVENT_QUIT, "wait: queued event without blocking");
    e = make(NUI_INPUT_EVENT_WINDOW_RESIZED);
    nui_input_push_event(&e);
    CHECK(nui_input_wait_event_timeout(&e, 1000) && e.type == NUI_INPUT_EVENT_WINDOW_RESIZED, "wait_timeout: queued event");
    uint64_t t0 = nui_input_get_ticks();
    int r = nui_input_wait_event_timeout(&e, 60);
    uint64_t dt = nui_input_get_ticks() - t0;
    CHECK(r == 0 && dt >= 50 && dt < 1000, "wait_timeout: times out (%d, %llu ms)", r, (unsigned long long)dt);
}

static void test_parser(void) {
    NuiInputEvent ev[8];
    int n;

    n = PARSE("a", ev);
    CHECK(n == 2 && is_key(&ev[0], 'A', 0) && is_text(&ev[1], "a"), "'a' -> key A + text");
    n = PARSE("Q", ev);
    CHECK(n == 2 && is_key(&ev[0], 'Q', NUI_INPUT_MOD_SHIFT) && is_text(&ev[1], "Q"), "'Q' -> Shift+Q + text");
    n = PARSE("7", ev);
    CHECK(n == 2 && is_key(&ev[0], '7', 0) && is_text(&ev[1], "7"), "digit");
    n = PARSE("\r\n", ev);
    CHECK(n == 1 && is_key(&ev[0], NUI_INPUT_KEY_ENTER, 0), "CR LF -> one Enter (%d)", n);
    n = PARSE("\t\x7f\x08", ev);
    CHECK(n == 3 && is_key(&ev[0], NUI_INPUT_KEY_TAB, 0) && is_key(&ev[1], NUI_INPUT_KEY_BACKSPACE, 0) && is_key(&ev[2], NUI_INPUT_KEY_BACKSPACE, 0), "Tab, DEL, BS");
    n = PARSE("\x03", ev);
    CHECK(n == 1 && is_key(&ev[0], 'C', NUI_INPUT_MOD_CTRL), "Ctrl+C byte -> Ctrl+C key");
    n = PARSE("\xc3\xb1", ev);
    CHECK(n == 1 && is_text(&ev[0], "\xc3\xb1"), "UTF-8 2 bytes -> text only");
    n = PARSE("\xf0\x9f\x98\x80", ev);
    CHECK(n == 1 && is_text(&ev[0], "\xf0\x9f\x98\x80"), "UTF-8 4 bytes");

    n = PARSE("\x1b[A\x1b[B\x1b[C\x1b[D", ev);
    CHECK(n == 4 && is_key(&ev[0], NUI_INPUT_KEY_UP, 0) && is_key(&ev[1], NUI_INPUT_KEY_DOWN, 0) && is_key(&ev[2], NUI_INPUT_KEY_RIGHT, 0) && is_key(&ev[3], NUI_INPUT_KEY_LEFT, 0), "CSI arrows");
    n = PARSE("\x1b[1;5C", ev);
    CHECK(n == 1 && is_key(&ev[0], NUI_INPUT_KEY_RIGHT, NUI_INPUT_MOD_CTRL), "Ctrl+Right");
    n = PARSE("\x1b[1;4A", ev);
    CHECK(n == 1 && is_key(&ev[0], NUI_INPUT_KEY_UP, NUI_INPUT_MOD_SHIFT | NUI_INPUT_MOD_ALT), "Shift+Alt+Up");
    n = PARSE("\x1bOP\x1bOH", ev);
    CHECK(n == 2 && is_key(&ev[0], NUI_INPUT_KEY_F1, 0) && is_key(&ev[1], NUI_INPUT_KEY_HOME, 0), "SS3 F1, Home");
    n = PARSE("\x1b[3~\x1b[5~\x1b[6~\x1b[2~", ev);
    CHECK(n == 4 && is_key(&ev[0], NUI_INPUT_KEY_DELETE, 0) && is_key(&ev[1], NUI_INPUT_KEY_PAGEUP, 0) && is_key(&ev[2], NUI_INPUT_KEY_PAGEDOWN, 0) && is_key(&ev[3], NUI_INPUT_KEY_INSERT, 0), "CSI ~ editing keys");
    n = PARSE("\x1b[15~\x1b[24;2~", ev);
    CHECK(n == 2 && is_key(&ev[0], NUI_INPUT_KEY_F1 + 4, 0) && is_key(&ev[1], NUI_INPUT_KEY_F1 + 11, NUI_INPUT_MOD_SHIFT), "F5, Shift+F12");
    n = PARSE("\x1b[Z", ev);
    CHECK(n == 1 && is_key(&ev[0], NUI_INPUT_KEY_TAB, NUI_INPUT_MOD_SHIFT), "back-tab");
    n = PARSE("\x1bx", ev);
    CHECK(n == 1 && is_key(&ev[0], 'X', NUI_INPUT_MOD_ALT), "Alt+x: key, no text");
    n = PARSE("\x1b\x1b", ev);
    CHECK(n == 2 && is_key(&ev[0], NUI_INPUT_KEY_ESCAPE, 0) && is_key(&ev[1], NUI_INPUT_KEY_ESCAPE, 0), "ESC ESC");
    n = PARSE("\x1b[I\x1b[O", ev);
    CHECK(n == 0, "focus reports ignored (%d)", n);

    // Mouse.
    n = PARSE("\x1b[<0;10;5M\x1b[<0;10;5m", ev);
    CHECK(n == 2 && ev[0].type == NUI_INPUT_EVENT_MOUSE_DOWN && ev[0].data.mouse_btn.button == 1 && ev[0].data.mouse_btn.x == 9 && ev[0].data.mouse_btn.y == 4
          && ev[1].type == NUI_INPUT_EVENT_MOUSE_UP && ev[1].data.mouse_btn.button == 1, "SGR press / release, 0-based cell");
    n = PARSE("\x1b[<18;1;1M", ev);
    CHECK(n == 1 && ev[0].type == NUI_INPUT_EVENT_MOUSE_DOWN && ev[0].data.mouse_btn.button == 3 && ev[0].data.mouse_btn.mod == NUI_INPUT_MOD_CTRL, "SGR Ctrl+right button");
    n = PARSE("\x1b[<64;3;4M\x1b[<65;3;4M\x1b[<66;3;4M", ev);
    CHECK(n == 3 && ev[0].type == NUI_INPUT_EVENT_MOUSE_WHEEL && ev[0].data.wheel.dy == 1.0f && ev[0].data.wheel.x == 2 && ev[0].data.wheel.y == 3
          && ev[1].data.wheel.dy == -1.0f && ev[2].data.wheel.dx == -1.0f, "SGR wheel up / down / left");
    n = PARSE("\x1b[<35;7;8M", ev);
    CHECK(n == 1 && ev[0].type == NUI_INPUT_EVENT_MOUSE_MOVE && ev[0].data.mouse_move.x == 6 && ev[0].data.mouse_move.y == 7, "SGR motion");
    n = PARSE("\x1b[M\x20\x25\x26", ev);
    CHECK(n == 1 && ev[0].type == NUI_INPUT_EVENT_MOUSE_DOWN && ev[0].data.mouse_btn.x == 4 && ev[0].data.mouse_btn.y == 5, "X10 mouse");

    // Incomplete input is left for the next call.
    drain();
    CHECK(nui_input_parse_ansi("\x1b", 1, 0) == 0, "lone ESC waits");
    CHECK(nui_input_parse_ansi("\x1b[1;5", 5, 0) == 0, "cut CSI waits");
    CHECK(nui_input_parse_ansi("ab\xc3", 3, 0) == 2, "cut UTF-8 waits");
    CHECK(nui_input_parse_ansi("\x1b[1;5D", 6, 0) == 6, "completed CSI");
    NuiInputEvent e;
    int got = 0;
    while (nui_input_poll_event(&e)) if (is_key(&e, NUI_INPUT_KEY_LEFT, NUI_INPUT_MOD_CTRL)) got++;
    CHECK(got == 1, "completed CSI parsed once");
    n = PARSE("\x1b", ev);
    CHECK(n == 1 && is_key(&ev[0], NUI_INPUT_KEY_ESCAPE, 0), "lone ESC flushed -> Escape");
}

// The next event that is not a resize (the TUI backends report the size first).
static int next_event(NuiInputEvent* e, int timeout_ms) {
    while (nui_input_wait_event_timeout(e, timeout_ms))
        if (e->type != NUI_INPUT_EVENT_WINDOW_RESIZED) return 1;
    return 0;
}

#ifndef _WIN32
static void test_posix_tui(void) {
    int fds[2];
    if (pipe(fds) != 0) { CHECK(0, "pipe"); return; }
    int saved = dup(STDIN_FILENO);
    dup2(fds[0], STDIN_FILENO);
    close(fds[0]);

    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    CHECK(nui_input_get_wait_handle() == STDIN_FILENO, "TUI wait handle = stdin");
    NuiInputEvent e;
    if (write(fds[1], "x\x1b[B", 4) != 4) {}
    CHECK(next_event(&e, 1000) && is_key(&e, 'X', 0), "pipe: key");
    CHECK(next_event(&e, 1000) && is_text(&e, "x"), "pipe: text");
    CHECK(next_event(&e, 1000) && is_key(&e, NUI_INPUT_KEY_DOWN, 0), "pipe: Down");

    // A lone ESC comes out after the short escape delay.
    if (write(fds[1], "\x1b", 1) != 1) {}
    uint64_t t0 = nui_input_get_ticks();
    CHECK(next_event(&e, 1000) && is_key(&e, NUI_INPUT_KEY_ESCAPE, 0), "pipe: lone ESC");
    CHECK(nui_input_get_ticks() - t0 < 500, "lone ESC delay");

    // The low-level calls under nui_input_wait_event_timeout: waiting returns
    // when stdin has input (or at the timeout), pumping moves it to the queue.
    drain();
    t0 = nui_input_get_ticks();
    nui_input_wait_for_events_timeout(60);
    uint64_t waited = nui_input_get_ticks() - t0;
    CHECK(waited >= 50 && waited < 1000, "wait_for_events_timeout(60), no input: %llu ms", (unsigned long long)waited);
    if (write(fds[1], "q", 1) != 1) {}
    t0 = nui_input_get_ticks();
    nui_input_wait_for_events_timeout(5000);
    CHECK(nui_input_get_ticks() - t0 < 1000, "wait_for_events_timeout returns when stdin is readable");
    nui_input_wait_for_events();
    CHECK(nui_input_get_ticks() - t0 < 1000, "wait_for_events returns at once with input waiting");
    nui_input_pump_events();
    struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
    CHECK(poll(&pfd, 1, 0) == 0, "pump_events read stdin");
    CHECK(nui_input_poll_event(&e) && is_key(&e, 'Q', 0), "pump_events queued the key");
    CHECK(nui_input_poll_event(&e) && is_text(&e, "q"), "pump_events queued the text");

    // Through libnativegui, merged, woken by stdin (no windows here).
    NuiInputEvtBridge bridge;
    NuiEventBackend b;
    nui_input_evt_backend(&b, &bridge, NULL, NUI_EVT_BACKEND_MERGE);
    CHECK((b.flags & NUI_EVT_BACKEND_WAKE_HANDLE) && b.wake_handle == STDIN_FILENO, "bridge uses stdin as wake handle");
    nui_evt_set_backend(&b);
    NuiEvent ge;
    if (write(fds[1], "\x1b[1;5A", 6) != 6) {}
    int found = 0;
    for (int i = 0; i < 5 && !found; i++)
        if (nui_evt_wait_timeout(&ge, 1000) && ge.type == NUI_EVT_TYPE_KEY_DOWN && ge.key.keycode == NUI_EVT_KEY_UP && ge.key.mod == NUI_EVT_MOD_CTRL) found = 1;
    CHECK(found, "nui_evt_wait_timeout gets Ctrl+Up from the terminal");
    nui_evt_set_backend(NULL);

    // Ctrl+C (SIGINT) is a QUIT event, not the end of the program.
    raise(SIGINT);
    CHECK(next_event(&e, 1000) && e.type == NUI_INPUT_EVENT_QUIT, "SIGINT -> QUIT");

    // End of input: QUIT, and no more wait handle.
    close(fds[1]);
    CHECK(next_event(&e, 1000) && e.type == NUI_INPUT_EVENT_QUIT, "EOF -> QUIT");
    CHECK(nui_input_get_wait_handle() == -1, "no wait handle after EOF");
    t0 = nui_input_get_ticks();
    CHECK(nui_input_wait_event_timeout(&e, 60) == 0 && nui_input_get_ticks() - t0 >= 50, "after EOF: waits, no busy loop");
    nui_input_quit();

    dup2(saved, STDIN_FILENO);
    close(saved);
}
#else
static void test_win32_console(void) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), saved = in, conin = INVALID_HANDLE_VALUE;
    DWORD mode;
    if (!GetConsoleMode(in, &mode) && GetConsoleWindow()) {
        // stdin redirected but the process has a console: use its input.
        conin = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (conin != INVALID_HANDLE_VALUE) {
            in = conin;
            SetStdHandle(STD_INPUT_HANDLE, in);
        }
    }
    if (!GetConsoleMode(in, &mode)) {
        printf("no console: Win32 console backend checks skipped\n");
        return;
    }
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    CHECK(nui_input_get_wait_handle() == (intptr_t)in, "TUI wait handle = console input");
    FlushConsoleInputBuffer(in);
    drain();
    INPUT_RECORD ir[6];
    memset(ir, 0, sizeof(ir));
    ir[0].EventType = KEY_EVENT;
    ir[0].Event.KeyEvent.bKeyDown = TRUE;
    ir[0].Event.KeyEvent.wRepeatCount = 1;
    ir[0].Event.KeyEvent.wVirtualKeyCode = 'A';
    ir[0].Event.KeyEvent.uChar.UnicodeChar = L'a';
    ir[1].EventType = KEY_EVENT;
    ir[1].Event.KeyEvent.bKeyDown = TRUE;
    ir[1].Event.KeyEvent.wRepeatCount = 1;
    ir[1].Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
    ir[1].Event.KeyEvent.uChar.UnicodeChar = L'\r';
    ir[1].Event.KeyEvent.dwControlKeyState = LEFT_CTRL_PRESSED;
    ir[2].EventType = MOUSE_EVENT;
    ir[2].Event.MouseEvent.dwMousePosition.X = 3;
    ir[2].Event.MouseEvent.dwMousePosition.Y = 4;
    ir[2].Event.MouseEvent.dwEventFlags = MOUSE_WHEELED;
    ir[2].Event.MouseEvent.dwButtonState = (DWORD)(WHEEL_DELTA << 16);
    ir[3].EventType = MOUSE_EVENT;
    ir[3].Event.MouseEvent.dwButtonState = RIGHTMOST_BUTTON_PRESSED;
    ir[4].EventType = MOUSE_EVENT;
    ir[4].Event.MouseEvent.dwButtonState = 0;
    DWORD written = 0;
    WriteConsoleInputW(in, ir, 5, &written);
    NuiInputEvent e;
    CHECK(next_event(&e, 1000) && is_key(&e, 'A', 0), "console: key A");
    CHECK(next_event(&e, 1000) && is_text(&e, "a"), "console: text a");
    CHECK(next_event(&e, 1000) && is_key(&e, NUI_INPUT_KEY_ENTER, NUI_INPUT_MOD_CTRL), "console: Ctrl+Enter");
    CHECK(next_event(&e, 1000) && e.type == NUI_INPUT_EVENT_MOUSE_WHEEL && e.data.wheel.dy == 1.0f && e.data.wheel.x == 3 && e.data.wheel.y == 4, "console: wheel up, no text for Enter");
    CHECK(next_event(&e, 1000) && e.type == NUI_INPUT_EVENT_MOUSE_DOWN && e.data.mouse_btn.button == 3, "console: right button down");
    CHECK(next_event(&e, 1000) && e.type == NUI_INPUT_EVENT_MOUSE_UP && e.data.mouse_btn.button == 3, "console: right button up");
    CHECK(nui_input_poll_event(&e) == 0, "console: nothing else");
    nui_input_quit();
    CHECK(GetConsoleMode(in, &written) && written == mode, "console mode restored");
    if (conin != INVALID_HANDLE_VALUE) {
        SetStdHandle(STD_INPUT_HANDLE, saved);
        CloseHandle(conin);
    }
}
#endif

static void test_bridge(void) {
    NuiEvent out[2];
    NuiInputEvent e = make(NUI_INPUT_EVENT_KEY_DOWN);
    e.data.key.keycode = NUI_EVT_KEY_LEFT;
    e.data.key.mod = NUI_INPUT_MOD_SHIFT | NUI_INPUT_MOD_CTRL;
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].type == NUI_EVT_TYPE_KEY_DOWN && out[0].key.keycode == NUI_EVT_KEY_LEFT && out[0].key.mod == (NUI_EVT_MOD_SHIFT | NUI_EVT_MOD_CTRL), "translate key");
    e = make(NUI_INPUT_EVENT_TEXT_INPUT);
    strcpy(e.data.text, "\xc3\xb1");
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].type == NUI_EVT_TYPE_TEXT_INPUT && out[0].text.character == 0xF1, "translate text");
    strcpy(e.data.text, "\xf0\x9f\x98\x80");
    int n = nui_input_evt_translate(&e, out, NULL);
    if (sizeof(wchar_t) == 2)
        CHECK(n == 2 && out[0].text.character == 0xD83D && out[1].text.character == 0xDE00, "emoji -> surrogate pair");
    else
        CHECK(n == 1 && (unsigned)out[0].text.character == 0x1F600, "emoji -> one wchar_t");
    e = make(NUI_INPUT_EVENT_MOUSE_WHEEL);
    e.data.wheel.dy = -1.0f;
    e.data.wheel.x = 7;
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].type == NUI_EVT_TYPE_MOUSE_WHEEL && out[0].wheel.delta == -120 && !out[0].wheel.horizontal && out[0].wheel.x == 7, "translate wheel");
    e.data.wheel.dy = 0.0f;
    e.data.wheel.dx = 2.0f;
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].wheel.delta == 240 && out[0].wheel.horizontal, "translate horizontal wheel");
    e = make(NUI_INPUT_EVENT_MOUSE_DOWN);
    e.data.mouse_btn.button = 3;
    e.data.mouse_btn.x = 11;
    e.data.mouse_btn.clicks = 2;
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN && out[0].mouse_button.button == 3 && out[0].mouse_button.x == 11 && out[0].mouse_button.clicks == 2, "translate button");
    e = make(NUI_INPUT_EVENT_WINDOW_RESIZED);
    e.data.window.w = 120;
    e.data.window.h = 40;
    CHECK(nui_input_evt_translate(&e, out, NULL) == 1 && out[0].type == NUI_EVT_TYPE_WINDOW_RESIZE && out[0].resize.width == 120 && out[0].resize.height == 40, "translate resize");
    e = make(NUI_INPUT_EVENT_NONE);
    CHECK(nui_input_evt_translate(&e, out, NULL) == 0, "NONE has no GW equivalent");

    // As a GW event backend (GUI subsystem: no wake handle).
    drain();
    NuiInputEvtBridge bridge;
    NuiEventBackend b;
    NuiWindow* tag = (NuiWindow*)&bridge; // any pointer: only stored
    nui_input_evt_backend(&b, &bridge, tag, NUI_EVT_BACKEND_MERGE);
    CHECK(b.poll_event && b.wait_event && b.user_data == &bridge && b.flags == NUI_EVT_BACKEND_MERGE, "GUI mode: merge without wake handle");
    nui_evt_set_backend(&b);
    e = make(NUI_INPUT_EVENT_KEY_DOWN);
    e.data.key.keycode = 'K';
    nui_input_push_event(&e);
    e = make(NUI_INPUT_EVENT_TEXT_INPUT);
    strcpy(e.data.text, "\xf0\x9f\x98\x80");
    nui_input_push_event(&e);
    e = make(NUI_INPUT_EVENT_NONE);      // no GW equivalent: skipped
    nui_input_push_event(&e);
    e = make(NUI_INPUT_EVENT_QUIT);
    nui_input_push_event(&e);
    NuiEvent ge;
    CHECK(nui_evt_poll(&ge) && ge.type == NUI_EVT_TYPE_KEY_DOWN && ge.key.keycode == 'K' && ge.window == tag, "nui_evt_poll: key from nui_input, window stamped");
    CHECK(nui_evt_poll(&ge) && ge.type == NUI_EVT_TYPE_TEXT_INPUT, "nui_evt_poll: text");
    if (sizeof(wchar_t) == 2)
        CHECK(nui_evt_poll(&ge) && ge.type == NUI_EVT_TYPE_TEXT_INPUT && ge.text.character == 0xDE00, "nui_evt_poll: second surrogate");
    CHECK(nui_evt_poll(&ge) && ge.type == NUI_EVT_TYPE_QUIT, "nui_evt_poll: quit");
    uint64_t t0 = nui_wsi_get_ticks();
    int r = nui_evt_wait_timeout(&ge, 60);
    CHECK(r == 0 && ge.type == NUI_EVT_TYPE_NONE && nui_wsi_get_ticks() - t0 >= 50, "merge: times out");

    nui_input_evt_backend(&b, &bridge, NULL, NUI_EVT_BACKEND_REPLACE);
    CHECK(b.flags == NUI_EVT_BACKEND_REPLACE, "replace flags");
    nui_evt_set_backend(&b);
    t0 = nui_wsi_get_ticks();
    r = nui_evt_wait_timeout(&ge, 60);
    CHECK(r == 0 && nui_wsi_get_ticks() - t0 >= 50, "replace: wait_event times out");
    e = make(NUI_INPUT_EVENT_MOUSE_MOVE);
    e.data.mouse_move.x = 9;
    nui_input_push_event(&e);
    CHECK(nui_evt_wait(&ge) && ge.type == NUI_EVT_TYPE_MOUSE_MOTION && ge.mouse_motion.x == 9, "replace: nui_evt_wait");
    nui_evt_set_backend(NULL);
}

// GUI mode: the waits sleep on the OS message queue (Win32) or pace the loop
// (POSIX, where windows feed libnativegui, not nui_input).
static void test_gui_waits(void) {
    drain();
    uint64_t t0 = nui_input_get_ticks();
    nui_input_wait_for_events_timeout(40);
    uint64_t waited = nui_input_get_ticks() - t0;
    CHECK(waited >= 30 && waited < 1000, "GUI wait_for_events_timeout(40): %llu ms", (unsigned long long)waited);
    t0 = nui_input_get_ticks();
    nui_input_pump_events();
    CHECK(nui_input_get_ticks() - t0 < 200, "GUI pump_events does not block");
#ifdef _WIN32
    // A posted message wakes the wait at once, and pumping removes it.
    PostThreadMessage(GetCurrentThreadId(), WM_USER + 7, 0, 0);
    t0 = nui_input_get_ticks();
    nui_input_wait_for_events();
    CHECK(nui_input_get_ticks() - t0 < 1000, "GUI wait_for_events wakes on a posted message");
    nui_input_pump_events();
    MSG m;
    CHECK(!PeekMessage(&m, NULL, WM_USER + 7, WM_USER + 7, PM_NOREMOVE), "GUI pump_events dispatched it");
#endif
}

int main(void) {
    test_layout();
    nui_input_init(NUI_INPUT_SUBSYS_GUI);
    test_queue();
    test_gui_waits();
    test_parser();
    test_bridge();
    nui_input_quit();
#ifndef _WIN32
    test_posix_tui();
#else
    test_win32_console();
#endif
    printf("nui_input_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
