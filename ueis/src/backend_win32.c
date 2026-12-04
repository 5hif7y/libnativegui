#include "../include/ueis.h"

#ifdef _WIN32
#include <windows.h>
#include <stdio.h>

static uint64_t get_time_ms() {
    return GetTickCount64();
}

static HHOOK g_hook = NULL;
static UE_Subsystem g_subsys = UE_SUBSYS_GUI;
static HANDLE hConsoleInput = INVALID_HANDLE_VALUE;

static LRESULT CALLBACK CallWndProcHook(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        CWPSTRUCT* cwp = (CWPSTRUCT*)lParam;
        if (cwp->message == WM_CLOSE) {
            NG_Event e;
            memset(&e, 0, sizeof(e));
            e.timestamp = get_time_ms();
            e.window_id = (uint32_t)(uintptr_t)cwp->hwnd;
            e.type = NG_EVENT_QUIT;
            ue_push_event(&e);
        } else if (cwp->message == WM_SIZE) {
            NG_Event e;
            memset(&e, 0, sizeof(e));
            e.timestamp = get_time_ms();
            e.window_id = (uint32_t)(uintptr_t)cwp->hwnd;
            e.type = NG_EVENT_WINDOW_RESIZED;
            e.data.window.w = (int16_t)(cwp->lParam & 0xFFFF);
            e.data.window.h = (int16_t)((cwp->lParam >> 16) & 0xFFFF);
            ue_push_event(&e);
        }
    }
    return CallNextHookEx(g_hook, nCode, wParam, lParam);
}

static BOOL WINAPI console_ctrl_handler(DWORD dwCtrlType) {
    if (dwCtrlType == CTRL_C_EVENT || dwCtrlType == CTRL_BREAK_EVENT || dwCtrlType == CTRL_CLOSE_EVENT) {
        NG_Event e;
        memset(&e, 0, sizeof(e));
        e.timestamp = get_time_ms();
        e.type = NG_EVENT_QUIT;
        ue_push_event(&e);
        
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

void ue_backend_init(UE_Subsystem subsys) {
    g_subsys = subsys;
    if (subsys == UE_SUBSYS_GUI) {
        if (!g_hook) {
            g_hook = SetWindowsHookEx(WH_CALLWNDPROC, CallWndProcHook, NULL, GetCurrentThreadId());
        }
    } else if (subsys == UE_SUBSYS_TUI) {
        hConsoleInput = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode;
        if (GetConsoleMode(hConsoleInput, &mode)) {
            SetConsoleMode(hConsoleInput, mode | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS);
        }
        
        SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
        
        // Push initial resize event so apps know the real starting terminal size
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (GetConsoleScreenBufferInfo(hOut, &csbi)) {
            NG_Event e;
            memset(&e, 0, sizeof(e));
            e.type = NG_EVENT_WINDOW_RESIZED;
            e.timestamp = get_time_ms();
            e.data.window.w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            e.data.window.h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
            ue_push_event(&e);
        }
    }
}

void ue_backend_quit(void) {
    if (g_subsys == UE_SUBSYS_GUI && g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = NULL;
    }
}

static void translate_msg(const MSG* msg) {
    NG_Event e;
    memset(&e, 0, sizeof(NG_Event));
    e.timestamp = get_time_ms();
    e.window_id = (uint32_t)(uintptr_t)msg->hwnd;

    switch (msg->message) {
        case WM_QUIT:
            e.type = NG_EVENT_QUIT;
            ue_push_event(&e);
            break;
        case WM_MOUSEMOVE:
            e.type = NG_EVENT_MOUSE_MOVE;
            e.data.mouse_move.x = (int16_t)(msg->lParam & 0xFFFF);
            e.data.mouse_move.y = (int16_t)((msg->lParam >> 16) & 0xFFFF);
            ue_push_event(&e);
            break;
        case WM_LBUTTONDOWN:
            e.type = NG_EVENT_MOUSE_DOWN;
            e.data.mouse_btn.button = 1;
            e.data.mouse_btn.x = (int16_t)(msg->lParam & 0xFFFF);
            e.data.mouse_btn.y = (int16_t)((msg->lParam >> 16) & 0xFFFF);
            ue_push_event(&e);
            break;
        case WM_LBUTTONUP:
            e.type = NG_EVENT_MOUSE_UP;
            e.data.mouse_btn.button = 1;
            e.data.mouse_btn.x = (int16_t)(msg->lParam & 0xFFFF);
            e.data.mouse_btn.y = (int16_t)((msg->lParam >> 16) & 0xFFFF);
            ue_push_event(&e);
            break;
        case WM_KEYDOWN:
            e.type = NG_EVENT_KEY_DOWN;
            e.data.key.keycode = (uint16_t)msg->wParam;
            ue_push_event(&e);
            break;
        case WM_KEYUP:
            e.type = NG_EVENT_KEY_UP;
            e.data.key.keycode = (uint16_t)msg->wParam;
            ue_push_event(&e);
            break;
        case WM_CHAR:
            e.type = NG_EVENT_TEXT_INPUT;
            // Simple wchar_t to utf8 mock
            e.data.text[0] = (char)msg->wParam; 
            e.data.text[1] = '\0';
            ue_push_event(&e);
            break;
    }
}

void ue_pump_events(void) {
    if (g_subsys == UE_SUBSYS_GUI) {
        MSG msg;
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                NG_Event e;
                memset(&e, 0, sizeof(e));
                e.type = NG_EVENT_QUIT;
                e.timestamp = get_time_ms();
                ue_push_event(&e);
            }
            TranslateMessage(&msg);
            DispatchMessage(&msg); 
            translate_msg(&msg);  
        }
    } else if (g_subsys == UE_SUBSYS_TUI) {
        DWORD events_avail = 0;
        GetNumberOfConsoleInputEvents(hConsoleInput, &events_avail);
        if (events_avail > 0) {
            INPUT_RECORD ir[32];
            DWORD read_count = 0;
            ReadConsoleInputW(hConsoleInput, ir, 32, &read_count);
            for (DWORD i = 0; i < read_count; i++) {
                NG_Event e;
                memset(&e, 0, sizeof(e));
                e.timestamp = get_time_ms();
                
                if (ir[i].EventType == KEY_EVENT) {
                    KEY_EVENT_RECORD* k = &ir[i].Event.KeyEvent;
                    e.type = k->bKeyDown ? NG_EVENT_KEY_DOWN : NG_EVENT_KEY_UP;
                    e.data.key.keycode = k->wVirtualKeyCode;
                    
                    if (k->bKeyDown && k->uChar.UnicodeChar > 0) {
                        ue_push_event(&e); 
                        
                        NG_Event te;
                        memset(&te, 0, sizeof(te));
                        te.timestamp = e.timestamp;
                        te.type = NG_EVENT_TEXT_INPUT;
                        WideCharToMultiByte(CP_UTF8, 0, &k->uChar.UnicodeChar, 1, te.data.text, sizeof(te.data.text), NULL, NULL);
                        ue_push_event(&te);
                        continue;
                    }
                    ue_push_event(&e);
                }
                else if (ir[i].EventType == MOUSE_EVENT) {
                    MOUSE_EVENT_RECORD* m = &ir[i].Event.MouseEvent;
                    e.type = NG_EVENT_MOUSE_MOVE;
                    e.data.mouse_move.x = m->dwMousePosition.X;
                    e.data.mouse_move.y = m->dwMousePosition.Y;
                    ue_push_event(&e);
                    
                    if (m->dwEventFlags == 0 || m->dwEventFlags == DOUBLE_CLICK) {
                        if (m->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) {
                            NG_Event be;
                            memset(&be, 0, sizeof(be));
                            be.timestamp = e.timestamp;
                            be.type = NG_EVENT_MOUSE_DOWN;
                            be.data.mouse_btn.x = m->dwMousePosition.X;
                            be.data.mouse_btn.y = m->dwMousePosition.Y;
                            be.data.mouse_btn.button = 1;
                            ue_push_event(&be);
                        } else if (!(m->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                            // In console, event flags=0 but button state 0 means release
                            // But console is tricky with mouse releases.
                            NG_Event be;
                            memset(&be, 0, sizeof(be));
                            be.timestamp = e.timestamp;
                            be.type = NG_EVENT_MOUSE_UP;
                            be.data.mouse_btn.x = m->dwMousePosition.X;
                            be.data.mouse_btn.y = m->dwMousePosition.Y;
                            be.data.mouse_btn.button = 1;
                            ue_push_event(&be);
                        }
                    }
                }
                else if (ir[i].EventType == WINDOW_BUFFER_SIZE_EVENT) {
                    WINDOW_BUFFER_SIZE_RECORD* w = &ir[i].Event.WindowBufferSizeEvent;
                    e.type = NG_EVENT_WINDOW_RESIZED;
                    e.data.window.w = w->dwSize.X;
                    e.data.window.h = w->dwSize.Y;
                    ue_push_event(&e);
                }
            }
        }
    }
}

void ue_wait_for_events(void) {
    if (g_subsys == UE_SUBSYS_GUI) {
        WaitMessage();
    } else if (g_subsys == UE_SUBSYS_TUI) {
        if (WaitForSingleObject(hConsoleInput, INFINITE) == WAIT_FAILED) {
            Sleep(50); // Prevent 100% CPU busy loop if stdin is redirected/piped
        }
    }
}

#endif // _WIN32
