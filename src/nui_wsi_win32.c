#ifdef _WIN32

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui_internal.h"

#define EVENT_QUEUE_SIZE 256
static NuiEvent event_queue[EVENT_QUEUE_SIZE];
// Pen data of each queued mouse event (nui_evt_get_pointer); valid only
// where pointer_valid is set.
static NuiEvtPointer pointer_queue[EVENT_QUEUE_SIZE];
static unsigned char pointer_valid[EVENT_QUEUE_SIZE];
static int queue_head = 0;
static int queue_tail = 0;

static void push_event_impl(NuiWindow* win, NuiEvent ev, const NuiEvtPointer* ptr) {
    ev.window = win;
    int next_head = (queue_head + 1) % EVENT_QUEUE_SIZE;
    if (next_head != queue_tail) {
        event_queue[queue_head] = ev;
        pointer_valid[queue_head] = ptr != NULL;
        if (ptr) pointer_queue[queue_head] = *ptr;
        queue_head = next_head;
    }
}
#define push_event(ev) push_event_impl(win, ev, NULL)
#define push_pointer_event(ev, ptr) push_event_impl(win, ev, ptr)

static int pop_event(NuiEvent* ev) {
    if (queue_head == queue_tail) return 0;
    int slot = queue_tail;
    *ev = event_queue[slot];
    queue_tail = (queue_tail + 1) % EVENT_QUEUE_SIZE;
    nui__evt_set_pointer(pointer_valid[slot] ? &pointer_queue[slot] : NULL);
    return 1;
}

static void resize_backbuffer(NuiWindow* win, int new_w, int new_h) {
    if (new_w <= 0 || new_h <= 0) return;
    
    // Select out old bitmap and destroy previous HBITMAP
    if (win->mem_dc && win->old_bitmap) {
        SelectObject((HDC)win->mem_dc, (HGDIOBJ)win->old_bitmap);
    }
    if (win->hbitmap) {
        DeleteObject((HBITMAP)win->hbitmap);
    }
    
    win->width = new_w;
    win->height = new_h;
    
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = new_w;
    bmi.bmiHeader.biHeight = -new_h; // Top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    
    void* bits = NULL;
    HDC screen_dc = GetDC((HWND)win->hwnd);
    win->hbitmap = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC((HWND)win->hwnd, screen_dc);
    
    win->old_bitmap = SelectObject((HDC)win->mem_dc, (HBITMAP)win->hbitmap);
    win->backbuffer = (uint32_t*)bits;
}

// Private window messages (extensions): NUI__WSI_WM_USER_EVENT and NUI__WSI_WM_TRAY
// are in nui_internal.h (shared with nui_wsi_win32_ext.c).
#ifndef WM_DPICHANGED
#define NUI__WSI_WM_DPICHANGED 0x02E0
#else
#define NUI__WSI_WM_DPICHANGED WM_DPICHANGED
#endif
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif
// Pen / tablet (tpcshrd.h, not pulled in by windows.h).
#define NUI__WSI_WM_TABLET_QUERYSYSTEMGESTURESTATUS 0x02CC // WM_TABLET_DEFBASE + 12
#define NUI__WSI_TABLET_GESTURES_OFF (0x00000001   /* TABLET_DISABLE_PRESSANDHOLD */      \
                              | 0x00000008   /* TABLET_DISABLE_PENTAPFEEDBACK */    \
                              | 0x00000010   /* TABLET_DISABLE_PENBARRELFEEDBACK */ \
                              | 0x00010000)  /* TABLET_DISABLE_FLICKS */

/* ---- Pen pressure and tilt (WM_POINTER*, Windows 8 and later) -------------
 * Not EnableMouseInPointer: the mouse keeps sending mouse messages. A pen
 * (or a finger) sends WM_POINTERDOWN / UPDATE / UP first; we keep its
 * GetPointerPenInfo data and let DefWindowProc turn it into the usual mouse
 * messages, which carry the pen signature in GetMessageExtraInfo and pick
 * the data up. The pointer functions are looked up at run time: on Windows
 * 7 there are no WM_POINTER messages and a pen (signature, no sample) is
 * kind PEN without pressure. The structures are declared here so that any
 * _WIN32_WINNT builds this file; they match winuser.h (checked below). */
#define NUI__WSI_WM_POINTERUPDATE 0x0245
#define NUI__WSI_WM_POINTERDOWN   0x0246
#define NUI__WSI_WM_POINTERUP     0x0247
#define NUI__PT_TOUCH 2
#define NUI__PT_PEN   3
#define NUI__PEN_FLAG_INVERTED 0x00000002
#define NUI__PEN_FLAG_ERASER   0x00000004
#define NUI__PEN_MASK_PRESSURE 0x00000001
#define NUI__PEN_MASK_TILT_X   0x00000004
#define NUI__PEN_MASK_TILT_Y   0x00000008
#define NUI__TOUCH_MASK_PRESSURE 0x00000004
// Mouse messages made from pen / touch input: (extra & 0xFFFFFF00) ==
// 0xFF515700; bit 0x80 set for touch.
#define NUI__MI_WP_SIGNATURE   0xFF515700u
#define NUI__MI_SIGNATURE_MASK 0xFFFFFF00u
#define NUI__MI_TOUCH_BIT      0x80u

typedef struct {
    DWORD pointerType;
    UINT32 pointerId;
    UINT32 frameId;
    UINT32 pointerFlags;
    HANDLE sourceDevice;
    HWND hwndTarget;
    POINT ptPixelLocation;
    POINT ptHimetricLocation;
    POINT ptPixelLocationRaw;
    POINT ptHimetricLocationRaw;
    DWORD dwTime;
    UINT32 historyCount;
    INT32 InputData;
    DWORD dwKeyStates;
    UINT64 PerformanceCount;
    int ButtonChangeType;
} NuiWin32PointerInfo;

typedef struct {
    NuiWin32PointerInfo pointerInfo;
    UINT32 penFlags;
    UINT32 penMask;
    UINT32 pressure;
    UINT32 rotation;
    INT32 tiltX;
    INT32 tiltY;
} NuiWin32PointerPenInfo;

typedef struct {
    NuiWin32PointerInfo pointerInfo;
    UINT32 touchFlags;
    UINT32 touchMask;
    RECT rcContact;
    RECT rcContactRaw;
    UINT32 orientation;
    UINT32 pressure;
} NuiWin32PointerTouchInfo;

#if defined(_MSC_VER) && defined(WINVER) && WINVER >= 0x0602
typedef char nui__pointer_info_matches[sizeof(NuiWin32PointerInfo) == sizeof(POINTER_INFO) ? 1 : -1];
typedef char nui__pointer_pen_info_matches[sizeof(NuiWin32PointerPenInfo) == sizeof(POINTER_PEN_INFO) ? 1 : -1];
typedef char nui__pointer_touch_info_matches[sizeof(NuiWin32PointerTouchInfo) == sizeof(POINTER_TOUCH_INFO) ? 1 : -1];
#endif

typedef BOOL (WINAPI *NuiGetPointerTypeFn)(UINT32, DWORD*);
typedef BOOL (WINAPI *NuiGetPointerPenInfoFn)(UINT32, NuiWin32PointerPenInfo*);
typedef BOOL (WINAPI *NuiGetPointerTouchInfoFn)(UINT32, NuiWin32PointerTouchInfo*);

static NuiEvtPointer pen_sample;     // from the last WM_POINTER* of a pen / touch
static int pen_sample_valid = 0;
static int extra_info_override = 0;  // tests: nui__wsi_win32_test_extra_info
static intptr_t extra_info_value = 0;

void nui__wsi_win32_pen_sample(uint32_t pointer_type, uint32_t pen_flags, uint32_t pen_mask,
                               uint32_t pressure, int32_t tilt_x, int32_t tilt_y) {
    NuiEvtPointer p;
    memset(&p, 0, sizeof(p));
    if (pointer_type == NUI__PT_TOUCH) p.kind = NUI_EVT_POINTER_TOUCH;
    else if (pen_flags & (NUI__PEN_FLAG_INVERTED | NUI__PEN_FLAG_ERASER)) p.kind = NUI_EVT_POINTER_ERASER;
    else p.kind = NUI_EVT_POINTER_PEN;
    if (pen_mask & NUI__PEN_MASK_PRESSURE) {
        p.flags |= NUI_EVT_POINTER_HAS_PRESSURE;
        p.pressure = (pressure > 1024 ? 1024 : pressure) / 1024.0f;
    }
    if (pen_mask & (NUI__PEN_MASK_TILT_X | NUI__PEN_MASK_TILT_Y)) {
        p.flags |= NUI_EVT_POINTER_HAS_TILT;
        if (pen_mask & NUI__PEN_MASK_TILT_X) p.tilt_x = (float)(tilt_x < -90 ? -90 : tilt_x > 90 ? 90 : tilt_x);
        if (pen_mask & NUI__PEN_MASK_TILT_Y) p.tilt_y = (float)(tilt_y < -90 ? -90 : tilt_y > 90 ? 90 : tilt_y);
    }
    pen_sample = p;
    pen_sample_valid = 1;
}

void nui__wsi_win32_test_extra_info(int enable, intptr_t value) {
    extra_info_override = enable;
    extra_info_value = value;
}

// WM_POINTER*: keeps the pen / touch data of pointer id for the mouse
// messages DefWindowProc makes from it. Mouse and touchpad pointers are
// left alone.
static void pen_from_pointer(UINT32 id) {
    static int loaded = 0;
    static NuiGetPointerTypeFn get_type;
    static NuiGetPointerPenInfoFn get_pen;
    static NuiGetPointerTouchInfoFn get_touch;
    if (!loaded) {
        loaded = 1;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            get_type = (NuiGetPointerTypeFn)(void*)GetProcAddress(user32, "GetPointerType");
            get_pen = (NuiGetPointerPenInfoFn)(void*)GetProcAddress(user32, "GetPointerPenInfo");
            get_touch = (NuiGetPointerTouchInfoFn)(void*)GetProcAddress(user32, "GetPointerTouchInfo");
        }
    }
    DWORD type = 0;
    if (!get_type || !get_type(id, &type)) return;
    if (type == NUI__PT_PEN && get_pen) {
        NuiWin32PointerPenInfo info;
        memset(&info, 0, sizeof(info));
        if (get_pen(id, &info))
            nui__wsi_win32_pen_sample(NUI__PT_PEN, info.penFlags, info.penMask, info.pressure, info.tiltX, info.tiltY);
    } else if (type == NUI__PT_TOUCH && get_touch) {
        NuiWin32PointerTouchInfo info;
        memset(&info, 0, sizeof(info));
        if (get_touch(id, &info))
            nui__wsi_win32_pen_sample(NUI__PT_TOUCH, 0, (info.touchMask & NUI__TOUCH_MASK_PRESSURE) ? NUI__PEN_MASK_PRESSURE : 0,
                                      info.pressure, 0, 0);
    }
}

// Pen data of the mouse message being handled. held: buttons down after it.
static void mouse_pointer(int held, NuiEvtPointer* p) {
    uintptr_t extra = extra_info_override ? (uintptr_t)extra_info_value : (uintptr_t)GetMessageExtraInfo();
    if (((uint32_t)extra & NUI__MI_SIGNATURE_MASK) != NUI__MI_WP_SIGNATURE) {
        nui__evt_pointer_mouse(p, held);
        return;
    }
    int touch = (extra & NUI__MI_TOUCH_BIT) != 0;
    if (pen_sample_valid && (pen_sample.kind == NUI_EVT_POINTER_TOUCH) == touch) {
        *p = pen_sample;
    } else {
        nui__evt_pointer_mouse(p, held);
        p->kind = touch ? NUI_EVT_POINTER_TOUCH : NUI_EVT_POINTER_PEN;
    }
    if (!held) p->pressure = 0.0f;
}

#define NUI__MK_BUTTONS (MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | 0x0020 /* MK_XBUTTON1 */ | 0x0040 /* MK_XBUTTON2 */)

static int current_mods(void) {
    int mods = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= NUI_EVT_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= NUI_EVT_MOD_CTRL;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= NUI_EVT_MOD_ALT;
    return mods;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    NuiWindow* win = (NuiWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    
    switch (message) {
        case WM_CLOSE: {
            NuiEvent ev;
            ev.type = NUI_EVT_TYPE_QUIT;
            push_event(ev);
            return 0; // Handled, let the application call DestroyWindow
        }
        
        case WM_DESTROY: {
            PostQuitMessage(0);
            return 0;
        }
        
        case WM_SIZE: {
            int new_w = LOWORD(lParam);
            int new_h = HIWORD(lParam);
            if (win) {
                resize_backbuffer(win, new_w, new_h);
                NuiEvent ev;
                ev.type = NUI_EVT_TYPE_WINDOW_RESIZE;
                ev.resize.width = new_w;
                ev.resize.height = new_h;
                push_event(ev);
            }
            return 0;
        }
        
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (win && win->hbitmap) {
                BitBlt(hdc, 0, 0, win->width, win->height, (HDC)win->mem_dc, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            
            NuiEvent ev;
            ev.type = NUI_EVT_TYPE_WINDOW_EXPOSE;
            push_event(ev);
            return 0;
        }
        
        case WM_LBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_LBUTTONDBLCLK:   // CS_DBLCLKS: the second press of a double
        case WM_MBUTTONDBLCLK:   // click arrives as *DBLCLK; it is still a
        case WM_RBUTTONDBLCLK: { // BUTTON_DOWN, with clicks = 2.
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN;
            ev.mouse_button.x = GET_X_LPARAM(lParam);
            ev.mouse_button.y = GET_Y_LPARAM(lParam);
            ev.mouse_button.button = (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) ? 1 :
                                     ((message == WM_MBUTTONDOWN || message == WM_MBUTTONDBLCLK) ? 2 : 3);
            ev.mouse_button.mod = current_mods();
            ev.mouse_button.clicks = (message == WM_LBUTTONDBLCLK || message == WM_MBUTTONDBLCLK || message == WM_RBUTTONDBLCLK) ? 2 : 1;
            // Keep receiving motion/up while dragging outside the window.
            SetCapture(hwnd);
            NuiEvtPointer p;
            mouse_pointer(1, &p);
            push_pointer_event(ev, &p);
            return 0;
        }

        case WM_LBUTTONUP:
        case WM_MBUTTONUP:
        case WM_RBUTTONUP: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_MOUSE_BUTTON_UP;
            ev.mouse_button.x = GET_X_LPARAM(lParam);
            ev.mouse_button.y = GET_Y_LPARAM(lParam);
            ev.mouse_button.button = (message == WM_LBUTTONUP) ? 1 : ((message == WM_MBUTTONUP) ? 2 : 3);
            ev.mouse_button.mod = current_mods();
            ev.mouse_button.clicks = 1;
            if (!(wParam & (MK_LBUTTON | MK_MBUTTON | MK_RBUTTON))) ReleaseCapture();
            NuiEvtPointer p;
            mouse_pointer((wParam & NUI__MK_BUTTONS) != 0, &p);
            push_pointer_event(ev, &p);
            return 0;
        }
        
        case WM_MOUSEMOVE: {
            NuiEvent ev;
            ev.type = NUI_EVT_TYPE_MOUSE_MOTION;
            ev.mouse_motion.x = GET_X_LPARAM(lParam);
            ev.mouse_motion.y = GET_Y_LPARAM(lParam);
            NuiEvtPointer p;
            mouse_pointer((wParam & NUI__MK_BUTTONS) != 0, &p);
            push_pointer_event(ev, &p);
            return 0;
        }
        
        // F10 and the keys pressed with Alt come as "system" keys. Those of
        // the system stay with it: Alt alone, Alt+F4, Alt+Space.
        case WM_SYSCHAR:
            if (wParam == VK_SPACE) break;
            return 0; // (it would beep: there is no menu)
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (wParam == VK_MENU || wParam == VK_F4 || wParam == VK_SPACE) break;
            // fallthrough
        case WM_KEYDOWN:
        case WM_KEYUP: {
            NuiEvent ev;
            ev.type = (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) ? NUI_EVT_TYPE_KEY_DOWN : NUI_EVT_TYPE_KEY_UP;
            
            int keycode = 0;
            switch (wParam) {
                case VK_BACK:   keycode = NUI_EVT_KEY_BACKSPACE; break;
                case VK_TAB:    keycode = NUI_EVT_KEY_TAB; break;
                case VK_RETURN: keycode = NUI_EVT_KEY_ENTER; break;
                case VK_ESCAPE: keycode = NUI_EVT_KEY_ESCAPE; break;
                case VK_LEFT:   keycode = NUI_EVT_KEY_LEFT; break;
                case VK_UP:     keycode = NUI_EVT_KEY_UP; break;
                case VK_RIGHT:  keycode = NUI_EVT_KEY_RIGHT; break;
                case VK_DOWN:   keycode = NUI_EVT_KEY_DOWN; break;
                case VK_DELETE: keycode = NUI_EVT_KEY_DELETE; break;
                case VK_HOME:   keycode = NUI_EVT_KEY_HOME; break;
                case VK_END:    keycode = NUI_EVT_KEY_END; break;
                case VK_PRIOR:  keycode = NUI_EVT_KEY_PAGEUP; break;
                case VK_NEXT:   keycode = NUI_EVT_KEY_PAGEDOWN; break;
                default:
                    if (wParam >= VK_F1 && wParam <= VK_F12) keycode = NUI_EVT_KEY_F1 + (int)(wParam - VK_F1);
                    else keycode = (int)wParam;
                    break;
            }
            
            ev.key.keycode = keycode;
            
            int mods = 0;
            if (GetKeyState(VK_SHIFT) & 0x8000) mods |= NUI_EVT_MOD_SHIFT;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= NUI_EVT_MOD_CTRL;
            if (GetKeyState(VK_MENU) & 0x8000) mods |= NUI_EVT_MOD_ALT;
            ev.key.mod = mods;
            
            push_event(ev);
            return 0;
        }
        
        case WM_CHAR: {
            NuiEvent ev;
            ev.type = NUI_EVT_TYPE_TEXT_INPUT;
            ev.text.character = (wchar_t)wParam;
            push_event(ev);
            return 0;
        }

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            if (win && win->wheel_mode == NUI_EVT_WHEEL_EVENTS) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }; // screen coords
                ScreenToClient(hwnd, &pt);
                ev.type = NUI_EVT_TYPE_MOUSE_WHEEL;
                ev.wheel.x = pt.x;
                ev.wheel.y = pt.y;
                // WM_MOUSEHWHEEL: > 0 = right; keep "> 0 = forward" for vertical.
                ev.wheel.delta = delta;
                ev.wheel.mod = current_mods();
                ev.wheel.horizontal = (message == WM_MOUSEHWHEEL);
                push_event(ev);
                return 0;
            }
            if (message == WM_MOUSEHWHEEL) break; // legacy mode: vertical only
            ev.type = NUI_EVT_TYPE_KEY_DOWN;
            ev.key.keycode = (delta > 0) ? '+' : '-';
            ev.key.mod = 0;
            push_event(ev);
            return 0;
        }

        /* ---- Extensions (feat/portmaster-ui) ---- */

        case NUI__WSI_WM_TABLET_QUERYSYSTEMGESTURESTATUS:
            // Asked on each pen-down. Without this, Windows Ink holds the
            // stroke back while it decides whether it is a press-and-hold
            // (right click) or a flick, so the first part of a stroke arrives
            // late or not at all; with it, the pen is a plain left button
            // (DOWN / MOTION / UP, with the capture above).
            return NUI__WSI_TABLET_GESTURES_OFF;

        case NUI__WSI_WM_POINTERDOWN:
        case NUI__WSI_WM_POINTERUPDATE:
        case NUI__WSI_WM_POINTERUP:
            // Keep the pen data, then DefWindowProc sends the mouse messages.
            pen_from_pointer((UINT32)LOWORD(wParam));
            break;

        case WM_TIMER: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_TIMER;
            ev.timer.id = (int)wParam;
            push_event(ev);
            return 0;
        }

        case NUI__WSI_WM_USER_EVENT: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_USER;
            ev.user.code = (int)wParam;
            ev.user.data = (void*)lParam;
            // The wakeup has arrived: the next nui_evt_wakeup posts again.
            if (win && ev.user.code == NUI_EVT_USER_WAKEUP) InterlockedExchange(&win->wakeup_pending, 0);
            push_event(ev);
            return 0;
        }

        case WM_COPYDATA: {
            // nui_wsi_send_to_instance from another process.
            const COPYDATASTRUCT* cds = (const COPYDATASTRUCT*)lParam;
            if (!cds || cds->dwData != NUI__INSTANCE_MAGIC) break;
            int len = (int)cds->cbData;
            char* text = (char*)malloc((size_t)len + 1);
            if (!text) return FALSE;
            if (len > 0) memcpy(text, cds->lpData, (size_t)len);
            text[len] = 0;
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_INSTANCE_MESSAGE;
            ev.instance.text = text;
            ev.instance.length = len;
            push_event(ev);
            return TRUE;
        }

        case WM_DROPFILES: {
            HDROP drop = (HDROP)wParam;
            UINT n = DragQueryFileW(drop, 0xFFFFFFFFu, NULL, 0);
            size_t cap = 1, len = 0;
            for (UINT i = 0; i < n; i++) cap += (size_t)DragQueryFileW(drop, i, NULL, 0) * 3 + 1;
            char* paths = (char*)malloc(cap);
            int count = 0;
            for (UINT i = 0; paths && i < n; i++) {
                UINT chars = DragQueryFileW(drop, i, NULL, 0) + 1;
                wchar_t* w = (wchar_t*)malloc(chars * sizeof(wchar_t));
                if (!w) break;
                DragQueryFileW(drop, i, w, chars);
                int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, paths + len, (int)(cap - len), NULL, NULL); // with its NUL
                free(w);
                if (k > 1) { len += (size_t)k; count++; }
            }
            POINT pt = { 0, 0 };
            DragQueryPoint(drop, &pt);
            DragFinish(drop);
            if (!count) { free(paths); return 0; }
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_DROP_FILES;
            ev.drop.paths = paths;
            ev.drop.count = count;
            ev.drop.x = pt.x;
            ev.drop.y = pt.y;
            push_event(ev);
            return 0;
        }

        case NUI__WSI_WM_TRAY: {
            // NOTIFYICON_VERSION 0 semantics: lParam = mouse message, wParam = id.
            int action = 0;
            switch (LOWORD(lParam)) {
                case WM_LBUTTONUP:     action = NUI_EVT_TRAY_CLICK; break;
                case WM_RBUTTONUP:     action = NUI_EVT_TRAY_RIGHT_CLICK; break;
                case WM_LBUTTONDBLCLK: action = NUI_EVT_TRAY_DOUBLE_CLICK; break;
            }
            // With a menu (nui_wsi_set_tray_menu) the right click opens it here.
            int item = 0;
            if (action == NUI_EVT_TRAY_RIGHT_CLICK) {
                int r = nui__wsi_win32_tray_menu(win, (int)wParam, &item);
                if (r) action = r == 2 ? NUI_EVT_TRAY_MENU : 0;
            }
            if (action) {
                NuiEvent ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = NUI_EVT_TYPE_TRAY;
                ev.tray.item = item;
                ev.tray.action = action;
                ev.tray.id = (int)wParam;
                push_event(ev);
            }
            return 0;
        }

        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = (message == WM_SETFOCUS) ? NUI_EVT_TYPE_FOCUS_GAINED : NUI_EVT_TYPE_FOCUS_LOST;
            push_event(ev);
            return 0;
        }

        case WM_SETCURSOR: {
            if (win && win->cursor && LOWORD(lParam) == HTCLIENT) {
                SetCursor((HCURSOR)win->cursor);
                return TRUE;
            }
            break;
        }

        case WM_GETMINMAXINFO: {
            if (win && (win->min_w > 0 || win->min_h > 0)) {
                RECT r = { 0, 0, win->min_w, win->min_h };
                AdjustWindowRect(&r, (DWORD)GetWindowLongW(hwnd, GWL_STYLE), FALSE);
                MINMAXINFO* mmi = (MINMAXINFO*)lParam;
                if (win->min_w > 0) mmi->ptMinTrackSize.x = r.right - r.left;
                if (win->min_h > 0) mmi->ptMinTrackSize.y = r.bottom - r.top;
                return 0;
            }
            break;
        }

        case NUI__WSI_WM_DPICHANGED: {
            // Apply the size Windows suggests for the new DPI (WM_SIZE follows
            // and resizes the backbuffer), then tell the program.
            RECT* r = (RECT*)lParam;
            SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_DPI_CHANGED;
            ev.dpi.scale = HIWORD(wParam) / 96.0f;
            push_event(ev);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// UTF-8 -> UTF-16 into stackbuf when it fits, else into a malloc'd buffer
// (free it if it is not stackbuf). NULL text = "". NULL on failure.
static wchar_t* utf8_to_wide_buf(const char* text, wchar_t* stackbuf, int stack_len) {
    if (!text) text = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t* w = n <= stack_len ? stackbuf : (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
    if (w) MultiByteToWideChar(CP_UTF8, 0, text, -1, w, n);
    return w;
}

NuiWindow* nui_wsi_create_window(const char* title, int width, int height) {
    HINSTANCE hinstance = GetModuleHandleW(NULL);
    
    static int class_registered = 0;
    if (!class_registered) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof(wc));
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hinstance;
        wc.hIcon = LoadIconW(hinstance, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.lpszClassName = L"NuiWindowClass";
        
        if (!RegisterClassW(&wc)) {
            fprintf(stderr, "libnativegui: Failed to register window class.\n");
            return NULL;
        }
        class_registered = 1;
    }
    
    // Convert UTF-8 title to wide characters (any length)
    wchar_t wtitle_stack[256];
    wchar_t* wtitle = utf8_to_wide_buf(title, wtitle_stack, 256);
    if (!wtitle) wtitle = wtitle_stack, wtitle_stack[0] = 0;
    
    RECT wr = { 0, 0, width, height };
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    
    HWND hwnd = CreateWindowExW(
        0,
        L"NuiWindowClass",
        wtitle,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        NULL, NULL, hinstance, NULL
    );
    if (wtitle != wtitle_stack) free(wtitle);
    
    if (!hwnd) {
        fprintf(stderr, "libnativegui: Failed to create window.\n");
        return NULL;
    }
    
    NuiWindow* win = (NuiWindow*)malloc(sizeof(NuiWindow));
    if (!win) {
        DestroyWindow(hwnd);
        return NULL;
    }
    memset(win, 0, sizeof(NuiWindow));
    win->hwnd = (void*)hwnd;
    win->width = width;
    win->height = height;
    
    HDC screen_dc = GetDC(hwnd);
    win->hdc = (void*)screen_dc;
    win->mem_dc = (void*)CreateCompatibleDC(screen_dc);
    
    // Allocate the DIB section for the backbuffer
    resize_backbuffer(win, width, height);
    
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)win);
    
    return win;
}

void nui_wsi_destroy_window(NuiWindow* win) {
    if (!win) return;
    HWND hwnd = (HWND)win->hwnd;
    
    if (win->mem_dc && win->old_bitmap) {
        SelectObject((HDC)win->mem_dc, (HGDIOBJ)win->old_bitmap);
    }
    if (win->hbitmap) {
        DeleteObject((HBITMAP)win->hbitmap);
    }
    if (win->mem_dc) {
        DeleteDC((HDC)win->mem_dc);
    }
    if (win->hdc) {
        ReleaseDC(hwnd, (HDC)win->hdc);
    }

    DestroyWindow(hwnd);
    if (win->icon_big) DestroyIcon((HICON)win->icon_big);
    if (win->icon_small) DestroyIcon((HICON)win->icon_small);
    free(win);
}

void nui_wsi_show_window(NuiWindow* win, int show) {
    if (!win) return;
    ShowWindow((HWND)win->hwnd, show ? SW_SHOW : SW_HIDE);
    if (show) {
        SetFocus((HWND)win->hwnd);
    }
    UpdateWindow((HWND)win->hwnd);
}

// Borderless fullscreen (Raymond Chen's "how do I cover the whole screen"):
// drop the caption and thick frame, then resize to the monitor rectangle.
// The previous style and placement are saved so turning it off restores the
// exact windowed geometry. WM_SIZE will resize the backbuffer as usual.
void nui_wsi_set_fullscreen(NuiWindow* win, int fullscreen) {
    if (!win) return;
    HWND hwnd = (HWND)win->hwnd;
    if (fullscreen) {
        if (win->is_fullscreen) return;
        WINDOWPLACEMENT* wp = (WINDOWPLACEMENT*)win->fs_placement;
        wp->length = sizeof(WINDOWPLACEMENT);
        MONITORINFO mi;
        mi.cbSize = sizeof(mi);
        if (!GetWindowPlacement(hwnd, wp) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            return;
        }
        win->fs_style = (long)GetWindowLongW(hwnd, GWL_STYLE);
        win->fs_exstyle = (long)GetWindowLongW(hwnd, GWL_EXSTYLE);
        SetWindowLongW(hwnd, GWL_STYLE,
                       (LONG)(win->fs_style & ~(LONG)(WS_CAPTION | WS_THICKFRAME)));
        SetWindowLongW(hwnd, GWL_EXSTYLE,
                       (LONG)(win->fs_exstyle & ~(LONG)(WS_EX_DLGMODALFRAME |
                              WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)));
        win->is_fullscreen = 1;
        SetWindowPos(hwnd, HWND_TOP,
                     mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        if (!win->is_fullscreen) return;
        SetWindowLongW(hwnd, GWL_STYLE, (LONG)win->fs_style);
        SetWindowLongW(hwnd, GWL_EXSTYLE, (LONG)win->fs_exstyle);
        win->is_fullscreen = 0;
        SetWindowPlacement(hwnd, (WINDOWPLACEMENT*)win->fs_placement);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

int nui_wsi_is_fullscreen(NuiWindow* win) {
    return win ? win->is_fullscreen : 0;
}

// --- Printing (GDI) -------------------------------------------------------
// The caller renders each page to an ARGB buffer with nui_gfx; here it is
// blitted onto a printer DC with StretchDIBits, one page per StartPage/
// EndPage. ARGB 0xAARRGGBB is, in memory on a little-endian machine, the
// B,G,R,X byte order of a 32-bit BI_RGB DIB, so the buffer blits directly.

static void nui_print_fill_caps(NuiPrintJob* job, HDC hdc) {
    job->dpi_x = GetDeviceCaps(hdc, LOGPIXELSX);
    job->dpi_y = GetDeviceCaps(hdc, LOGPIXELSY);
    job->printable_px_w = GetDeviceCaps(hdc, HORZRES);
    job->printable_px_h = GetDeviceCaps(hdc, VERTRES);
    job->page_px_w = GetDeviceCaps(hdc, PHYSICALWIDTH);
    job->page_px_h = GetDeviceCaps(hdc, PHYSICALHEIGHT);
    job->margin_px_x = GetDeviceCaps(hdc, PHYSICALOFFSETX);
    job->margin_px_y = GetDeviceCaps(hdc, PHYSICALOFFSETY);
    // Some devices do not report a physical page; use the printable area so
    // the caller always has sensible numbers.
    if (job->page_px_w <= 0) job->page_px_w = job->printable_px_w;
    if (job->page_px_h <= 0) job->page_px_h = job->printable_px_h;
}

int nui_wsi_print_begin_dialog(NuiWindow* win, NuiPrintJob* job) {
    if (!job) return 0;
    memset(job, 0, sizeof(*job));
    PRINTDLGW pd;
    memset(&pd, 0, sizeof(pd));
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = win ? (HWND)win->hwnd : NULL;
    // PD_RETURNDC: get a device context for the chosen printer. No page
    // range or selection radio buttons (we always print the whole document
    // the callback yields).
    pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION |
               PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nCopies = 1;
    BOOL chose = PrintDlgW(&pd);
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    if (!chose || !pd.hDC) return 0;   // cancelled or error
    job->_hdc = pd.hDC;
    nui_print_fill_caps(job, pd.hDC);
    job->ok = 1;
    return 1;
}

int nui_wsi_print_begin_device(const char* device, NuiPrintJob* job) {
    if (!job) return 0;
    memset(job, 0, sizeof(*job));
    HDC hdc = NULL;
    if (device && device[0]) {
        wchar_t wname[256] = {0};
        MultiByteToWideChar(CP_UTF8, 0, device, -1, wname, 256);
        hdc = CreateDCW(NULL, wname, NULL, NULL);
    } else {
        // Default printer: PD_RETURNDEFAULT fills hDevNames/hDevMode and
        // shows no dialog. Build the DC from the device name it reports.
        PRINTDLGW pd;
        memset(&pd, 0, sizeof(pd));
        pd.lStructSize = sizeof(pd);
        pd.Flags = PD_RETURNDEFAULT;
        if (PrintDlgW(&pd) && pd.hDevNames) {
            DEVNAMES* dn = (DEVNAMES*)GlobalLock(pd.hDevNames);
            if (dn) {
                const wchar_t* dev = (const wchar_t*)dn + dn->wDeviceOffset;
                DEVMODEW* dm = pd.hDevMode ? (DEVMODEW*)GlobalLock(pd.hDevMode) : NULL;
                hdc = CreateDCW(NULL, dev, NULL, dm);
                if (dm) GlobalUnlock(pd.hDevMode);
                GlobalUnlock(pd.hDevNames);
            }
        }
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
    }
    if (!hdc) return 0;
    job->_hdc = hdc;
    nui_print_fill_caps(job, hdc);
    job->ok = 1;
    return 1;
}

int nui_wsi_print_run(NuiPrintJob* job, const char* job_name,
                      const char* output_file, NuiPrintPageCb page_cb, void* user) {
    if (!job || !job->ok || !job->_hdc || !page_cb) {
        nui_wsi_print_cancel(job);
        return 0;
    }
    HDC hdc = (HDC)job->_hdc;

    wchar_t wname[256];
    wname[0] = 0;
    if (job_name && job_name[0]) MultiByteToWideChar(CP_UTF8, 0, job_name, -1, wname, 256);
    wchar_t woutput[512];
    woutput[0] = 0;

    DOCINFOW di;
    memset(&di, 0, sizeof(di));
    di.cbSize = sizeof(di);
    di.lpszDocName = (job_name && job_name[0]) ? wname : L"Document";
    if (output_file && output_file[0]) {
        MultiByteToWideChar(CP_UTF8, 0, output_file, -1, woutput, 512);
        di.lpszOutput = woutput;   // redirect to a file (no "Save As" prompt)
    }

    SetStretchBltMode(hdc, HALFTONE);   // smooth down/upscaling of the page
    SetBrushOrgEx(hdc, 0, 0, NULL);     // required after HALFTONE

    int printed_any = 0;
    int ok = (StartDocW(hdc, &di) > 0);
    for (int i = 0; ok; i++) {
        NuiPrintPage pg;
        memset(&pg, 0, sizeof(pg));
        if (!page_cb(i, &pg, user)) break;              // document finished
        if (!pg.pixels || pg.width <= 0 || pg.height <= 0) { ok = 0; break; }
        if (StartPage(hdc) <= 0) { ok = 0; break; }

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = pg.width;
        bmi.bmiHeader.biHeight = -pg.height;            // top-down rows
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        int area_w = job->printable_px_w > 0 ? job->printable_px_w : pg.width;
        int area_h = job->printable_px_h > 0 ? job->printable_px_h : pg.height;
        // Fit the page image into the printable area, keeping its aspect
        // ratio, and center it.
        double s = (double)area_w / pg.width;
        double sv = (double)area_h / pg.height;
        if (sv < s) s = sv;
        int dw = (int)(pg.width * s + 0.5);
        int dh = (int)(pg.height * s + 0.5);
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        int dx = (area_w - dw) / 2;
        int dy = (area_h - dh) / 2;

        int rows = StretchDIBits(hdc, dx, dy, dw, dh, 0, 0, pg.width, pg.height,
                                 pg.pixels, &bmi, DIB_RGB_COLORS, SRCCOPY);
        if (rows == GDI_ERROR) { EndPage(hdc); ok = 0; break; }
        if (EndPage(hdc) <= 0) { ok = 0; break; }
        printed_any = 1;
    }
    if (ok && printed_any) {
        if (EndDoc(hdc) <= 0) ok = 0;
    } else {
        AbortDoc(hdc);
        ok = 0;
    }

    DeleteDC(hdc);
    job->_hdc = NULL;
    job->ok = 0;
    return ok;
}

void nui_wsi_print_cancel(NuiPrintJob* job) {
    if (!job) return;
    if (job->_hdc) {
        DeleteDC((HDC)job->_hdc);
        job->_hdc = NULL;
    }
    job->ok = 0;
}

void nui_wsi_get_window_size(NuiWindow* win, int* width, int* height) {
    if (!win) return;
    if (width) *width = win->width;
    if (height) *height = win->height;
}

void nui_wsi_set_window_title(NuiWindow* win, const char* title) {
    if (!win || !win->hwnd) return;
    // Any length: a fixed buffer made MultiByteToWideChar fail on long
    // titles, and the window lost its title.
    wchar_t stack[256];
    wchar_t* wtitle = utf8_to_wide_buf(title, stack, 256);
    SetWindowTextW((HWND)win->hwnd, wtitle ? wtitle : L"");
    if (wtitle && wtitle != stack) free(wtitle);
}

// Native event source; the public nui_evt_wait / nui_evt_poll /
// nui_evt_wait_timeout (nui_evt_backend.c) call these unless an event
// backend is installed (nui_evt_set_backend).
int nui__evt_native_wait_event(NuiEvent* event) {
    if (!event) return 0;
    
    if (pop_event(event)) {
        return 1;
    }
    
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        
        if (pop_event(event)) {
            return 1;
        }
    }
    
    event->type = NUI_EVT_TYPE_QUIT;
    return 0;
}

int nui__evt_native_poll_event(NuiEvent* event) {
    if (!event) return 0;
    
    if (pop_event(event)) {
        return 1;
    }
    
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);

        if (pop_event(event)) {
            return 1;
        }
    }

    return 0;
}

// Extension: nui_evt_wait with a timeout. Sleeps in MsgWaitForMultipleObjects,
// so posted user events, timers and input all wake it; so does wake (an event
// backend's HANDLE), which ends the wait with NUI_EVT_TYPE_NONE.
int nui__evt_native_wait_event_timeout(NuiEvent* event, int timeout_ms, intptr_t wake) {
    if (!event) return 0;
    if (timeout_ms < 0 && wake == NUI__EVT_NO_WAKE) return nui__evt_native_wait_event(event);
    if (pop_event(event)) return 1;

    HANDLE handle = (HANDLE)wake;
    DWORD nhandles = wake != NUI__EVT_NO_WAKE ? 1 : 0;
    ULONGLONG deadline = timeout_ms >= 0 ? GetTickCount64() + (ULONGLONG)timeout_ms : 0;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                memset(event, 0, sizeof(*event));
                event->type = NUI_EVT_TYPE_QUIT;
                return 0;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (pop_event(event)) return 1;
        }
        DWORD wait = INFINITE;
        if (timeout_ms >= 0) {
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) break;
            wait = (DWORD)(deadline - now);
        }
        DWORD r = MsgWaitForMultipleObjectsEx(nhandles, nhandles ? &handle : NULL, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (nhandles && r == WAIT_OBJECT_0) break; // the event backend has input
        if (nhandles && r == WAIT_FAILED) {
            // Bad wake handle: wait a short slice on the queue alone so the
            // caller re-polls the backend instead of spinning.
            MsgWaitForMultipleObjectsEx(0, NULL, wait < NUI_EVT_BACKEND_POLL_MS ? wait : NUI_EVT_BACKEND_POLL_MS, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            break;
        }
    }
    memset(event, 0, sizeof(*event));
    event->type = NUI_EVT_TYPE_NONE;
    return 0;
}

uint32_t* nui_wsi_get_backbuffer(NuiWindow* win, int* width, int* height) {
    if (!win) return NULL;
    if (width) *width = win->width;
    if (height) *height = win->height;
    return win->backbuffer;
}

void nui_wsi_present(NuiWindow* win) {
    if (!win || !win->hwnd || !win->hbitmap) return;
    HWND hwnd = (HWND)win->hwnd;
    HDC hdc = GetDC(hwnd);
    BitBlt(hdc, 0, 0, win->width, win->height, (HDC)win->mem_dc, 0, 0, SRCCOPY);
    ReleaseDC(hwnd, hdc);
}

int nui_wsi_show_message_box(NuiWindow* parent, const char* title, const wchar_t* text, const wchar_t** buttons, int num_buttons) {
    wchar_t wtitle[256] = {0};
    MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
    
    HWND hwnd_parent = parent ? (HWND)parent->hwnd : NULL;
    
    if (num_buttons == 3) {
        // e.g., "Guardar", "No guardar", "Cancelar" -> IDYES, IDNO, IDCANCEL
        int ret = MessageBoxW(hwnd_parent, text, wtitle, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (ret == IDYES) return 0;
        if (ret == IDNO) return 1;
        return 2;
    } else if (num_buttons == 2) {
        int ret = MessageBoxW(hwnd_parent, text, wtitle, MB_YESNO | MB_ICONQUESTION);
        if (ret == IDYES) return 0;
        return 1;
    } else {
        MessageBoxW(hwnd_parent, text, wtitle, MB_OK | MB_ICONINFORMATION);
        return 0;
    }
}

char* nui_wsi_show_open_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    OPENFILENAMEW ofn;
    static wchar_t szFile[512];
    szFile[0] = L'\0';
    
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = parent ? (HWND)parent->hwnd : NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile) / sizeof(szFile[0]);
    
    wchar_t wtitle[256] = {0};
    if (title) MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
    ofn.lpstrTitle = title ? wtitle : NULL;
    
    wchar_t wfilter[512] = {0};
    if (filter) {
        int i = 0;
        int j = 0;
        while (filter[i] != '\0' && j < 510) {
            if (filter[i] == '|') {
                wfilter[j++] = L'\0';
            } else {
                wfilter[j++] = (wchar_t)filter[i];
            }
            i++;
        }
        wfilter[j++] = L'\0';
        wfilter[j++] = L'\0';
        ofn.lpstrFilter = wfilter;
    } else {
        ofn.lpstrFilter = L"All Files (*.*)\0*.*\0";
    }
    
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = NULL;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = NULL;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    
    if (GetOpenFileNameW(&ofn) == TRUE) {
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, szFile, -1, NULL, 0, NULL, NULL);
        char* res = (char*)malloc(size_needed);
        if (res) {
            WideCharToMultiByte(CP_UTF8, 0, szFile, -1, res, size_needed, NULL, NULL);
        }
        return res;
    }
    return NULL;
}

char* nui_wsi_show_save_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    return nui_wsi_show_save_file_dialog_ex(parent, title, filter, NULL);
}

char* nui_wsi_show_save_file_dialog_ex(NuiWindow* parent, const char* title, const char* filter, const char* default_ext) {
    OPENFILENAMEW ofn;
    static wchar_t szFile[512];
    szFile[0] = L'\0';
    
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = parent ? (HWND)parent->hwnd : NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile) / sizeof(szFile[0]);
    
    wchar_t wtitle[256] = {0};
    if (title) MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
    ofn.lpstrTitle = title ? wtitle : NULL;
    
    wchar_t wfilter[512] = {0};
    if (filter) {
        int i = 0;
        int j = 0;
        while (filter[i] != '\0' && j < 510) {
            if (filter[i] == '|') {
                wfilter[j++] = L'\0';
            } else {
                wfilter[j++] = (wchar_t)filter[i];
            }
            i++;
        }
        wfilter[j++] = L'\0';
        wfilter[j++] = L'\0';
        ofn.lpstrFilter = wfilter;
    } else {
        ofn.lpstrFilter = L"All Files (*.*)\0*.*\0";
    }
    
    ofn.nFilterIndex = 1;
    ofn.lpstrFileTitle = NULL;
    ofn.nMaxFileTitle = 0;
    ofn.lpstrInitialDir = NULL;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;

    // Added by the dialog to a name typed without an extension (it wants it
    // without the leading '.').
    wchar_t wext[64] = {0};
    while (default_ext && *default_ext == '.') default_ext++;
    if (default_ext && *default_ext) {
        nui_wsi_utf8_to_wide(default_ext, wext, (int)(sizeof(wext) / sizeof(wext[0])));
        ofn.lpstrDefExt = wext;
    }

    if (GetSaveFileNameW(&ofn) == TRUE) {
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, szFile, -1, NULL, 0, NULL, NULL);
        char* res = (char*)malloc(size_needed);
        if (res) {
            WideCharToMultiByte(CP_UTF8, 0, szFile, -1, res, size_needed, NULL, NULL);
        }
        return res;
    }
    return NULL;
}

// Both conversions always NUL-terminate: a result that does not fit is
// truncated (never in the middle of a surrogate pair or a UTF-8 sequence)
// instead of failing with an unterminated buffer. The return value counts
// the terminator; 0 on bad arguments.
int nui_wsi_utf8_to_wide(const char* utf8, wchar_t* wide, int max_wide_chars) {
    if (!utf8 || !wide || max_wide_chars <= 0) return 0;
    int need = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (need > 0 && need <= max_wide_chars)
        return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, max_wide_chars);
    wchar_t* tmp = need > 0 ? (wchar_t*)malloc((size_t)need * sizeof(wchar_t)) : NULL;
    int n = 0;
    if (tmp && MultiByteToWideChar(CP_UTF8, 0, utf8, -1, tmp, need) > 0) {
        n = max_wide_chars - 1;
        if (n > 0 && tmp[n - 1] >= 0xD800 && tmp[n - 1] <= 0xDBFF) n--; // keep pairs whole
        memcpy(wide, tmp, (size_t)n * sizeof(wchar_t));
    }
    free(tmp);
    wide[n] = 0;
    return n + 1;
}

int nui_wsi_wide_to_utf8(const wchar_t* wide, char* utf8, int max_utf8_bytes) {
    if (!wide || !utf8 || max_utf8_bytes <= 0) return 0;
    int need = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (need > 0 && need <= max_utf8_bytes)
        return WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, max_utf8_bytes, NULL, NULL);
    char* tmp = need > 0 ? (char*)malloc((size_t)need) : NULL;
    int n = 0;
    if (tmp && WideCharToMultiByte(CP_UTF8, 0, wide, -1, tmp, need, NULL, NULL) > 0) {
        n = max_utf8_bytes - 1;
        while (n > 0 && ((unsigned char)tmp[n] & 0xC0) == 0x80) n--; // keep sequences whole
        memcpy(utf8, tmp, (size_t)n);
    }
    free(tmp);
    utf8[n] = 0;
    return n + 1;
}

// Windows implementation of NuiProcess
struct NuiProcess {
    HANDLE h_process;
    HANDLE h_stdin_write;
    HANDLE h_stdout_read;
};

char* nui_wsi_search_path(const char* filename) {
    if (!filename || !*filename) return NULL;
    wchar_t wfilename[260];
    // A name that does not fit fails here (and left wfilename uninitialized).
    if (MultiByteToWideChar(CP_UTF8, 0, filename, -1, wfilename, 260) <= 0) return NULL;
    
    wchar_t wbuffer[MAX_PATH];
    wchar_t* file_part;
    
    // First try standard search
    DWORD res = SearchPathW(NULL, wfilename, NULL, MAX_PATH, wbuffer, &file_part);
    if (res == 0) {
        // Try appending .exe
        res = SearchPathW(NULL, wfilename, L".exe", MAX_PATH, wbuffer, &file_part);
    }
    
    if (res > 0 && res < MAX_PATH) {
        int size_needed = WideCharToMultiByte(CP_UTF8, 0, wbuffer, -1, NULL, 0, NULL, NULL);
        char* path = (char*)malloc(size_needed);
        if (path) {
            WideCharToMultiByte(CP_UTF8, 0, wbuffer, -1, path, size_needed, NULL, NULL);
        }
        return path;
    }
    
    return NULL;
}

NuiProcess* nui_wsi_spawn_process(const char* shell_command) {
    char* full_path = nui_wsi_search_path(shell_command);
    if (!full_path) {
        return NULL;
    }
    
    wchar_t wcmd[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, full_path, -1, wcmd, MAX_PATH);
    free(full_path);
    
    HANDLE h_stdin_read = NULL;
    HANDLE h_stdin_write = NULL;
    HANDLE h_stdout_read = NULL;
    HANDLE h_stdout_write = NULL;
    
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;
    
    if (!CreatePipe(&h_stdout_read, &h_stdout_write, &sa, 0)) {
        return NULL;
    }
    if (!CreatePipe(&h_stdin_read, &h_stdin_write, &sa, 0)) {
        CloseHandle(h_stdout_read);
        CloseHandle(h_stdout_write);
        return NULL;
    }
    
    SetHandleInformation(h_stdout_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(h_stdin_write, HANDLE_FLAG_INHERIT, 0);
    
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.hStdError = h_stdout_write;
    si.hStdOutput = h_stdout_write;
    si.hStdInput = h_stdin_read;
    si.dwFlags |= STARTF_USESTDHANDLES;
    
    memset(&pi, 0, sizeof(pi));
    
    wchar_t cmd_line[MAX_PATH];
    wcscpy_s(cmd_line, MAX_PATH, wcmd);
    
    BOOL success = CreateProcessW(
        NULL,
        cmd_line,
        NULL,
        NULL,
        TRUE,
        CREATE_NO_WINDOW,
        NULL,
        NULL,
        &si,
        &pi
    );
    
    CloseHandle(h_stdout_write);
    CloseHandle(h_stdin_read);
    
    if (!success) {
        CloseHandle(h_stdout_read);
        CloseHandle(h_stdin_write);
        return NULL;
    }
    
    CloseHandle(pi.hThread);
    
    NuiProcess* proc = (NuiProcess*)malloc(sizeof(NuiProcess));
    if (!proc) {
        CloseHandle(pi.hProcess);
        CloseHandle(h_stdout_read);
        CloseHandle(h_stdin_write);
        return NULL;
    }
    proc->h_process = pi.hProcess;
    proc->h_stdin_write = h_stdin_write;
    proc->h_stdout_read = h_stdout_read;
    
    return proc;
}

int nui_wsi_read_process(NuiProcess* proc, char* buffer, int max_len) {
    if (!proc || !proc->h_stdout_read) return -1;
    if (!buffer || max_len <= 0) return 0;
    
    DWORD bytes_avail = 0;
    if (!PeekNamedPipe(proc->h_stdout_read, NULL, 0, NULL, &bytes_avail, NULL)) {
        return -1; // Pipe broken
    }
    
    if (bytes_avail == 0) {
        return 0; // No data available
    }
    
    DWORD to_read = bytes_avail > (DWORD)max_len ? (DWORD)max_len : bytes_avail;
    DWORD bytes_read = 0;
    if (!ReadFile(proc->h_stdout_read, buffer, to_read, &bytes_read, NULL)) {
        return -1;
    }
    
    return (int)bytes_read;
}

int nui_wsi_write_process(NuiProcess* proc, const char* buffer, int len) {
    if (!proc || !proc->h_stdin_write) return -1;
    if (!buffer || len <= 0) return 0;
    
    DWORD bytes_written = 0;
    if (!WriteFile(proc->h_stdin_write, buffer, (DWORD)len, &bytes_written, NULL)) {
        return -1;
    }
    
    return (int)bytes_written;
}

void nui_wsi_close_process(NuiProcess* proc) {
    if (!proc) return;
    if (proc->h_stdin_write) CloseHandle(proc->h_stdin_write);
    if (proc->h_stdout_read) CloseHandle(proc->h_stdout_read);
    if (proc->h_process) {
        TerminateProcess(proc->h_process, 0);
        CloseHandle(proc->h_process);
    }
    free(proc);
}

#endif // _WIN32
