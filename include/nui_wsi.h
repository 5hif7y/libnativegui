#ifndef NUI_WSI_H
#define NUI_WSI_H

/* nui_wsi: window system integration. Windows and their backbuffer, size
 * and DPI, cursors, clipboard, tray icon, native popup menus, dialogs,
 * timers, processes, mouse position. Part of nui.h; Win32
 * (src/nui_wsi_win32*.c) and X11 (src/nui_wsi_x11*.c).
 *
 * Colors are 0xAARRGGBB. Text is UTF-8 unless a parameter is wchar_t.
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
// Borderless OS fullscreen: the window covers the whole monitor it is on,
// with no caption or resize frame, hiding the taskbar (on Win32 a true
// full-screen window). The style, size and position before going fullscreen
// are saved and restored when fullscreen is turned off, so a caller can use
// it as a toggle. Calling it with the state it is already in does nothing.
// (Win32: full. X11: EWMH _NET_WM_STATE_FULLSCREEN, honored by EWMH-aware
// window managers.) nui_wsi_is_fullscreen returns the current state (0/1).
void nui_wsi_set_fullscreen(NuiWindow* win, int fullscreen);
int nui_wsi_is_fullscreen(NuiWindow* win);
void nui_wsi_get_window_size(NuiWindow* win, int* width, int* height);
void nui_wsi_set_window_title(NuiWindow* win, const char* title);

// Backbuffer: the window's pixels (width * height, row by row), drawn with
// nui_gfx.h or directly, shown by nui_wsi_present.
uint32_t* nui_wsi_get_backbuffer(NuiWindow* win, int* width, int* height);
void nui_wsi_present(NuiWindow* win);

// Dialogs
int nui_wsi_show_message_box(NuiWindow* parent, const char* title, const wchar_t* text, const wchar_t** buttons, int num_buttons);
int nui_wsi_show_message_box_utf8(NuiWindow* parent, const char* title, const char* text, const char** buttons, int num_buttons);
char* nui_wsi_show_open_file_dialog(NuiWindow* parent, const char* title, const char* filter);
char* nui_wsi_show_save_file_dialog(NuiWindow* parent, const char* title, const char* filter);
char* nui_wsi_show_open_dir_dialog(NuiWindow* parent, const char* title);

// Printing
//
// Print pages rendered to pixel buffers through the native print path: the
// caller draws each page to an ARGB buffer (0xAARRGGBB, the window
// backbuffer format) with nui_gfx, and this sends it to the printer. On
// Win32 that is the system print dialog (or a chosen device) plus a GDI
// print DC (StartDoc/StartPage/StretchDIBits/EndPage/EndDoc); each page
// image is scaled into the printable area keeping its aspect ratio
// (centered). (X11: not implemented yet; the functions return 0.)
//
// Typical use:
//   NuiPrintJob job;
//   if (nui_wsi_print_begin_dialog(win, &job))        // user picked a printer
//       nui_wsi_print_run(&job, "My Document", NULL, my_page_cb, my_ctx);

// One page the callback hands back: an ARGB (0xAARRGGBB) image, `width` *
// `height` pixels, the top row first. The pixels are only read during the
// callback's print_run call and may be freed afterwards.
typedef struct NuiPrintPage {
    const uint32_t* pixels;
    int width;
    int height;
} NuiPrintPage;

// A print job after nui_wsi_print_begin_*: the selected device's geometry,
// for the caller to size its page images. Fields are read-only; the two
// trailing pointers are private. All sizes are in device pixels.
typedef struct NuiPrintJob {
    int ok;                 // 1 when a device was selected
    int dpi_x, dpi_y;       // device resolution, dots per inch
    int page_px_w, page_px_h;           // full physical page
    int printable_px_w, printable_px_h; // printable area (what gets drawn)
    int margin_px_x, margin_px_y;       // printable-area origin on the page
    void* _hdc;             // private (HDC)
    void* _reserved;        // private
} NuiPrintJob;

// Fill *page for page `index` (0-based) and return 1 to print it, or return
// 0 to end the document (no page at `index`). Called for 0, 1, 2, ... in
// order. `user` is the pointer passed to nui_wsi_print_run.
typedef int (*NuiPrintPageCb)(int index, NuiPrintPage* page, void* user);

// Show the system print dialog, owned by `win`. Returns 1 and fills `job`
// for nui_wsi_print_run when the user chooses to print, 0 if cancelled or on
// error (then `job` must not be run or cancelled).
int nui_wsi_print_begin_dialog(NuiWindow* win, NuiPrintJob* job);

// Select a printer without any dialog: the default printer when `device` is
// NULL or "", otherwise the printer named `device` (UTF-8, as the OS lists
// it, e.g. "Microsoft Print to PDF"). Returns 1 and fills `job`, 0 on error.
// For headless use and tests.
int nui_wsi_print_begin_device(const char* device, NuiPrintJob* job);

// Print the pages `page_cb` returns, then release `job`. `job_name` titles
// the spool job (NULL/"" => a default). `output_file` (UTF-8, may be NULL)
// names a file for a printer that prints to a file (e.g. "Microsoft Print to
// PDF"), so the job runs with no further UI; NULL uses the device's normal
// destination. Returns 1 if the whole document printed. The job is released
// (its DC freed) either way; do not reuse it.
int nui_wsi_print_run(NuiPrintJob* job, const char* job_name,
                      const char* output_file, NuiPrintPageCb page_cb, void* user);

// Release a job from nui_wsi_print_begin_* without printing. Safe on a
// zeroed job and after nui_wsi_print_run (which releases it itself).
void nui_wsi_print_cancel(NuiPrintJob* job);

// Character Conversion Helpers
int nui_wsi_utf8_to_wide(const char* utf8, wchar_t* wide, int max_wide_chars);
int nui_wsi_wide_to_utf8(const wchar_t* wide, char* utf8, int max_utf8_bytes);

// Process Spawning & I/O
// spawn_process starts a program found with nui_wsi_search_path, without
// arguments (a shell, for example), with its input and output connected to
// the caller: a pseudo terminal on POSIX (so it also echoes what is written),
// pipes and no console window on Win32. NULL if it cannot start.
// read_process does not block: the bytes read, 0 if there is nothing yet,
// -1 once the program has ended and its output is drained. write_process
// returns the bytes written or -1. close_process ends the program if it is
// still running, waits for it and frees proc.
typedef struct NuiProcess NuiProcess;
NuiProcess* nui_wsi_spawn_process(const char* shell_command);
int nui_wsi_read_process(NuiProcess* proc, char* buffer, int max_len);
int nui_wsi_write_process(NuiProcess* proc, const char* buffer, int len);
void nui_wsi_close_process(NuiProcess* proc);

// Full path of an executable: filename itself if it contains a path
// separator, else the first match on PATH (Win32: also with ".exe").
// Free it with nui_wsi_free. NULL if not found, or for NULL / "".
char* nui_wsi_search_path(const char* filename);

// Images, for the window and tray icons below (the struct and its
// functions are in nui_gfx.h).
typedef struct NuiImage NuiImage;

// Memory returned by the library (clipboard text): free it with
// nui_wsi_free so the allocator always matches (callers from other
// languages cannot rely on sharing the C runtime).
void nui_wsi_free(void* ptr);

// Repeating timer: a NUI_EVT_TYPE_TIMER with this id every interval_ms (an
// id already in use is restarted). Returns 1 on success.
int nui_wsi_set_timer(NuiWindow* win, int id, int interval_ms);
void nui_wsi_kill_timer(NuiWindow* win, int id);

// Clipboard (UTF-8). nui_wsi_get_clipboard_text returns NULL if empty; free
// with nui_wsi_free.
int nui_wsi_set_clipboard_text(NuiWindow* win, const char* utf8);
// Text with formatting: an HTML fragment (UTF-8, without <html> or <body>),
// for programs that take it, and the same as plain text for the others.
// Win32: "HTML Format" and CF_UNICODETEXT; X11: text/html and the text targets.
int nui_wsi_set_clipboard_html(NuiWindow* win, const char* html, const char* utf8);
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

// High DPI. Call nui_wsi_enable_high_dpi once, before creating windows, to
// get a real-pixel backbuffer on scaled displays (otherwise the OS
// bitmap-scales the window). nui_wsi_get_dpi_scale is 1.0 at 96 DPI.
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
// Dark or light title bar. Win32: DWM (Windows 10 1809 and later, else nothing);
// X11: a hint to the window manager (_GTK_THEME_VARIANT).
void nui_wsi_set_dark_title(NuiWindow* win, int dark);
// Progress on the taskbar button: 0..1, or < 0 to take it away. Win32 only
// (ITaskbarList3); nothing elsewhere.
void nui_wsi_set_taskbar_progress(NuiWindow* win, float value);
// Milliseconds from an arbitrary monotonic origin.
uint64_t nui_wsi_get_ticks(void);

// System tray / notification-area icon owned by win. Clicks arrive as
// NUI_EVT_TYPE_TRAY with this id. Returns NULL where unsupported. X11: a
// StatusNotifierItem over D-Bus when the session bus has an
// org.kde.StatusNotifierWatcher (libdbus-1 is loaded at run time), else an
// XEmbed tray icon; NULL when there is neither. $NUI_X11_TRAY = "sni" or
// "xembed" allows only that one. A StatusNotifierItem has no double click
// of its own: two activations within 400 ms give DOUBLE_CLICK, as on XEmbed.
typedef struct NuiTrayIcon NuiTrayIcon;
NuiTrayIcon* nui_wsi_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8);
void nui_wsi_set_tray_icon(NuiTrayIcon* tray, NuiImage* icon);
void nui_wsi_set_tray_tooltip(NuiTrayIcon* tray, const char* tooltip_utf8);
void nui_wsi_destroy_tray_icon(NuiTrayIcon* tray);

// Menu of a tray icon, opened by a right click. The icon keeps it and the
// library (or, over D-Bus, the panel) shows it; choosing an item gives a
// NUI_EVT_TYPE_TRAY event with action NUI_EVT_TRAY_MENU, tray.id = the icon
// and tray.item = NuiMenuItem.id. Closing it without choosing gives no event.
typedef struct NuiMenuItem {
    int id;            // reported in tray.item; any value, the library only copies it
    const char* label; // UTF-8, shown as is ('&' and '_' are plain characters);
                       // NULL or "" = separator, as in nui_wsi_show_popup_menu
    int flags;         // NUI_WSI_MENU_*; 0 = enabled, unchecked
} NuiMenuItem;
#define NUI_WSI_MENU_DISABLED 1 // greyed, cannot be chosen
#define NUI_WSI_MENU_CHECKED  2 // with a check mark
// Sets or replaces the whole menu (items is copied); items NULL or
// count <= 0 removes it. To change one label or check mark, call it again
// with the full menu. Returns 1, or 0 when tray is NULL or out of memory
// (the old menu stays).
//
// With a menu, a right click opens it and NUI_EVT_TRAY_RIGHT_CLICK is NOT
// sent any more; left and double clicks do not change. Without one nothing
// changes: a right click is a RIGHT_CLICK event.
//   Win32: the native popup menu, at the pointer.
//   X11, XEmbed tray: the popup of nui_wsi_show_popup_menu, at the pointer.
//   X11, StatusNotifierItem: the menu is exported as com.canonical.dbusmenu
//   (the item's "Menu" property) and the panel draws it. xfce4-panel needs
//   this: it never sends a right click to the application. A panel that
//   calls the item's ContextMenu method instead gets our popup, as on XEmbed.
//   Some panels read "Menu" once, when the icon appears: set the first menu
//   right after nui_wsi_create_tray_icon, before the next nui_evt_* call.
//   GNOME's AppIndicator extension opens the menu on a left click too.
// While Win32 or X11 popups are open, the nui_evt_wait / nui_evt_poll call
// that opened them does not return, as nui_wsi_show_popup_menu; a menu drawn
// by the panel blocks nothing.
int nui_wsi_set_tray_menu(NuiTrayIcon* tray, const NuiMenuItem* items, int count);

// Native popup menu at the pointer (e.g. to answer a tray RIGHT_CLICK; for
// a tray icon prefer nui_wsi_set_tray_menu, which works on every panel). items are
// UTF-8 labels; an empty string "" is a separator. Blocks until closed and
// returns the chosen index, or -1 (always -1 where unsupported).
int nui_wsi_show_popup_menu(NuiWindow* owner, const char** items, int count);

// nui_wsi_show_save_file_dialog that adds default_ext ("png" or ".png"; NULL or ""
// = none, as nui_wsi_show_save_file_dialog) to a chosen name without an extension,
// before the overwrite question, which is then about the final name.
// Win32: the system dialog's own rule (OPENFILENAME.lpstrDefExt), which
// also adds it after an extension Windows does not know ("v1.2" ->
// "v1.2.png"; "notes.txt" is kept). X11: added when the file name has no
// '.' after its leading dots ("notes" and ".notes" get it; "notes.txt",
// "v1.2" and "notes." are kept as typed).
char* nui_wsi_show_save_file_dialog_ex(NuiWindow* parent, const char* title, const char* filter, const char* default_ext);

// Single instance (extension). app_id names the application (letters,
// digits, '.', '-', '_'; per user session).
// nui_wsi_claim_instance: 1 if this process is the first one with app_id
// (it keeps the claim until it exits), 0 if another process holds it, -1
// on error (e.g. no X display: callers should then just run as a normal
// instance). On X11 a "session" is the display.
int nui_wsi_claim_instance(const char* app_id);
// In the first instance: `win` receives what later instances send, as
// NUI_EVT_TYPE_INSTANCE_MESSAGE events. Returns 1 on success.
int nui_wsi_register_instance_window(NuiWindow* win, const char* app_id);
// In a later instance: delivers `message` (UTF-8, may be "" or NULL) to the
// first instance's window and lets it come to the front (it should call
// nui_wsi_focus_window when the event arrives). Waits at most timeout_ms.
// Returns 1 if delivered, 0 if no instance window is registered or it did
// not answer, -1 where unsupported.
int nui_wsi_send_to_instance(const char* app_id, const char* message, int timeout_ms);

// Lets files be dropped on win from file managers (accept != 0) or not. They
// arrive as one NUI_EVT_TYPE_DROP_FILES. Win32: WM_DROPFILES; X11: XDND
// (text/uri-list; what is not a local file is left out). Returns 1 on success.
int nui_wsi_accept_files(NuiWindow* win, int accept);

// Opens a URL or local file/folder path with the OS default handler
// (xdg-open on POSIX, ShellExecuteW on Win32). Returns 1 on launch success.
int nui_wsi_open_url(const char* url_or_path);

// Returns a heap-allocated UTF-8 path (free with nui_wsi_free) for per-user
// application config (POSIX: $XDG_CONFIG_HOME/<app> or $HOME/.config/<app>;
// Win32: %APPDATA%\<app>). If app_name is NULL or "", returns the base dir.
char* nui_wsi_get_config_dir(const char* app_name);


#ifdef __cplusplus
}
#endif

#endif // NUI_WSI_H
