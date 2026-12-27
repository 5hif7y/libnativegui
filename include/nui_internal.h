#ifndef NUI_INTERNAL_H
#define NUI_INTERNAL_H

#include <stdlib.h>
#include <string.h>
#include "nui.h"

// Define NuiWindow internally to be shared by backends
struct NuiWindow {
    uint32_t* backbuffer;
    int width;
    int height;

#ifdef _WIN32
    void* hwnd; // HWND
    void* hdc;  // HDC
    void* hbitmap; // HBITMAP for double buffering/blitting
    void* old_bitmap;
    void* mem_dc;
    void* icon_big;   // HICON set by nui_wsi_set_window_icon (owned)
    void* icon_small;
    void* cursor;     // HCURSOR shown over the client area (shared, not owned)
    // nui_wsi_set_fullscreen: the window style/placement before going
    // borderless fullscreen, to restore it on the way out. Valid while
    // is_fullscreen != 0. fs_placement holds a WINDOWPLACEMENT (44 bytes).
    long fs_style;
    long fs_exstyle;
    unsigned char fs_placement[64];
#else
    void* dpy;      // Display*
    unsigned long win; // Window
    void* gc;       // GC
    void* ximage;   // XImage*
    void* xic;      // XIC of the input method (NULL without one)
    void* shm_info; // XShmSegmentInfo* when use_shm != 0
    int use_shm;    // 1 if ximage/backbuffer is backed by MIT-SHM
#endif

    // Extensions (feat/portmaster-ui)
    int clip_set;                  // 0 = whole window
    int clip_x, clip_y, clip_w, clip_h;
    int wheel_mode;                // NUI_EVT_WHEEL_AS_KEYS / NUI_EVT_WHEEL_EVENTS
    int min_w, min_h;              // nui_wsi_set_min_window_size (client size)
    int is_fullscreen;             // nui_wsi_set_fullscreen state (0/1)
    volatile long wakeup_pending;  // a nui_evt_wakeup is on its way (atomic access only)
};

// Tray menus (nui_wsi_set_tray_menu). Copy of items in one block (labels
// included, separators as ""): free() releases it. NULL if out of memory.
static inline NuiMenuItem* nui__wsi_menu_copy(const NuiMenuItem* items, int count) {
    size_t bytes = (size_t)count * sizeof(NuiMenuItem);
    for (int i = 0; i < count; i++) bytes += (items[i].label ? strlen(items[i].label) : 0) + 1;
    NuiMenuItem* copy = (NuiMenuItem*)malloc(bytes);
    if (!copy) return NULL;
    char* text = (char*)(copy + count);
    for (int i = 0; i < count; i++) {
        const char* label = items[i].label ? items[i].label : "";
        size_t n = strlen(label) + 1;
        memcpy(text, label, n);
        copy[i] = items[i];
        copy[i].label = text;
        text += n;
    }
    return copy;
}
// Shows items at the pointer and blocks; returns the chosen index or -1.
// literal: '&' in a label is a plain character (Win32 makes it a mnemonic
// otherwise, as nui_wsi_show_popup_menu always did; no effect on X11).
int nui__wsi_popup_menu(NuiWindow* owner, const NuiMenuItem* items, int count, int literal);
// Tests, to check a tray menu without showing one: replaces the part of
// nui__wsi_popup_menu that shows the menu (NULL = the real one). native is
// the filled HMENU on Win32, NULL on X11; returns the index to choose or -1.
typedef int (*nui__wsi_popup_hook)(void* native, const NuiMenuItem* items, int count);
void nui__wsi_set_popup_hook(nui__wsi_popup_hook hook);

#ifndef _WIN32
// X11: queues an event (ev.window must be set), e.g. from a modal loop.
void nui__wsi_x11_push_event(NuiEvent ev);
// X11: the NuiWindow of an X window, NULL if it is not one of ours.
NuiWindow* nui__wsi_x11_find_window(unsigned long xid);
// X11: extension hooks get every X event first (an XEvent*); returning 1
// consumes it. Used by the clipboard and the tray icon (nui_wsi_x11_ext.c).
typedef int (*nui__wsi_x11_event_hook)(void* xevent);
void nui__wsi_x11_add_event_hook(nui__wsi_x11_event_hook hook);
// X11: other fd sources of the event loop (the StatusNotifierItem tray's
// D-Bus connections, nui_wsi_x11_sni.c). dispatch is called on every pass
// of nui_evt_wait / nui_evt_poll before the queue is read (it may queue
// events with nui__wsi_x11_push_event and must not block); fds writes up
// to max fds to wait on for reading and returns how many.
typedef int (*nui__wsi_x11_source_fds)(int* fds, int max);
typedef void (*nui__wsi_x11_source_dispatch)(void);
void nui__wsi_x11_add_source(nui__wsi_x11_source_fds fds, nui__wsi_x11_source_dispatch dispatch);
// X11: opens the tray menus asked for by a right click (XEmbed) or by
// ContextMenu (D-Bus) since the last call. Runs from the event loop after
// the X events and the sources: a menu is a modal loop, which must not nest
// in process_xevent or in a libdbus dispatch.
void nui__wsi_x11_tray_dispatch(void);
// X11: StatusNotifierItem tray icon (nui_wsi_x11_sni.c), used by the tray
// functions in nui_wsi_x11_ext.c. create returns NULL when libdbus-1 cannot
// be loaded, there is no session bus, no org.kde.StatusNotifierWatcher, the
// registration fails, or (need_host != 0) the watcher has no host.
typedef struct NuiSniItem NuiSniItem;
NuiSniItem* nui__wsi_x11_sni_create(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8, int need_host);
void nui__wsi_x11_sni_set_icon(NuiSniItem* item, NuiImage* icon);
void nui__wsi_x11_sni_set_tooltip(NuiSniItem* item, const char* tooltip_utf8);
void nui__wsi_x11_sni_destroy(NuiSniItem* item);
// Exports items as the item's com.canonical.dbusmenu (count 0: no menu).
// The item keeps the pointer; the caller frees the previous items after the
// call and these after the next one (or after destroy).
int nui__wsi_x11_sni_set_menu(NuiSniItem* item, const NuiMenuItem* items, int count);
// Returns 1 once for each ContextMenu call received since the last one,
// while the item has a menu.
int nui__wsi_x11_sni_take_context_menu(NuiSniItem* item);
#endif

#ifdef _WIN32
// Private window messages of the Win32 backend (WM_APP + n).
#define NUI__WSI_WM_USER_EVENT (0x8000 + 1)
#define NUI__WSI_WM_TRAY       (0x8000 + 2)
// COPYDATASTRUCT.dwData of a nui_wsi_send_to_instance message ("NUI1").
#define NUI__INSTANCE_MAGIC    0x3149554Eu
// Tray icon id of win got a right click: shows its menu. Returns 0 if it
// has no menu, 1 if the menu was closed, 2 if an item was chosen (*item =
// its id). (nui_wsi_win32_ext.c, called by the window procedure)
int nui__wsi_win32_tray_menu(NuiWindow* win, int id, int* item);
// Tests: replaces Shell_NotifyIconW, so no icon reaches the notification
// area. data is the NOTIFYICONDATAW; returns nonzero for success. NULL = real.
typedef int (*nui__wsi_win32_notify_hook)(unsigned long message, void* data);
void nui__wsi_win32_set_notify_hook(nui__wsi_win32_notify_hook hook);
#endif

// Effective drawing bounds [x1, x2) x [y1, y2): the window, intersected
// with the clip rectangle when one is set. Returns 0 if empty.
static inline int nui__gfx_draw_bounds(const NuiWindow* win, int* x1, int* y1, int* x2, int* y2) {
    int bx1 = 0, by1 = 0, bx2 = win->width, by2 = win->height;
    if (win->clip_set) {
        if (win->clip_x > bx1) bx1 = win->clip_x;
        if (win->clip_y > by1) by1 = win->clip_y;
        if (win->clip_x + win->clip_w < bx2) bx2 = win->clip_x + win->clip_w;
        if (win->clip_y + win->clip_h < by2) by2 = win->clip_y + win->clip_h;
    }
    *x1 = bx1; *y1 = by1; *x2 = bx2; *y2 = by2;
    return bx1 < bx2 && by1 < by2;
}

// Blends src (0xAARRGGBB, alpha scaled by cov/255) over *dst; the result
// is opaque (the backbuffer has no meaningful alpha).
static inline void nui__gfx_blend_pixel(uint32_t* dst, uint32_t src, unsigned cov) {
    unsigned a = ((src >> 24) & 0xFF) * cov / 255;
    if (a == 0) return;
    if (a >= 255) { *dst = 0xFF000000u | (src & 0x00FFFFFFu); return; }
    uint32_t d = *dst;
    unsigned ia = 255 - a;
    unsigned r = (((src >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * ia) / 255;
    unsigned g = (((src >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * ia) / 255;
    unsigned b = ((src & 0xFF) * a + (d & 0xFF) * ia) / 255;
    *dst = 0xFF000000u | (r << 16) | (g << 8) | b;
}

// Native event source of the platform backend (nui_wsi_win32.c / nui_wsi_x11.c),
// bypassing nui_evt_set_backend; the public nui_evt_* calls
// (nui_evt_backend.c) dispatch to these or to the installed backend. wake is
// an extra OS wait object (Win32 HANDLE, POSIX fd) that also ends a wait, or
// NUI__EVT_NO_WAKE: when it fires the wait returns 0 with NUI_EVT_TYPE_NONE.
// Without windows the X11 wait returns at once unless a wake object is given.
#define NUI__EVT_NO_WAKE ((intptr_t)-1)
int nui__evt_native_poll_event(NuiEvent* event);
int nui__evt_native_wait_event(NuiEvent* event);
int nui__evt_native_wait_event_timeout(NuiEvent* event, int timeout_ms, intptr_t wake);

// Pen data (nui_evt_get_pointer, nui_evt_backend.c). The native queues keep
// a NuiEvtPointer next to each mouse event and pass it here when they pop
// the event (NULL for any other event). nui__evt_pointer_mouse fills a
// plain mouse: pressure 0.5 if buttons_held, else 0.
void nui__evt_set_pointer(const NuiEvtPointer* p);
void nui__evt_pointer_mouse(NuiEvtPointer* p, int buttons_held);

#ifdef _WIN32
// Win32 pen input (nui_wsi_win32.c). WM_POINTERDOWN / UPDATE / UP of a pen
// or a touch hand their GetPointerPenInfo / GetPointerTouchInfo data to
// nui__wsi_win32_pen_sample, then go to DefWindowProc, which sends the
// mouse messages; those whose GetMessageExtraInfo carries the pen signature
// (0xFF5157xx) take the last sample. Arguments as in POINTER_PEN_INFO:
// pointer_type PT_PEN (3) or PT_TOUCH (2); pen_flags PEN_FLAG_* (inverted /
// eraser -> NUI_EVT_POINTER_ERASER); pen_mask PEN_MASK_* (pressure 1, tilt
// x 4, tilt y 8); pressure 0..1024; tilt in degrees.
void nui__wsi_win32_pen_sample(uint32_t pointer_type, uint32_t pen_flags, uint32_t pen_mask,
                               uint32_t pressure, int32_t tilt_x, int32_t tilt_y);
// Tests: with enable, the mouse messages see value instead of
// GetMessageExtraInfo() (SendMessage cannot set it).
void nui__wsi_win32_test_extra_info(int enable, intptr_t value);
#else
// X11 pen input (nui_wsi_x11_pen.c): XInput 2 raw events of pen devices
// (libXi opened at run time). The core ButtonPress / MotionNotify handlers
// ask nui__wsi_x11_pen_lookup for a pen sample with their timestamp.
void nui__wsi_x11_pen_open(void* dpy);   // with the display; no-op without XI2
void nui__wsi_x11_pen_close(void);       // before XCloseDisplay
// -1: built without XInput 2 headers; 0: libXi or the server extension is
// missing; 1: listening.
int nui__wsi_x11_pen_state(void);
// Fills *out with the pen state if the last pen raw event has this time.
int nui__wsi_x11_pen_lookup(unsigned long time, NuiEvtPointer* out);
// Valuator mapping: pressure (v - min) / (max - min) clamped to 0..1; tilt
// in degrees: v itself when [min, max] lies within -90..90 (the wacom and
// libinput drivers report degrees, -64..63 / -64..64), else [min, max]
// mapped linearly onto -90..90.
float nui__wsi_x11_pen_pressure(double v, double min, double max);
float nui__wsi_x11_pen_tilt(double v, double min, double max);
// Device table (also for tests). axis 0 = pressure, 1 = tilt x, 2 = tilt y;
// a missing axis has min >= max. Kind from the name and touch: TOUCH if
// touch, ERASER if the name has "eraser", PEN if it has a pressure axis or
// "stylus" / "pen" in the name; touchpads ("touchpad", "trackpad") and
// anything else are not pens and return 0 (not added).
int nui__wsi_x11_pen_add_device(int deviceid, const char* name, int touch,
                                const double min[3], const double max[3], const double value[3]);
void nui__wsi_x11_pen_clear_devices(void);
// A raw event of deviceid at time: values[i] is set where present bit i is.
void nui__wsi_x11_pen_raw(int deviceid, unsigned long time, unsigned present, const double values[3]);
#endif

// nui_wsi_show_save_file_dialog_ex where the system dialog does not do it (X11):
// appends "." ext to path when its file name (the last component) has no
// extension. ext may start with '.'; NULL or "" = nothing to do. As in
// Python's splitext, leading dots of the name do not start an extension
// (".config" has none) and a trailing dot does ("notes." keeps its name).
// Returns 1 if appended, 0 if left as it is, -1 if the result would not fit
// in cap bytes (path unchanged).
static inline int nui__wsi_append_default_ext(char* path, size_t cap, const char* ext) {
    if (!path || !ext) return 0;
    while (*ext == '.') ext++;
    if (!*ext) return 0;
    size_t len = 0, name = 0;
    for (; path[len]; len++) {
        if (path[len] == '/') name = len + 1;
#ifdef _WIN32
        if (path[len] == '\\' || path[len] == ':') name = len + 1;
#endif
    }
    size_t i = name;
    while (path[i] == '.') i++;
    if (!path[i]) return 0; // no file name: "", "dir/", ".."
    for (; path[i]; i++)
        if (path[i] == '.') return 0;
    size_t ext_len = 0;
    while (ext[ext_len]) ext_len++;
    if (len + 1 + ext_len + 1 > cap) return -1;
    path[len] = '.';
    for (size_t k = 0; k <= ext_len; k++) path[len + 1 + k] = ext[k];
    return 1;
}

// Text backends (nui_gfx_draw.c). nui_gfx_load_font* use stb_truetype, or FreeType in a
// library built with NATIVEGUI_FREETYPE (stb_truetype again for data that
// FreeType cannot open). Lets tests compare both in one program.
#define NUI__GFX_TEXT_STB       1
#define NUI__GFX_TEXT_FREETYPE  2
#define NUI__GFX_TEXT_HARFBUZZ  4  // FreeType text shaped with HarfBuzz
int nui__gfx_text_backends(void);           // NUI__GFX_TEXT_* bits built into the library
int nui__gfx_font_backend(NuiFont* font);   // NUI__GFX_TEXT_STB, or NUI__GFX_TEXT_FREETYPE [| NUI__GFX_TEXT_HARFBUZZ]
// nui_gfx_load_font_from_memory with backend 0 (the default, as above), NUI__GFX_TEXT_STB
// or NUI__GFX_TEXT_FREETYPE (NULL if not built in or FreeType cannot open it).
NuiFont* nui__gfx_load_font_from_memory_with(const unsigned char* data, int len, float font_size, int backend);


#endif // NUI_INTERNAL_H
