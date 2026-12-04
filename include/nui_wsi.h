#ifndef NUI_WSI_H
#define NUI_WSI_H

/* nui_wsi: window system integration. Windows and their backbuffer, size
 * and DPI, cursors, clipboard, tray icon, native popup menus, dialogs,
 * timers, processes, mouse position. Part of nui.h.
 */

#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NuiWindow NuiWindow;

// Window Lifecycle
NuiWindow* nui_wsi_create_window(const char* title, int width, int height);
void nui_wsi_destroy_window(NuiWindow* win);
void nui_wsi_show_window(NuiWindow* win, int show);
void nui_wsi_get_window_size(NuiWindow* win, int* width, int* height);
void nui_wsi_set_window_title(NuiWindow* win, const char* title);

// Drawing Interface
uint32_t* nui_wsi_get_backbuffer(NuiWindow* win, int* width, int* height);
void nui_wsi_present(NuiWindow* win);

// Dialogs
int nui_wsi_show_message_box(NuiWindow* parent, const char* title, const wchar_t* text, const wchar_t** buttons, int num_buttons);
char* nui_wsi_show_open_file_dialog(NuiWindow* parent, const char* title, const char* filter);
char* nui_wsi_show_save_file_dialog(NuiWindow* parent, const char* title, const char* filter);

// Character Conversion Helpers
int nui_wsi_utf8_to_wide(const char* utf8, wchar_t* wide, int max_wide_chars);
int nui_wsi_wide_to_utf8(const wchar_t* wide, char* utf8, int max_utf8_bytes);

// Process Spawning & I/O
typedef struct NuiProcess NuiProcess;
NuiProcess* nui_wsi_spawn_process(const char* shell_command);
int nui_wsi_read_process(NuiProcess* proc, char* buffer, int max_len);
int nui_wsi_write_process(NuiProcess* proc, const char* buffer, int len);
void nui_wsi_close_process(NuiProcess* proc);

// File search helper
char* nui_wsi_search_path(const char* filename);

// Image Support
typedef struct NuiImage NuiImage;

/* ------------------------------------------------------------------------
 * Extensions (branch feat/portmaster-ui). Everything below is additive: the
 * existing API and event stream are unchanged unless a program opts in.
 * Colors are 0xAARRGGBB; the plain drawing calls above ignore the alpha
 * byte, the *Blend / rounded calls below honour it (0xFF = opaque).
 * ---------------------------------------------------------------------- */

// Memory returned by the library (clipboard text): free it with nui_wsi_free so
// the allocator always matches (callers from other languages cannot rely
// on sharing the C runtime).
void nui_wsi_free(void* ptr);

// Repeating timer: a NUI_EVT_TYPE_TIMER with this id every interval_ms (an id
// already in use is restarted). Returns 1 on success.
int nui_wsi_set_timer(NuiWindow* win, int id, int interval_ms);
void nui_wsi_kill_timer(NuiWindow* win, int id);

// Clipboard (UTF-8). nui_wsi_get_clipboard_text returns NULL if empty; free with nui_wsi_free.
int nui_wsi_set_clipboard_text(NuiWindow* win, const char* utf8);
char* nui_wsi_get_clipboard_text(NuiWindow* win);

// Mouse cursor shown over the client area.
typedef enum {
    NUI_WSI_CURSOR_ARROW = 0,
    NUI_WSI_CURSOR_HAND,
    NUI_WSI_CURSOR_IBEAM,
    NUI_WSI_CURSOR_SIZE_WE,
    NUI_WSI_CURSOR_SIZE_NS,
    NUI_WSI_CURSOR_WAIT,
    NUI_WSI_CURSOR_CROSSHAIR
} NuiCursor;
void nui_wsi_set_cursor(NuiWindow* win, NuiCursor cursor);

// High DPI. Call nui_wsi_enable_high_dpi once, before creating windows, to get a
// real-pixel backbuffer on scaled displays (otherwise the OS bitmap-scales
// the window). nui_wsi_get_dpi_scale is 1.0 at 96 DPI.
void nui_wsi_enable_high_dpi(void);
float nui_wsi_get_dpi_scale(NuiWindow* win);

// Window extras.
void nui_wsi_set_window_icon(NuiWindow* win, NuiImage* icon);
void nui_wsi_set_min_window_size(NuiWindow* win, int min_w, int min_h);
void nui_wsi_focus_window(NuiWindow* win);   // restore if minimised, bring to front
// Mouse position on the screen (sx, sy) and relative to win's client area
// (wx, wy; equal to the screen position if win is NULL). Any pointer may be NULL.
void nui_wsi_get_mouse_position(NuiWindow* win, int* sx, int* sy, int* wx, int* wy);
int  nui_wsi_is_window_visible(NuiWindow* win);
// Requests a NUI_EVT_TYPE_WINDOW_EXPOSE soon (e.g. after state changed).
void nui_wsi_request_redraw(NuiWindow* win);
// Milliseconds from an arbitrary monotonic origin.
uint64_t nui_wsi_get_ticks(void);

// System tray / notification-area icon owned by win. Clicks arrive as
// NUI_EVT_TYPE_TRAY with this id. Returns NULL where unsupported (X11: when no
// XEmbed system tray manager is running).
typedef struct NuiTrayIcon NuiTrayIcon;
NuiTrayIcon* nui_wsi_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8);
void nui_wsi_set_tray_icon(NuiTrayIcon* tray, NuiImage* icon);
void nui_wsi_set_tray_tooltip(NuiTrayIcon* tray, const char* tooltip_utf8);
void nui_wsi_destroy_tray_icon(NuiTrayIcon* tray);

// Native popup menu at the pointer (e.g. for the tray icon). items are
// UTF-8 labels; an empty string "" is a separator. Blocks until closed and
// returns the chosen index, or -1 (always -1 where unsupported).
int nui_wsi_show_popup_menu(NuiWindow* owner, const char** items, int count);

#ifdef __cplusplus
}
#endif

#endif // NUI_WSI_H
