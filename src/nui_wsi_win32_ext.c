// Win32 side of the extensions (feat/portmaster-ui): user events, timers,
// clipboard, cursor, high DPI, window icon/size/focus, tray icon and popup
// menu. The window procedure part (new messages) lives in nui_wsi_win32.c.
#ifdef _WIN32

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui_internal.h"

/* ---- user events and timers --------------------------------------------- */

int nui_evt_post_user(NuiWindow* win, int code, void* data) {
    if (!win || !win->hwnd) return 0;
    return PostMessageW((HWND)win->hwnd, NUI__WSI_WM_USER_EVENT, (WPARAM)code, (LPARAM)data) ? 1 : 0;
}

// A user event with a reserved code, at most one on its way per window: the
// window procedure clears wakeup_pending when it takes the message in.
void nui_evt_wakeup(NuiWindow* win) {
    if (!win || !win->hwnd) return;
    if (InterlockedExchange(&win->wakeup_pending, 1) != 0) return;
    if (!nui_evt_post_user(win, NUI_EVT_USER_WAKEUP, NULL)) InterlockedExchange(&win->wakeup_pending, 0);
}

int nui_wsi_set_timer(NuiWindow* win, int id, int interval_ms) {
    if (!win || !win->hwnd || interval_ms <= 0) return 0;
    // Same hwnd + id replaces the existing timer.
    return SetTimer((HWND)win->hwnd, (UINT_PTR)id, (UINT)interval_ms, NULL) ? 1 : 0;
}

void nui_wsi_kill_timer(NuiWindow* win, int id) {
    if (!win || !win->hwnd) return;
    KillTimer((HWND)win->hwnd, (UINT_PTR)id);
}

uint64_t nui_wsi_get_ticks(void) {
    return (uint64_t)GetTickCount64();
}

/* ---- UTF-8 <-> UTF-16 helpers (heap) ------------------------------------- */

static wchar_t* utf8_to_wide_alloc(const char* s) {
    if (!s) s = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t* w = (wchar_t*)malloc(sizeof(wchar_t) * n);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static char* wide_to_utf8_alloc(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char* s = (char*)malloc(n);
    if (s) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

/* ---- clipboard ----------------------------------------------------------- */

int nui_wsi_set_clipboard_text(NuiWindow* win, const char* utf8) {
    wchar_t* w = utf8_to_wide_alloc(utf8);
    if (!w) return 0;
    size_t bytes = (wcslen(w) + 1) * sizeof(wchar_t);
    int ok = 0;
    if (OpenClipboard(win ? (HWND)win->hwnd : NULL)) {
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (h) {
            void* p = GlobalLock(h);
            if (p) {
                memcpy(p, w, bytes);
                GlobalUnlock(h);
                if (SetClipboardData(CF_UNICODETEXT, h)) ok = 1; // the clipboard owns h now
                else GlobalFree(h);
            } else {
                GlobalFree(h);
            }
        }
        CloseClipboard();
    }
    free(w);
    return ok;
}

int nui_wsi_set_clipboard_html(NuiWindow* win, const char* html, const char* utf8) {
    if (!html || !nui_wsi_set_clipboard_text(win, utf8 ? utf8 : "")) return 0;
    // CF_HTML: a header with byte offsets, then the document.
    static const char head[] = "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n";
    static const char open[] = "<html><body>\r\n<!--StartFragment-->", close[] = "<!--EndFragment-->\r\n</body></html>";
    size_t n = strlen(html), hn = 105, total = hn + sizeof(open) - 1 + n + sizeof(close) - 1;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, total + 1);
    if (!h) return 0;
    char* p = (char*)GlobalLock(h);
    if (!p) { GlobalFree(h); return 0; }
    unsigned start = (unsigned)(hn + sizeof(open) - 1);
    snprintf(p, hn + 1, head, (unsigned)hn, (unsigned)total, start, (unsigned)(start + n));
    memcpy(p + hn, open, sizeof(open) - 1);
    memcpy(p + start, html, n);
    memcpy(p + start + n, close, sizeof(close));
    GlobalUnlock(h);
    int ok = 0;
    if (OpenClipboard(win ? (HWND)win->hwnd : NULL)) {
        ok = SetClipboardData(RegisterClipboardFormatA("HTML Format"), h) != NULL;
        CloseClipboard();
    }
    if (!ok) GlobalFree(h);
    return ok;
}

char* nui_wsi_get_clipboard_text(NuiWindow* win) {
    char* out = NULL;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return NULL;
    if (!OpenClipboard(win ? (HWND)win->hwnd : NULL)) return NULL;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* w = (const wchar_t*)GlobalLock(h);
        if (w) {
            out = wide_to_utf8_alloc(w);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

/* ---- cursor --------------------------------------------------------------- */

void nui_wsi_set_cursor(NuiWindow* win, NuiCursor cursor) {
    if (!win) return;
    LPCWSTR id = IDC_ARROW;
    switch (cursor) {
        case NUI_WSI_CURSOR_HAND:      id = IDC_HAND; break;
        case NUI_WSI_CURSOR_IBEAM:     id = IDC_IBEAM; break;
        case NUI_WSI_CURSOR_SIZE_WE:   id = IDC_SIZEWE; break;
        case NUI_WSI_CURSOR_SIZE_NS:   id = IDC_SIZENS; break;
        case NUI_WSI_CURSOR_WAIT:      id = IDC_WAIT; break;
        case NUI_WSI_CURSOR_CROSSHAIR: id = IDC_CROSS; break;
        default:                  id = IDC_ARROW; break;
    }
    HCURSOR c = LoadCursorW(NULL, id); // shared system cursor: never destroyed
    win->cursor = (void*)c;
    // Apply now if the pointer is over the client area.
    POINT pt;
    if (GetCursorPos(&pt) && WindowFromPoint(pt) == (HWND)win->hwnd) {
        ScreenToClient((HWND)win->hwnd, &pt);
        RECT rc;
        GetClientRect((HWND)win->hwnd, &rc);
        if (PtInRect(&rc, pt)) SetCursor(c);
    }
}

/* ---- high DPI -------------------------------------------------------------- */

typedef BOOL (WINAPI *SetDpiCtxFn)(HANDLE);
typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);

void nui_wsi_enable_high_dpi(void) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    // Windows 10 1703+: per-monitor v2. Older: system aware.
    SetDpiCtxFn set_ctx = (SetDpiCtxFn)(void*)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (set_ctx && set_ctx((HANDLE)(intptr_t)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) return;
    SetProcessDPIAware();
}

float nui_wsi_get_dpi_scale(NuiWindow* win) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    GetDpiForWindowFn get_dpi = user32 ? (GetDpiForWindowFn)(void*)GetProcAddress(user32, "GetDpiForWindow") : NULL;
    UINT dpi = 0;
    if (get_dpi && win && win->hwnd) dpi = get_dpi((HWND)win->hwnd);
    if (dpi == 0) {
        HDC dc = GetDC(NULL);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
    }
    return dpi ? dpi / 96.0f : 1.0f;
}

/* ---- icons from NuiImage -------------------------------------------------- */

// Builds an HICON of size w x h (nearest-neighbour scaled) from img.
static HICON icon_from_image(NuiImage* img, int w, int h) {
    if (!img || !img->pixels || img->w <= 0 || img->h <= 0 || w <= 0 || h <= 0) return NULL;
    BITMAPV5HEADER bi;
    memset(&bi, 0, sizeof(bi));
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    void* bits = NULL;
    HDC dc = GetDC(NULL);
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color) return NULL;
    uint32_t* dst = (uint32_t*)bits;
    for (int y = 0; y < h; y++) {
        int sy = y * img->h / h;
        for (int x = 0; x < w; x++) {
            int sx = x * img->w / w;
            dst[y * w + x] = img->pixels[sy * img->w + sx]; // already 0xAARRGGBB
        }
    }
    HBITMAP mask = CreateBitmap(w, h, 1, 1, NULL);
    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

void nui_wsi_set_window_icon(NuiWindow* win, NuiImage* icon) {
    if (!win || !win->hwnd || !icon) return;
    // (not "small": windows.h defines it as char)
    HICON icon_l = icon_from_image(icon, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    HICON icon_s = icon_from_image(icon, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    if (icon_l) SendMessageW((HWND)win->hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon_l);
    if (icon_s) SendMessageW((HWND)win->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon_s);
    if (icon_l && win->icon_big) DestroyIcon((HICON)win->icon_big);
    if (icon_s && win->icon_small) DestroyIcon((HICON)win->icon_small);
    if (icon_l) win->icon_big = icon_l;
    if (icon_s) win->icon_small = icon_s;
}

/* ---- window extras --------------------------------------------------------- */

void nui_wsi_set_min_window_size(NuiWindow* win, int min_w, int min_h) {
    if (!win) return;
    win->min_w = min_w;
    win->min_h = min_h;
}

void nui_wsi_focus_window(NuiWindow* win) {
    if (!win || !win->hwnd) return;
    HWND hwnd = (HWND)win->hwnd;
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    else ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
}

int nui_wsi_is_window_visible(NuiWindow* win) {
    if (!win || !win->hwnd) return 0;
    return IsWindowVisible((HWND)win->hwnd) && !IsIconic((HWND)win->hwnd);
}

void nui_wsi_request_redraw(NuiWindow* win) {
    if (!win || !win->hwnd) return;
    InvalidateRect((HWND)win->hwnd, NULL, FALSE);
}

/* ---- tray icon -------------------------------------------------------------- */

struct NuiTrayIcon {
    NOTIFYICONDATAW nid;
    HICON icon;
    NuiMenuItem* menu;  // nui_wsi_set_tray_menu (one block, nui__wsi_menu_copy)
    int menu_n;
    struct NuiTrayIcon* next;
};

static struct NuiTrayIcon* trays = NULL;
static nui__wsi_win32_notify_hook notify_hook = NULL;

void nui__wsi_win32_set_notify_hook(nui__wsi_win32_notify_hook hook) { notify_hook = hook; }

static BOOL tray_notify(DWORD message, NOTIFYICONDATAW* nid) {
    return notify_hook ? notify_hook(message, nid) != 0 : Shell_NotifyIconW(message, nid);
}

static void tray_tip(NOTIFYICONDATAW* nid, const char* tooltip_utf8) {
    nid->szTip[0] = 0;
    if (tooltip_utf8) {
        MultiByteToWideChar(CP_UTF8, 0, tooltip_utf8, -1, nid->szTip, (int)(sizeof(nid->szTip) / sizeof(nid->szTip[0])));
        nid->szTip[sizeof(nid->szTip) / sizeof(nid->szTip[0]) - 1] = 0;
    }
}

NuiTrayIcon* nui_wsi_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8) {
    if (!owner || !owner->hwnd) return NULL;
    NuiTrayIcon* t = (NuiTrayIcon*)calloc(1, sizeof(NuiTrayIcon));
    if (!t) return NULL;
    t->icon = icon_from_image(icon, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    t->nid.cbSize = sizeof(t->nid);
    t->nid.hWnd = (HWND)owner->hwnd;
    t->nid.uID = (UINT)id;
    t->nid.uFlags = NIF_MESSAGE | NIF_TIP | (t->icon ? NIF_ICON : 0);
    t->nid.uCallbackMessage = NUI__WSI_WM_TRAY;
    t->nid.hIcon = t->icon ? t->icon : LoadIconW(NULL, IDI_APPLICATION);
    t->nid.uFlags |= NIF_ICON;
    tray_tip(&t->nid, tooltip_utf8);
    if (!tray_notify(NIM_ADD, &t->nid)) {
        if (t->icon) DestroyIcon(t->icon);
        free(t);
        return NULL;
    }
    t->next = trays;
    trays = t;
    return t;
}

void nui_wsi_set_tray_icon(NuiTrayIcon* t, NuiImage* icon) {
    if (!t) return;
    HICON h = icon_from_image(icon, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    if (!h) return;
    t->nid.hIcon = h;
    t->nid.uFlags = NIF_ICON;
    tray_notify(NIM_MODIFY, &t->nid);
    if (t->icon) DestroyIcon(t->icon);
    t->icon = h;
}

void nui_wsi_set_tray_tooltip(NuiTrayIcon* t, const char* tooltip_utf8) {
    if (!t) return;
    tray_tip(&t->nid, tooltip_utf8);
    t->nid.uFlags = NIF_TIP;
    tray_notify(NIM_MODIFY, &t->nid);
}

void nui_wsi_destroy_tray_icon(NuiTrayIcon* t) {
    if (!t) return;
    for (struct NuiTrayIcon** p = &trays; *p; p = &(*p)->next) {
        if (*p == t) { *p = t->next; break; }
    }
    tray_notify(NIM_DELETE, &t->nid);
    if (t->icon) DestroyIcon(t->icon);
    free(t->menu);
    free(t);
}

int nui_wsi_set_tray_menu(NuiTrayIcon* t, const NuiMenuItem* items, int count) {
    if (!t) return 0;
    if (!items || count <= 0) { items = NULL; count = 0; }
    NuiMenuItem* copy = items ? nui__wsi_menu_copy(items, count) : NULL;
    if (items && !copy) return 0;
    free(t->menu);
    t->menu = copy;
    t->menu_n = count;
    return 1;
}

int nui__wsi_win32_tray_menu(NuiWindow* win, int id, int* item) {
    if (!win) return 0;
    struct NuiTrayIcon* t = trays;
    while (t && !(t->nid.hWnd == (HWND)win->hwnd && t->nid.uID == (UINT)id)) t = t->next;
    if (!t || t->menu_n <= 0) return 0;
    // The menu runs its own message loop: a message handled there could
    // replace this one or destroy the icon, so it works on a copy.
    int n = t->menu_n;
    NuiMenuItem* menu = nui__wsi_menu_copy(t->menu, n);
    if (!menu) return 1;
    int r = nui__wsi_popup_menu(win, menu, n, 1);
    if (r >= 0 && r < n) *item = menu[r].id;
    free(menu);
    return r >= 0 && r < n ? 2 : 1;
}

/* ---- popup menu -------------------------------------------------------------- */

static nui__wsi_popup_hook popup_hook = NULL;

void nui__wsi_set_popup_hook(nui__wsi_popup_hook hook) { popup_hook = hook; }

// label as menu text: '&' doubled if literal (a single one is a mnemonic).
static wchar_t* menu_text(const char* label, int literal) {
    wchar_t* w = utf8_to_wide_alloc(label);
    if (!w || !literal || !wcschr(w, L'&')) return w;
    wchar_t* out = (wchar_t*)malloc((wcslen(w) * 2 + 1) * sizeof(wchar_t));
    if (out) {
        wchar_t* o = out;
        for (const wchar_t* p = w; *p; p++) {
            if (*p == L'&') *o++ = L'&';
            *o++ = *p;
        }
        *o = 0;
    }
    free(w);
    return out;
}

int nui_wsi_show_popup_menu(NuiWindow* owner, const char** items, int count) {
    if (!items || count <= 0) return -1;
    NuiMenuItem* m = (NuiMenuItem*)calloc((size_t)count, sizeof(NuiMenuItem));
    if (!m) return -1;
    for (int i = 0; i < count; i++) m[i].label = items[i];
    int r = nui__wsi_popup_menu(owner, m, count, 0);
    free(m);
    return r;
}

int nui__wsi_popup_menu(NuiWindow* owner, const NuiMenuItem* items, int count, int literal) {
    if (!owner || !owner->hwnd || !items || count <= 0) return -1;
    HMENU menu = CreatePopupMenu();
    if (!menu) return -1;
    for (int i = 0; i < count; i++) {
        if (!items[i].label || !items[i].label[0]) {
            AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
            continue;
        }
        wchar_t* w = menu_text(items[i].label, literal);
        UINT flags = MF_STRING;
        if (items[i].flags & NUI_WSI_MENU_DISABLED) flags |= MF_GRAYED;
        if (items[i].flags & NUI_WSI_MENU_CHECKED) flags |= MF_CHECKED;
        AppendMenuW(menu, flags, (UINT_PTR)(i + 1), w ? w : L"?");
        free(w);
    }
    if (popup_hook) {
        int r = popup_hook(menu, items, count);
        DestroyMenu(menu);
        return r;
    }
    POINT pt;
    GetCursorPos(&pt);
    HWND hwnd = (HWND)owner->hwnd;
    // Required so the menu closes when clicking elsewhere (tray menus).
    SetForegroundWindow(hwnd);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    return cmd > 0 ? cmd - 1 : -1;
}

void nui_wsi_set_dark_title(NuiWindow* win, int dark) {
    if (!win || !win->hwnd) return;
    typedef HRESULT (WINAPI *SetAttributeFn)(HWND, DWORD, LPCVOID, DWORD);
    static SetAttributeFn fn = NULL;
    static int looked = 0;
    if (!looked) {
        looked = 1;
        HMODULE m = LoadLibraryA("dwmapi.dll");
        if (m) fn = (SetAttributeFn)(void*)GetProcAddress(m, "DwmSetWindowAttribute");
    }
    BOOL on = dark != 0;
    // DWMWA_USE_IMMERSIVE_DARK_MODE: 20, and 19 before Windows 10 2004.
    if (fn && FAILED(fn((HWND)win->hwnd, 20, &on, sizeof(on)))) fn((HWND)win->hwnd, 19, &on, sizeof(on));
}

// ITaskbarList3 by hand (its C declarations are not in every SDK for C).
typedef struct NuiTaskbar NuiTaskbar;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(NuiTaskbar*, REFIID, void**);
    ULONG (WINAPI *AddRef)(NuiTaskbar*);
    ULONG (WINAPI *Release)(NuiTaskbar*);
    HRESULT (WINAPI *HrInit)(NuiTaskbar*);
    void* tabs[5]; // AddTab, DeleteTab, ActivateTab, SetActiveAlt, MarkFullscreenWindow
    HRESULT (WINAPI *SetProgressValue)(NuiTaskbar*, HWND, ULONGLONG, ULONGLONG);
    HRESULT (WINAPI *SetProgressState)(NuiTaskbar*, HWND, int);
} NuiTaskbarVtbl;
struct NuiTaskbar { const NuiTaskbarVtbl* vt; };

void nui_wsi_set_taskbar_progress(NuiWindow* win, float value) {
    static const GUID clsid = { 0x56FDF344, 0xFD6D, 0x11d0, { 0x95, 0x8A, 0x00, 0x60, 0x97, 0xC9, 0xA0, 0x90 } };
    static const GUID iid = { 0xEA1AFB91, 0x9E28, 0x4B86, { 0x90, 0xE9, 0x9E, 0x9F, 0x8A, 0x5E, 0xEF, 0xAF } };
    static NuiTaskbar* bar = NULL;
    static int looked = 0;
    if (!win || !win->hwnd) return;
    if (!looked) {
        looked = 1;
        CoInitialize(NULL);
        if (FAILED(CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &iid, (void**)&bar)) || FAILED(bar->vt->HrInit(bar))) bar = NULL;
    }
    if (!bar) return;
    if (value < 0) { bar->vt->SetProgressState(bar, (HWND)win->hwnd, 0); return; }
    if (value > 1) value = 1;
    bar->vt->SetProgressValue(bar, (HWND)win->hwnd, (ULONGLONG)(value * 1000), 1000);
}

void nui_wsi_get_mouse_position(NuiWindow* win, int* sx, int* sy, int* wx, int* wy) {
    POINT pt = { 0, 0 };
    GetCursorPos(&pt);
    if (sx) *sx = pt.x;
    if (sy) *sy = pt.y;
    if (win && win->hwnd) ScreenToClient((HWND)win->hwnd, &pt);
    if (wx) *wx = pt.x;
    if (wy) *wy = pt.y;
}

// ---------------------------------------------------------------------------
// Single instance: a named mutex claims app_id; the first instance publishes
// its window handle in a small named file mapping; later instances send it a
// WM_COPYDATA (dwData = NUI__INSTANCE_MAGIC), which the window procedure
// turns into NUI_EVT_TYPE_INSTANCE_MESSAGE.

static HANDLE nui__instance_mutex = NULL;
static HANDLE nui__instance_map = NULL;

// "Local\nui_<kind>_<app_id>", or 0 if app_id is empty or has other
// characters than letters, digits, '.', '-', '_'.
static int nui__instance_name(char* out, size_t cap, const char* kind, const char* app_id) {
    if (!app_id || !*app_id) return 0;
    for (const char* c = app_id; *c; c++) {
        char ch = *c;
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_';
        if (!ok) return 0;
    }
    int n = snprintf(out, cap, "Local\\nui_%s_%s", kind, app_id);
    return n > 0 && (size_t)n < cap;
}

int nui_wsi_accept_files(NuiWindow* win, int accept) {
    if (!win || !win->hwnd) return 0;
    DragAcceptFiles((HWND)win->hwnd, accept != 0);
    return 1;
}

int nui_wsi_claim_instance(const char* app_id) {
    char name[256];
    if (!nui__instance_name(name, sizeof(name), "instance", app_id)) return -1;
    HANDLE m = CreateMutexA(NULL, FALSE, name);
    if (!m) return -1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(m);
        return 0;
    }
    nui__instance_mutex = m; // held until the process exits
    return 1;
}

int nui_wsi_register_instance_window(NuiWindow* win, const char* app_id) {
    char name[256];
    if (!win || !win->hwnd || !nui__instance_name(name, sizeof(name), "window", app_id)) return 0;
    HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(unsigned long long), name);
    if (!map) return 0;
    unsigned long long* slot = (unsigned long long*)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, sizeof(unsigned long long));
    if (!slot) { CloseHandle(map); return 0; }
    *slot = (unsigned long long)(uintptr_t)win->hwnd;
    UnmapViewOfFile(slot);
    if (nui__instance_map) CloseHandle(nui__instance_map);
    nui__instance_map = map; // kept open so the mapping lives as long as we do
    return 1;
}

int nui_wsi_send_to_instance(const char* app_id, const char* message, int timeout_ms) {
    char name[256];
    if (!nui__instance_name(name, sizeof(name), "window", app_id)) return 0;
    HANDLE map = OpenFileMappingA(FILE_MAP_READ, FALSE, name);
    if (!map) return 0;
    unsigned long long* slot = (unsigned long long*)MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(unsigned long long));
    HWND hwnd = slot ? (HWND)(uintptr_t)*slot : NULL;
    if (slot) UnmapViewOfFile(slot);
    CloseHandle(map);
    if (!hwnd || !IsWindow(hwnd)) return 0;
    // Let the receiving process take the foreground when it handles this.
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid) AllowSetForegroundWindow(pid);
    COPYDATASTRUCT cds;
    cds.dwData = NUI__INSTANCE_MAGIC;
    cds.cbData = message ? (DWORD)strlen(message) : 0;
    cds.lpData = (PVOID)(message ? message : "");
    DWORD_PTR result = 0;
    LRESULT ok = SendMessageTimeoutA(hwnd, WM_COPYDATA, 0, (LPARAM)&cds, SMTO_ABORTIFHUNG, (UINT)(timeout_ms > 0 ? timeout_ms : 1000), &result);
    return ok && result ? 1 : 0;
}

#include <shlobj.h>
char* nui_wsi_show_open_dir_dialog(NuiWindow* parent, const char* title) {
    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = (parent && parent->hwnd) ? (HWND)parent->hwnd : NULL;
    wchar_t* wtitle = title ? utf8_to_wide_alloc(title) : NULL;
    bi.lpszTitle = wtitle ? wtitle : L"Select Folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    free(wtitle);
    if (!pidl) return NULL;
    wchar_t wpath[MAX_PATH] = { 0 };
    char* out = NULL;
    if (SHGetPathFromIDListW(pidl, wpath)) {
        int cap = (int)wcslen(wpath) * 4 + 1;
        out = (char*)malloc((size_t)cap);
        if (out) nui_wsi_wide_to_utf8(wpath, out, cap);
    }
    CoTaskMemFree(pidl);
    return out;
}

int nui_wsi_open_url(const char* url_or_path) {
    // Refuse anything the active policy does not allow (default: safe web
    // schemes only). ShellExecuteW would otherwise run executables, .lnk/.bat
    // files, UNC paths and file:// URLs. See nui_wsi_set_open_url_policy.
    if (!nui_wsi_open_url_allowed(url_or_path)) return 0;
    wchar_t* w = utf8_to_wide_alloc(url_or_path);
    if (!w) return 0;
    HINSTANCE r = ShellExecuteW(NULL, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    free(w);
    return (INT_PTR)r > 32 ? 1 : 0;
}

char* nui_wsi_get_config_dir(const char* app_name) {
    // getenv("APPDATA") returns the ANSI code page, so a user folder with
    // non-ASCII characters (C:\Users\Jose\AppData\Roaming) came back with a
    // lone 0xE9 byte or a '?', breaking the UTF-8 contract (LNG-P-10). Read it
    // as wide and convert to UTF-8, then build the path on the heap so a long
    // app_name is not silently truncated (the old fixed 1280-byte buffer did).
    const wchar_t* wappdata = _wgetenv(L"APPDATA");
    if (!wappdata || !wappdata[0]) return NULL;
    char* appdata = wide_to_utf8_alloc(wappdata);
    if (!appdata) return NULL;
    if (!(app_name && *app_name)) return appdata;   // base dir, already heap UTF-8
    size_t need = strlen(appdata) + 1 + strlen(app_name) + 1; // "<appdata>\<app>\0"
    char* res = (char*)malloc(need);
    if (res) snprintf(res, need, "%s\\%s", appdata, app_name);
    free(appdata);
    return res;
}

#endif // _WIN32
