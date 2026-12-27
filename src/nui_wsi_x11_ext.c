// X11 side of the extensions (feat/portmaster-ui): cursor, DPI, clipboard
// (CLIPBOARD selection), tray icon (XEmbed system tray), window icon/min
// size/focus/visibility/redraw. The event-loop parts (user events, timers,
// wheel, focus, double clicks, input method) live in nui_wsi_x11.c; the popup
// menu and the dialogs in nui_wsi_x11_dialogs.c.
#ifndef _WIN32

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/Xresource.h>
#include <X11/cursorfont.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "nui_internal.h"

/* ---- cursor ------------------------------------------------------------------- */

void nui_wsi_set_cursor(NuiWindow* win, NuiCursor cursor) {
    if (!win || !win->dpy) return;
    Display* dpy = (Display*)win->dpy;
    unsigned shape = XC_left_ptr;
    switch (cursor) {
        case NUI_WSI_CURSOR_HAND:      shape = XC_hand2; break;
        case NUI_WSI_CURSOR_IBEAM:     shape = XC_xterm; break;
        case NUI_WSI_CURSOR_SIZE_WE:   shape = XC_sb_h_double_arrow; break;
        case NUI_WSI_CURSOR_SIZE_NS:   shape = XC_sb_v_double_arrow; break;
        case NUI_WSI_CURSOR_WAIT:      shape = XC_watch; break;
        case NUI_WSI_CURSOR_CROSSHAIR: shape = XC_crosshair; break;
        default:                  shape = XC_left_ptr; break;
    }
    // Font cursors are cached per shape for the life of the display.
    static Cursor cache[XC_num_glyphs];
    static Display* cache_dpy = NULL;
    if (cache_dpy != dpy) { memset(cache, 0, sizeof(cache)); cache_dpy = dpy; }
    if (!cache[shape]) cache[shape] = XCreateFontCursor(dpy, shape);
    XDefineCursor(dpy, (Window)win->win, cache[shape]);
    XFlush(dpy);
}

/* ---- DPI ------------------------------------------------------------------------ */

void nui_wsi_enable_high_dpi(void) {
    // X11 has no per-process scaling: the backbuffer is always in real pixels.
}

float nui_wsi_get_dpi_scale(NuiWindow* win) {
    if (!win || !win->dpy) return 1.0f;
    Display* dpy = (Display*)win->dpy;
    float scale = 1.0f;
    char* rms = XResourceManagerString(dpy); // owned by Xlib
    if (rms) {
        XrmInitialize();
        XrmDatabase db = XrmGetStringDatabase(rms);
        if (db) {
            char* type = NULL;
            XrmValue value;
            if (XrmGetResource(db, "Xft.dpi", "Xft.Dpi", &type, &value) && value.addr) {
                float dpi = (float)atof(value.addr);
                if (dpi > 0) scale = dpi / 96.0f;
            }
            XrmDestroyDatabase(db);
        }
    }
    return scale;
}

/* ---- clipboard ---------------------------------------------------------------- *
 * CLIPBOARD selection. Set: we own the selection and serve SelectionRequest
 * from the event loop (TARGETS, UTF8_STRING, STRING, TEXT); text larger than
 * one X request is refused (no outgoing INCR). Get: our own text directly,
 * else XConvertSelection to UTF8_STRING (then STRING) and wait for the
 * owner (2 s for the first answer, 3 s between INCR chunks),
 * reading INCR transfers. Other events stay queued. */

static char* clip_text = NULL;       // what we serve while we own CLIPBOARD
static char* clip_html = NULL;       // the same as HTML, or NULL
static Window clip_window = 0;
static Atom a_clipboard, a_utf8, a_targets, a_text, a_incr, a_gw_clip, a_html;

static void clip_atoms(Display* d) {
    if (a_clipboard) return;
    a_clipboard = XInternAtom(d, "CLIPBOARD", False);
    a_utf8      = XInternAtom(d, "UTF8_STRING", False);
    a_targets   = XInternAtom(d, "TARGETS", False);
    a_text      = XInternAtom(d, "TEXT", False);
    a_incr      = XInternAtom(d, "INCR", False);
    a_gw_clip   = XInternAtom(d, "GW_CLIPBOARD", False);
    a_html      = XInternAtom(d, "text/html", False);
}

static int clip_hook(XEvent* xev) {
    if (xev->type == SelectionClear) {
        if (xev->xselectionclear.window == clip_window && xev->xselectionclear.selection == a_clipboard) {
            free(clip_text);
            free(clip_html);
            clip_text = clip_html = NULL;
            clip_window = 0;
        }
        return xev->xselectionclear.window == clip_window || xev->xselectionclear.selection == a_clipboard;
    }
    if (xev->type != SelectionRequest) return 0;
    XSelectionRequestEvent* rq = &xev->xselectionrequest;
    XSelectionEvent reply;
    memset(&reply, 0, sizeof(reply));
    reply.type = SelectionNotify;
    reply.display = rq->display;
    reply.requestor = rq->requestor;
    reply.selection = rq->selection;
    reply.target = rq->target;
    reply.time = rq->time;
    reply.property = None;
    Atom prop = rq->property != None ? rq->property : rq->target; // obsolete clients
    if (rq->selection == a_clipboard && clip_text) {
        size_t len = strlen(clip_text);
        long max_bytes = XMaxRequestSize(rq->display) * 4 - 256;
        if (rq->target == a_targets) {
            Atom targets[5] = { a_targets, a_utf8, XA_STRING, a_text, a_html };
            XChangeProperty(rq->display, rq->requestor, prop, XA_ATOM, 32, PropModeReplace,
                            (unsigned char*)targets, clip_html ? 5 : 4);
            reply.property = prop;
        } else if (rq->target == a_html && clip_html && (long)strlen(clip_html) <= max_bytes) {
            XChangeProperty(rq->display, rq->requestor, prop, a_html, 8, PropModeReplace,
                            (unsigned char*)clip_html, (int)strlen(clip_html));
            reply.property = prop;
        } else if ((rq->target == a_utf8 || rq->target == XA_STRING || rq->target == a_text) &&
                   (long)len <= max_bytes) {
            XChangeProperty(rq->display, rq->requestor, prop, rq->target == XA_STRING ? XA_STRING : a_utf8,
                            8, PropModeReplace, (unsigned char*)clip_text, (int)len);
            reply.property = prop;
        }
    }
    XSendEvent(rq->display, rq->requestor, False, NoEventMask, (XEvent*)&reply);
    XFlush(rq->display);
    return 1;
}

int nui_wsi_set_clipboard_text(NuiWindow* win, const char* utf8) {
    if (!win || !win->dpy || !utf8) return 0;
    Display* d = (Display*)win->dpy;
    clip_atoms(d);
    nui__wsi_x11_add_event_hook((nui__wsi_x11_event_hook)clip_hook);
    char* copy = strdup(utf8);
    if (!copy) return 0;
    free(clip_text);
    free(clip_html);
    clip_html = NULL;
    clip_text = copy;
    clip_window = (Window)win->win;
    XSetSelectionOwner(d, a_clipboard, clip_window, CurrentTime);
    XFlush(d);
    if (XGetSelectionOwner(d, a_clipboard) != clip_window) {
        free(clip_text);
        clip_text = NULL;
        clip_window = 0;
        return 0;
    }
    return 1;
}

// Waits (up to deadline) for an event of type on window w, leaving the
// rest queued. Returns 1 and fills out on success.
static int wait_typed(Display* d, Window w, int type, XEvent* out, uint64_t deadline) {
    for (;;) {
        if (XCheckTypedWindowEvent(d, w, type, out)) return 1;
        uint64_t now = nui_wsi_get_ticks();
        if (now >= deadline) return 0;
        int fd = ConnectionNumber(d);
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        uint64_t left = deadline - now;
        struct timeval tv = { (time_t)(left / 1000), (suseconds_t)((left % 1000) * 1000) };
        XFlush(d);
        select(fd + 1, &fds, NULL, NULL, &tv);
    }
}

// Reads (and deletes) property prop of w: plain or INCR. malloc'd, NUL-terminated.
static char* read_selection_property(Display* d, Window w, Atom prop, uint64_t deadline) {
    Atom type;
    int format;
    unsigned long n, after;
    unsigned char* data = NULL;
    if (XGetWindowProperty(d, w, prop, 0, 0x7fffffff, True, AnyPropertyType,
                           &type, &format, &n, &after, &data) != Success) return NULL;
    if (type == a_incr) {
        // INCR: the owner sends chunks; each PropertyNotify(NewValue) is one,
        // a zero-length chunk ends it. Deleting the property asks for more.
        deadline = nui_wsi_get_ticks() + 3000;
        if (data) XFree(data);
        size_t cap = 4096, len = 0;
        char* out = (char*)malloc(cap);
        if (!out) return NULL;
        XFlush(d);
        for (;;) {
            XEvent pe;
            do {
                if (!wait_typed(d, w, PropertyNotify, &pe, deadline)) { free(out); return NULL; }
            } while (pe.xproperty.atom != prop || pe.xproperty.state != PropertyNewValue);
            unsigned char* chunk = NULL;
            if (XGetWindowProperty(d, w, prop, 0, 0x7fffffff, True, AnyPropertyType,
                                   &type, &format, &n, &after, &chunk) != Success) { free(out); return NULL; }
            // A stale NewValue (e.g. the INCR announcement itself, already
            // deleted) reads as no property: not the end, keep waiting. The
            // end is an existing, empty chunk.
            if (type == None) { if (chunk) XFree(chunk); continue; }
            size_t bytes = (size_t)n * (size_t)(format / 8);
            if (bytes == 0) { if (chunk) XFree(chunk); break; }
            if (len + bytes + 1 > cap) {
                while (len + bytes + 1 > cap) cap *= 2;
                char* grown = (char*)realloc(out, cap);
                if (!grown) { free(out); XFree(chunk); return NULL; }
                out = grown;
            }
            memcpy(out + len, chunk, bytes);
            len += bytes;
            deadline = nui_wsi_get_ticks() + 3000; // progress: the next chunk gets its own 3 s
            XFree(chunk);
            XFlush(d);
        }
        out[len] = 0;
        return out;
    }
    if (!data) return NULL;
    size_t bytes = (size_t)n * (size_t)(format / 8);
    char* out = (char*)malloc(bytes + 1);
    if (out) { memcpy(out, data, bytes); out[bytes] = 0; }
    XFree(data);
    return out;
}

int nui_wsi_set_clipboard_html(NuiWindow* win, const char* html, const char* utf8) {
    if (!html || !nui_wsi_set_clipboard_text(win, utf8 ? utf8 : "")) return 0;
    // (without a declared charset, some programs take Latin-1)
    static const char head[] = "<meta http-equiv=\"content-type\" content=\"text/html; charset=utf-8\">";
    size_t n = strlen(html);
    clip_html = (char*)malloc(sizeof(head) + n);
    if (!clip_html) return 0;
    memcpy(clip_html, head, sizeof(head) - 1);
    memcpy(clip_html + sizeof(head) - 1, html, n + 1);
    return 1;
}

char* nui_wsi_get_clipboard_text(NuiWindow* win) {
    if (!win || !win->dpy) return NULL;
    Display* d = (Display*)win->dpy;
    clip_atoms(d);
    nui__wsi_x11_add_event_hook((nui__wsi_x11_event_hook)clip_hook);
    Window owner = XGetSelectionOwner(d, a_clipboard);
    if (owner == None) return NULL;
    if (clip_text && owner == clip_window) return strdup(clip_text);
    Window w = (Window)win->win;
    // ICCCM leaves timeouts to the client; owners can be slow programs.
    uint64_t deadline = nui_wsi_get_ticks() + 2000;
    Atom targets[2] = { a_utf8, XA_STRING };
    for (int i = 0; i < 2; i++) {
        XDeleteProperty(d, w, a_gw_clip);
        XConvertSelection(d, a_clipboard, targets[i], a_gw_clip, w, CurrentTime);
        XEvent ev;
        if (!wait_typed(d, w, SelectionNotify, &ev, deadline)) return NULL;
        if (ev.xselection.property == None) continue; // owner can't: try STRING
        char* text = read_selection_property(d, w, a_gw_clip, deadline);
        if (!text) return NULL;
        if (targets[i] == XA_STRING) {
            // STRING is Latin-1: convert to UTF-8.
            size_t n = strlen(text);
            char* u = (char*)malloc(n * 2 + 1);
            if (!u) { free(text); return NULL; }
            size_t j = 0;
            for (size_t k = 0; k < n; k++) {
                unsigned char ch = (unsigned char)text[k];
                if (ch < 0x80) u[j++] = (char)ch;
                else { u[j++] = (char)(0xC0 | (ch >> 6)); u[j++] = (char)(0x80 | (ch & 0x3F)); }
            }
            u[j] = 0;
            free(text);
            text = u;
        }
        return text;
    }
    return NULL;
}

/* ---- tray icon (StatusNotifierItem, else XEmbed system tray) --------------------- *
 * Order: a StatusNotifierItem over D-Bus (nui_wsi_x11_sni.c) when the
 * session bus has an org.kde.StatusNotifierWatcher with a host (KDE, GNOME
 * with the AppIndicator extension, most current panels); else the XEmbed
 * tray below; else a StatusNotifierItem for a watcher that has no host yet;
 * else NULL. $NUI_X11_TRAY = "xembed" or "sni" allows only that one.
 *
 * XEmbed: freedesktop "System Tray Protocol": the tray manager owns the selection
 * _NET_SYSTEM_TRAY_S<screen>; the icon is a small window we ask it to dock
 * (SYSTEM_TRAY_REQUEST_DOCK) and that it reparents. We draw the icon scaled
 * to the size the tray gives us, pixels with alpha >= 50% over the tray's
 * background (ParentRelative). Without a tray manager (GNOME without the
 * AppIndicator extension, WSLg) nor a StatusNotifierWatcher: NULL, as
 * documented. Clicks become NUI_EVT_TYPE_TRAY on the owner:
 * left release = CLICK (DOUBLE_CLICK when it is the second within 400 ms),
 * right release = RIGHT_CLICK. The tooltip goes to the window's WM_NAME.
 *
 * Menu (nui_wsi_set_tray_menu): a right release (XEmbed) or a ContextMenu
 * call (SNI) only marks the icon; nui__wsi_x11_tray_dispatch, from the event
 * loop, opens the popup and queues NUI_EVT_TRAY_MENU. */

struct NuiTrayIcon {
    NuiSniItem* sni;    // StatusNotifierItem; the XEmbed fields below are unused then
    NuiWindow* owner;
    Display* dpy;
    Window w;
    int id;
    int size_w, size_h;
    uint32_t* pixels; int img_w, img_h; // copy of the icon (ARGB)
    uint64_t last_click;
    NuiMenuItem* menu;  // nui_wsi_set_tray_menu (one block, nui__wsi_menu_copy)
    int menu_n;
    int menu_asked;     // a right click asked for the menu
    struct NuiTrayIcon* next;
};

static struct NuiTrayIcon* trays = NULL;

static void tray_draw(struct NuiTrayIcon* t) {
    if (!t->pixels || t->size_w <= 0 || t->size_h <= 0) return;
    Display* d = t->dpy;
    int scr = DefaultScreen(d);
    int W = t->size_w, H = t->size_h;
    // Square icon, centred.
    int side = W < H ? W : H;
    int ox = (W - side) / 2, oy = (H - side) / 2;
    uint32_t* buf = (uint32_t*)calloc((size_t)W * H, sizeof(uint32_t));
    unsigned char* mask_bits = (unsigned char*)calloc((size_t)((W + 7) / 8) * H, 1);
    if (!buf || !mask_bits) { free(buf); free(mask_bits); return; }
    for (int y = 0; y < side; y++) {
        int sy = y * t->img_h / side;
        for (int x = 0; x < side; x++) {
            int sx = x * t->img_w / side;
            uint32_t p = t->pixels[sy * t->img_w + sx];
            if ((p >> 24) >= 0x80) {
                buf[(oy + y) * W + ox + x] = p & 0x00FFFFFF;
                mask_bits[(oy + y) * ((W + 7) / 8) + (ox + x) / 8] |= (unsigned char)(1 << ((ox + x) % 8));
            }
        }
    }
    XClearWindow(d, t->w); // ParentRelative: the tray's own background
    Pixmap mask = XCreateBitmapFromData(d, t->w, (char*)mask_bits, (unsigned)W, (unsigned)H);
    GC gc = XCreateGC(d, t->w, 0, NULL);
    XSetClipMask(d, gc, mask);
    XImage* img = XCreateImage(d, DefaultVisual(d, scr), (unsigned)DefaultDepth(d, scr), ZPixmap, 0,
                               (char*)buf, (unsigned)W, (unsigned)H, 32, 0);
    if (img) {
        XPutImage(d, t->w, gc, img, 0, 0, 0, 0, (unsigned)W, (unsigned)H);
        img->data = NULL; // buf is freed below
        XDestroyImage(img);
    }
    XFreeGC(d, gc);
    XFreePixmap(d, mask);
    free(buf);
    free(mask_bits);
    XFlush(d);
}

static int tray_hook(XEvent* xev) {
    for (struct NuiTrayIcon* t = trays; t; t = t->next) {
        if (t->sni || xev->xany.window != t->w) continue;
        switch (xev->type) {
            case Expose:
                if (xev->xexpose.count == 0) tray_draw(t);
                break;
            case ConfigureNotify:
                if (xev->xconfigure.width != t->size_w || xev->xconfigure.height != t->size_h) {
                    t->size_w = xev->xconfigure.width;
                    t->size_h = xev->xconfigure.height;
                    tray_draw(t);
                }
                break;
            case ButtonRelease: {
                int action = 0;
                if (xev->xbutton.button == 1) {
                    uint64_t now = nui_wsi_get_ticks();
                    action = (t->last_click && now - t->last_click <= 400) ? NUI_EVT_TRAY_DOUBLE_CLICK : NUI_EVT_TRAY_CLICK;
                    t->last_click = action == NUI_EVT_TRAY_DOUBLE_CLICK ? 0 : now;
                } else if (xev->xbutton.button == 3) {
                    if (t->menu_n > 0) t->menu_asked = 1;
                    else action = NUI_EVT_TRAY_RIGHT_CLICK;
                }
                if (action) {
                    NuiEvent ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = NUI_EVT_TYPE_TRAY;
                    ev.window = t->owner;
                    ev.tray.id = t->id;
                    ev.tray.action = action;
                    nui__wsi_x11_push_event(ev);
                }
                break;
            }
            default:
                break;
        }
        return 1;
    }
    return 0;
}

static void tray_set_pixels(struct NuiTrayIcon* t, NuiImage* icon) {
    free(t->pixels);
    t->pixels = NULL;
    if (!icon || !icon->pixels || icon->w <= 0 || icon->h <= 0) return;
    size_t n = (size_t)icon->w * icon->h;
    t->pixels = (uint32_t*)malloc(n * sizeof(uint32_t));
    if (!t->pixels) return;
    memcpy(t->pixels, icon->pixels, n * sizeof(uint32_t));
    t->img_w = icon->w;
    t->img_h = icon->h;
}

static NuiTrayIcon* sni_tray(NuiSniItem* sni, NuiWindow* owner, int id) {
    if (!sni) return NULL;
    struct NuiTrayIcon* t = (struct NuiTrayIcon*)calloc(1, sizeof(*t));
    if (!t) { nui__wsi_x11_sni_destroy(sni); return NULL; }
    t->sni = sni;
    t->owner = owner;
    t->id = id;
    t->next = trays;
    trays = t;
    return t;
}

static NuiTrayIcon* xembed_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8);

NuiTrayIcon* nui_wsi_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8) {
    if (!owner || !owner->dpy) return NULL;
    const char* only = getenv("NUI_X11_TRAY");
    int sni_ok = !only || strcmp(only, "xembed") != 0;
    int xembed_ok = !only || strcmp(only, "sni") != 0;
    NuiTrayIcon* t = NULL;
    if (sni_ok) t = sni_tray(nui__wsi_x11_sni_create(owner, id, icon, tooltip_utf8, 1), owner, id);
    if (!t && xembed_ok) t = xembed_create_tray_icon(owner, id, icon, tooltip_utf8);
    if (!t && sni_ok) t = sni_tray(nui__wsi_x11_sni_create(owner, id, icon, tooltip_utf8, 0), owner, id);
    return t;
}

static NuiTrayIcon* xembed_create_tray_icon(NuiWindow* owner, int id, NuiImage* icon, const char* tooltip_utf8) {
    Display* d = (Display*)owner->dpy;
    int scr = DefaultScreen(d);
    char sel_name[64];
    snprintf(sel_name, sizeof(sel_name), "_NET_SYSTEM_TRAY_S%d", scr);
    Window manager = XGetSelectionOwner(d, XInternAtom(d, sel_name, False));
    if (manager == None) return NULL; // no tray on this desktop

    struct NuiTrayIcon* t = (struct NuiTrayIcon*)calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->owner = owner;
    t->dpy = d;
    t->id = id;
    t->size_w = t->size_h = 22;
    tray_set_pixels(t, icon);

    XSetWindowAttributes wa;
    memset(&wa, 0, sizeof(wa));
    wa.background_pixmap = ParentRelative;
    wa.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | StructureNotifyMask;
    t->w = XCreateWindow(d, RootWindow(d, scr), 0, 0, (unsigned)t->size_w, (unsigned)t->size_h, 0,
                         CopyFromParent, InputOutput, CopyFromParent, CWBackPixmap | CWEventMask, &wa);
    // _XEMBED_INFO: protocol version 0, flags XEMBED_MAPPED.
    long info[2] = { 0, 1 };
    Atom xembed_info = XInternAtom(d, "_XEMBED_INFO", False);
    XChangeProperty(d, t->w, xembed_info, xembed_info, 32, PropModeReplace, (unsigned char*)info, 2);
    if (tooltip_utf8) {
        Xutf8SetWMProperties(d, t->w, tooltip_utf8, tooltip_utf8, NULL, 0, NULL, NULL, NULL);
    }
    t->next = trays;
    trays = t;
    nui__wsi_x11_add_event_hook((nui__wsi_x11_event_hook)tray_hook);

    XEvent e;
    memset(&e, 0, sizeof(e));
    e.xclient.type = ClientMessage;
    e.xclient.window = manager;
    e.xclient.message_type = XInternAtom(d, "_NET_SYSTEM_TRAY_OPCODE", False);
    e.xclient.format = 32;
    e.xclient.data.l[0] = CurrentTime;
    e.xclient.data.l[1] = 0; // SYSTEM_TRAY_REQUEST_DOCK
    e.xclient.data.l[2] = (long)t->w;
    XSendEvent(d, manager, False, NoEventMask, &e);
    XFlush(d);
    return t;
}

void nui_wsi_set_tray_icon(NuiTrayIcon* tray, NuiImage* icon) {
    if (!tray) return;
    if (tray->sni) { nui__wsi_x11_sni_set_icon(tray->sni, icon); return; }
    tray_set_pixels(tray, icon);
    tray_draw(tray);
}

void nui_wsi_set_tray_tooltip(NuiTrayIcon* tray, const char* tooltip_utf8) {
    if (!tray || !tooltip_utf8) return;
    if (tray->sni) { nui__wsi_x11_sni_set_tooltip(tray->sni, tooltip_utf8); return; }
    Xutf8SetWMProperties(tray->dpy, tray->w, tooltip_utf8, tooltip_utf8, NULL, 0, NULL, NULL, NULL);
    XFlush(tray->dpy);
}

void nui_wsi_destroy_tray_icon(NuiTrayIcon* tray) {
    if (!tray) return;
    for (struct NuiTrayIcon** p = &trays; *p; p = &(*p)->next) {
        if (*p == tray) { *p = tray->next; break; }
    }
    if (tray->sni) {
        nui__wsi_x11_sni_destroy(tray->sni);
    } else {
        XDestroyWindow(tray->dpy, tray->w);
        XFlush(tray->dpy);
    }
    free(tray->pixels);
    free(tray->menu);
    free(tray);
}

int nui_wsi_set_tray_menu(NuiTrayIcon* tray, const NuiMenuItem* items, int count) {
    if (!tray) return 0;
    if (!items || count <= 0) { items = NULL; count = 0; }
    NuiMenuItem* copy = items ? nui__wsi_menu_copy(items, count) : NULL;
    if (items && !copy) return 0;
    if (tray->sni && !nui__wsi_x11_sni_set_menu(tray->sni, copy, count)) { free(copy); return 0; }
    free(tray->menu);
    tray->menu = copy;
    tray->menu_n = count;
    return 1;
}

void nui__wsi_x11_tray_dispatch(void) {
    // The popup's modal loop comes back here through the event loop.
    static int busy = 0;
    if (busy) return;
    for (struct NuiTrayIcon* t = trays; t; t = t->next) {
        if (t->sni && nui__wsi_x11_sni_take_context_menu(t->sni)) t->menu_asked = 1;
        if (!t->menu_asked) continue;
        t->menu_asked = 0;
        if (t->menu_n <= 0) continue;
        busy = 1;
        int r = nui__wsi_popup_menu(t->owner, t->menu, t->menu_n, 1);
        busy = 0;
        if (r >= 0) {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_TRAY;
            ev.window = t->owner;
            ev.tray.id = t->id;
            ev.tray.action = NUI_EVT_TRAY_MENU;
            ev.tray.item = t->menu[r].id;
            nui__wsi_x11_push_event(ev);
        }
        // Right clicks made while it was open do not open another one.
        for (struct NuiTrayIcon* o = trays; o; o = o->next) {
            o->menu_asked = 0;
            if (o->sni) nui__wsi_x11_sni_take_context_menu(o->sni);
        }
        break;
    }
}

/* ---- window extras -------------------------------------------------------------------- */

void nui_wsi_set_window_icon(NuiWindow* win, NuiImage* icon) {
    if (!win || !win->dpy || !icon || !icon->pixels || icon->w <= 0 || icon->h <= 0) return;
    Display* dpy = (Display*)win->dpy;
    // _NET_WM_ICON: CARDINAL[] = width, height, then ARGB pixels, each as a
    // long (32 significant bits even where long is 64-bit).
    size_t n = 2 + (size_t)icon->w * icon->h;
    unsigned long* data = (unsigned long*)malloc(n * sizeof(unsigned long));
    if (!data) return;
    data[0] = (unsigned long)icon->w;
    data[1] = (unsigned long)icon->h;
    for (size_t i = 0; i < (size_t)icon->w * icon->h; i++) data[2 + i] = icon->pixels[i];
    Atom net_wm_icon = XInternAtom(dpy, "_NET_WM_ICON", False);
    XChangeProperty(dpy, (Window)win->win, net_wm_icon, XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char*)data, (int)n);
    XFlush(dpy);
    free(data);
}

void nui_wsi_set_min_window_size(NuiWindow* win, int min_w, int min_h) {
    if (!win) return;
    win->min_w = min_w;
    win->min_h = min_h;
    if (!win->dpy) return;
    XSizeHints* hints = XAllocSizeHints();
    if (!hints) return;
    hints->flags = PMinSize;
    hints->min_width = min_w;
    hints->min_height = min_h;
    XSetWMNormalHints((Display*)win->dpy, (Window)win->win, hints);
    XFree(hints);
    XFlush((Display*)win->dpy);
}

void nui_wsi_focus_window(NuiWindow* win) {
    if (!win || !win->dpy) return;
    Display* dpy = (Display*)win->dpy;
    Window w = (Window)win->win;
    XMapRaised(dpy, w);
    // Ask the window manager (EWMH _NET_ACTIVE_WINDOW, source 1 = application);
    // it also restores a minimised window.
    XEvent e;
    memset(&e, 0, sizeof(e));
    e.xclient.type = ClientMessage;
    e.xclient.window = w;
    e.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    e.xclient.format = 32;
    e.xclient.data.l[0] = 1;
    e.xclient.data.l[1] = CurrentTime;
    XSendEvent(dpy, DefaultRootWindow(dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
    // Without a window manager, set the focus directly; only legal once the
    // window is viewable (otherwise BadMatch), so not right after mapping.
    XWindowAttributes a;
    if (XGetWindowAttributes(dpy, w, &a) && a.map_state == IsViewable)
        XSetInputFocus(dpy, w, RevertToParent, CurrentTime);
    XFlush(dpy);
}

int nui_wsi_is_window_visible(NuiWindow* win) {
    if (!win || !win->dpy) return 0;
    XWindowAttributes attrs;
    if (!XGetWindowAttributes((Display*)win->dpy, (Window)win->win, &attrs)) return 0;
    return attrs.map_state == IsViewable;
}

void nui_wsi_request_redraw(NuiWindow* win) {
    if (!win || !win->dpy) return;
    // An empty-area clear with exposures = True generates an Expose event.
    XClearArea((Display*)win->dpy, (Window)win->win, 0, 0, 1, 1, True);
    XFlush((Display*)win->dpy);
}

void nui_wsi_set_dark_title(NuiWindow* win, int dark) {
    if (!win || !win->dpy) return;
    Display* d = (Display*)win->dpy;
    const char* v = dark ? "dark" : "light";
    XChangeProperty(d, (Window)win->win, XInternAtom(d, "_GTK_THEME_VARIANT", False), XInternAtom(d, "UTF8_STRING", False),
                    8, PropModeReplace, (const unsigned char*)v, (int)strlen(v));
    XFlush(d);
}
void nui_wsi_set_taskbar_progress(NuiWindow* win, float value) { (void)win; (void)value; }

void nui_wsi_get_mouse_position(NuiWindow* win, int* sx, int* sy, int* wx, int* wy) {
    int rx = 0, ry = 0, cx = 0, cy = 0;
    if (win && win->dpy) {
        Display* d = (Display*)win->dpy;
        Window root, child;
        unsigned int mask;
        if (XQueryPointer(d, (Window)win->win, &root, &child, &rx, &ry, &cx, &cy, &mask) == False) {
            cx = rx; cy = ry;
        }
    } else {
        // No window: open a short-lived connection for the screen position.
        Display* d = XOpenDisplay(NULL);
        if (d) {
            Window root, child;
            unsigned int mask;
            XQueryPointer(d, DefaultRootWindow(d), &root, &child, &rx, &ry, &cx, &cy, &mask);
            XCloseDisplay(d);
        }
        cx = rx; cy = ry;
    }
    if (sx) *sx = rx;
    if (sy) *sy = ry;
    if (wx) *wx = cx;
    if (wy) *wy = cy;
}

/* ---- dropped files (XDND) -------------------------------------------------------- *
 * freedesktop "Drag-and-Drop Protocol for the X Window System", version 5, as
 * a target: Enter names the types, each Position is answered with a Status,
 * Drop asks for the selection XdndSelection as text/uri-list, and Finished
 * tells the source how it went. */

static struct {
    Atom aware, enter, position, status, leave, drop, finished, selection, type_list, copy, uri_list, prop;
} dnd;
static Window dnd_source = None;
static int dnd_version = 0, dnd_ok = 0, dnd_x = 0, dnd_y = 0;

static void dnd_atoms(Display* d) {
    if (dnd.aware) return;
    dnd.enter     = XInternAtom(d, "XdndEnter", False);
    dnd.position  = XInternAtom(d, "XdndPosition", False);
    dnd.status    = XInternAtom(d, "XdndStatus", False);
    dnd.leave     = XInternAtom(d, "XdndLeave", False);
    dnd.drop      = XInternAtom(d, "XdndDrop", False);
    dnd.finished  = XInternAtom(d, "XdndFinished", False);
    dnd.selection = XInternAtom(d, "XdndSelection", False);
    dnd.type_list = XInternAtom(d, "XdndTypeList", False);
    dnd.copy      = XInternAtom(d, "XdndActionCopy", False);
    dnd.uri_list  = XInternAtom(d, "text/uri-list", False);
    dnd.prop      = XInternAtom(d, "NUI_DROP", False);
    dnd.aware     = XInternAtom(d, "XdndAware", False);
}

static void dnd_reply(Display* d, Window self, Atom type, long l1, long l2, long l3, long l4) {
    if (dnd_source == None) return;
    XEvent e;
    memset(&e, 0, sizeof(e));
    e.xclient.type = ClientMessage;
    e.xclient.window = dnd_source;
    e.xclient.message_type = type;
    e.xclient.format = 32;
    e.xclient.data.l[0] = (long)self;
    e.xclient.data.l[1] = l1;
    e.xclient.data.l[2] = l2;
    e.xclient.data.l[3] = l3;
    e.xclient.data.l[4] = l4;
    XSendEvent(d, dnd_source, False, NoEventMask, &e);
    XFlush(d);
}

static int hex_digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// text/uri-list (RFC 2483) to paths, in place: file: URIs of this machine,
// with their %XX. Returns how many; they are at the start of s.
static int dnd_paths(char* s) {
    char* out = s;
    int count = 0;
    while (*s) {
        char* e = s + strcspn(s, "\r\n");
        char* next = e;
        while (*next == '\r' || *next == '\n') next++;
        *e = 0;
        char* p = strncmp(s, "file://", 7) == 0 ? strchr(s + 7, '/') : strncmp(s, "file:/", 6) == 0 ? s + 5 : NULL;
        if (p) {
            while (*p) {
                int a, b;
                if (*p == '%' && (a = hex_digit(p[1])) >= 0 && (b = hex_digit(p[2])) >= 0 && a * 16 + b != 0) {
                    *out++ = (char)(a * 16 + b);
                    p += 3;
                } else *out++ = *p++;
            }
            *out++ = 0;
            count++;
        }
        s = next;
    }
    return count;
}

static int dnd_hook(XEvent* xev) {
    if (xev->type == SelectionNotify && xev->xselection.selection == dnd.selection) {
        Display* d = xev->xselection.display;
        Window w = xev->xselection.requestor;
        char* text = xev->xselection.property == None ? NULL
                   : read_selection_property(d, w, xev->xselection.property, nui_wsi_get_ticks() + 2000);
        int count = text ? dnd_paths(text) : 0;
        dnd_reply(d, w, dnd.finished, count > 0, count > 0 ? (long)dnd.copy : None, 0, 0);
        dnd_source = None;
        NuiWindow* win = nui__wsi_x11_find_window((unsigned long)w);
        if (!count || !win) { free(text); return 1; }
        NuiEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = NUI_EVT_TYPE_DROP_FILES;
        ev.window = win;
        ev.drop.paths = text;
        ev.drop.count = count;
        ev.drop.x = dnd_x;
        ev.drop.y = dnd_y;
        nui__wsi_x11_push_event(ev);
        return 1;
    }
    if (xev->type != ClientMessage || xev->xclient.format != 32) return 0;
    Display* d = xev->xclient.display;
    Window w = xev->xclient.window;
    Atom type = xev->xclient.message_type;
    long* l = xev->xclient.data.l;
    if (type == dnd.enter) {
        dnd_source = (Window)l[0];
        dnd_version = (int)((l[1] >> 24) & 0xFF);
        dnd_ok = 0;
        if (l[1] & 1) { // more than three types: in a property of the source
            Atom at;
            int format = 0;
            unsigned long n = 0, after;
            unsigned char* data = NULL;
            if (XGetWindowProperty(d, dnd_source, dnd.type_list, 0, 1024, False, XA_ATOM, &at, &format, &n, &after, &data) == Success && format == 32)
                for (unsigned long i = 0; i < n; i++) dnd_ok |= ((Atom*)data)[i] == dnd.uri_list;
            if (data) XFree(data);
        } else for (int i = 2; i < 5; i++) dnd_ok |= (Atom)l[i] == dnd.uri_list;
        return 1;
    }
    if (type == dnd.position) {
        if ((Window)l[0] != dnd_source) return 1;
        Window child;
        XTranslateCoordinates(d, DefaultRootWindow(d), w, (int)((l[2] >> 16) & 0xFFFF), (int)(l[2] & 0xFFFF), &dnd_x, &dnd_y, &child);
        dnd_reply(d, w, dnd.status, dnd_ok, 0, 0, dnd_ok ? (long)dnd.copy : None);
        return 1;
    }
    if (type == dnd.leave) { dnd_source = None; return 1; }
    if (type == dnd.drop) {
        if ((Window)l[0] != dnd_source) return 1;
        if (dnd_ok) XConvertSelection(d, dnd.selection, dnd.uri_list, dnd.prop, w, dnd_version >= 1 ? (Time)l[2] : CurrentTime);
        else { dnd_reply(d, w, dnd.finished, 0, None, 0, 0); dnd_source = None; }
        XFlush(d);
        return 1;
    }
    return 0;
}

int nui_wsi_accept_files(NuiWindow* win, int accept) {
    if (!win || !win->dpy) return 0;
    Display* d = (Display*)win->dpy;
    dnd_atoms(d);
    long version = 5;
    if (!accept) XDeleteProperty(d, (Window)win->win, dnd.aware);
    else {
        nui__wsi_x11_add_event_hook((nui__wsi_x11_event_hook)dnd_hook);
        XChangeProperty(d, (Window)win->win, dnd.aware, XA_ATOM, 32, PropModeReplace, (unsigned char*)&version, 1);
    }
    XFlush(d);
    return 1;
}

/* ---- single instance ------------------------------------------------------------- *
 * The first instance owns the selection _NUI_INSTANCE_<app_id> with a hidden
 * window on a connection of its own (it lives until the process exits). Its
 * property _NUI_INSTANCE_WINDOW names the window that receives messages. A
 * later instance leaves the text in a property of that window, sends it a
 * _NUI_INSTANCE_MESSAGE with the property's atom, and waits for the receiver
 * to delete the property, which is the acknowledgement. */

typedef struct InstClaim { struct InstClaim* next; Atom selection; Window win; } InstClaim;
static Display* inst_dpy = NULL;
static InstClaim* inst_claims = NULL;

static int inst_error = 0;
static int inst_error_handler(Display* d, XErrorEvent* e) { (void)d; (void)e; inst_error = 1; return 0; }

// The selection's name, or 0 if app_id is empty or has other characters
// than letters, digits, '.', '-', '_'.
static int inst_name(char* out, size_t cap, const char* app_id) {
    if (!app_id || !*app_id) return 0;
    for (const char* c = app_id; *c; c++) {
        char ch = *c;
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_';
        if (!ok) return 0;
    }
    int n = snprintf(out, cap, "_NUI_INSTANCE_%s", app_id);
    return n > 0 && (size_t)n < cap;
}

int nui_wsi_claim_instance(const char* app_id) {
    char name[256];
    if (!inst_name(name, sizeof(name), app_id)) return -1;
    if (!inst_dpy) {
        inst_dpy = XOpenDisplay(NULL);
        if (!inst_dpy) return -1;
        fcntl(ConnectionNumber(inst_dpy), F_SETFD, FD_CLOEXEC); // a child must not keep the claim
    }
    Display* d = inst_dpy;
    Atom sel = XInternAtom(d, name, False);
    // The grab makes the check and the claim one step for the other clients.
    XGrabServer(d);
    int first = XGetSelectionOwner(d, sel) == None;
    Window w = None;
    if (first) {
        w = XCreateSimpleWindow(d, DefaultRootWindow(d), -1, -1, 1, 1, 0, 0, 0);
        XSetSelectionOwner(d, sel, w, CurrentTime);
        first = XGetSelectionOwner(d, sel) == w;
    }
    XUngrabServer(d);
    XSync(d, False);
    if (!first) {
        if (w != None) { XDestroyWindow(d, w); XFlush(d); }
        return 0;
    }
    InstClaim* c = (InstClaim*)malloc(sizeof(InstClaim));
    if (!c) { XDestroyWindow(d, w); XSync(d, False); return -1; }
    c->next = inst_claims;
    c->selection = sel;
    c->win = w;
    inst_claims = c;
    return 1;
}

// Event hook: a message for one of our windows.
static int inst_hook(XEvent* xev) {
    if (xev->type != ClientMessage || xev->xclient.format != 32) return 0;
    Display* d = xev->xclient.display;
    if (xev->xclient.message_type != XInternAtom(d, "_NUI_INSTANCE_MESSAGE", False)) return 0;
    Window w = xev->xclient.window;
    Atom prop = (Atom)xev->xclient.data.l[0];
    Atom type = None;
    int format = 0;
    unsigned long n = 0, after = 0;
    unsigned char* data = NULL;
    // No property: the sender gave up waiting.
    if (prop == None || XGetWindowProperty(d, w, prop, 0, 0x1fffffff, True, XInternAtom(d, "UTF8_STRING", False),
                                           &type, &format, &n, &after, &data) != Success || format != 8) {
        if (data) XFree(data);
        return 1;
    }
    XFlush(d);
    NuiWindow* win = nui__wsi_x11_find_window((unsigned long)w);
    char* text = win ? (char*)malloc((size_t)n + 1) : NULL;
    if (text) {
        if (n) memcpy(text, data, n);
        text[n] = 0;
        NuiEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = NUI_EVT_TYPE_INSTANCE_MESSAGE;
        ev.window = win;
        ev.instance.text = text;
        ev.instance.length = (int)n;
        nui__wsi_x11_push_event(ev);
    }
    if (data) XFree(data);
    return 1;
}

int nui_wsi_register_instance_window(NuiWindow* win, const char* app_id) {
    char name[256];
    if (!win || !win->dpy || !inst_name(name, sizeof(name), app_id)) return 0;
    if (inst_dpy == NULL) nui_wsi_claim_instance(app_id);
    if (!inst_dpy) return 0;
    Atom sel = XInternAtom(inst_dpy, name, False);
    InstClaim* c = inst_claims;
    while (c && c->selection != sel) c = c->next;
    if (!c && nui_wsi_claim_instance(app_id) == 1) c = inst_claims;
    if (!c) return 0; // another process is the first instance
    nui__wsi_x11_add_event_hook((nui__wsi_x11_event_hook)inst_hook);
    XSync((Display*)win->dpy, False); // the window must exist for the other connections
    long id = (long)win->win; // (format 32 is an array of long)
    XChangeProperty(inst_dpy, c->win, XInternAtom(inst_dpy, "_NUI_INSTANCE_WINDOW", False), XA_WINDOW, 32,
                    PropModeReplace, (unsigned char*)&id, 1);
    XSync(inst_dpy, False);
    return 1;
}

int nui_wsi_send_to_instance(const char* app_id, const char* message, int timeout_ms) {
    char name[256];
    if (!inst_name(name, sizeof(name), app_id)) return 0;
    Display* d = XOpenDisplay(NULL);
    if (!d) return -1;
    if (!message) message = "";
    int sent = 0;
    // The other instance can go away at any time: its windows' errors are answers.
    int (*old_handler)(Display*, XErrorEvent*) = XSetErrorHandler(inst_error_handler);
    inst_error = 0;
    Window owner = XGetSelectionOwner(d, XInternAtom(d, name, False));
    Window target = None;
    if (owner != None) {
        Atom type;
        int format = 0;
        unsigned long n = 0, after;
        unsigned char* data = NULL;
        if (XGetWindowProperty(d, owner, XInternAtom(d, "_NUI_INSTANCE_WINDOW", False), 0, 1, False, XA_WINDOW,
                               &type, &format, &n, &after, &data) == Success && format == 32 && n == 1)
            target = (Window)*(unsigned long*)data;
        if (data) XFree(data);
    }
    int own = 0; // the first instance is this process: nobody would answer while we wait
    for (InstClaim* c = inst_claims; c; c = c->next) own |= c->win == owner;
    if (target != None) XSelectInput(d, target, PropertyChangeMask | StructureNotifyMask);
    XSync(d, False);
    if (target != None && !inst_error) {
        // A property per sender: this connection's identity makes it unique.
        char pname[64];
        Window me = XCreateSimpleWindow(d, DefaultRootWindow(d), -1, -1, 1, 1, 0, 0, 0);
        snprintf(pname, sizeof(pname), "_NUI_INSTANCE_TEXT_%lx", (unsigned long)me);
        Atom prop = XInternAtom(d, pname, False), utf8 = XInternAtom(d, "UTF8_STRING", False);
        size_t len = strlen(message), at = 0;
        XChangeProperty(d, target, prop, utf8, 8, PropModeReplace, (const unsigned char*)"", 0);
        for (; at < len; at += 65536) // (a request has a maximum length)
            XChangeProperty(d, target, prop, utf8, 8, PropModeAppend, (const unsigned char*)message + at,
                            (int)(len - at < 65536 ? len - at : 65536));
        XEvent e;
        memset(&e, 0, sizeof(e));
        e.xclient.type = ClientMessage;
        e.xclient.window = target;
        e.xclient.message_type = XInternAtom(d, "_NUI_INSTANCE_MESSAGE", False);
        e.xclient.format = 32;
        e.xclient.data.l[0] = (long)prop;
        XSendEvent(d, target, False, NoEventMask, &e); // no mask: to the client that made it
        XSync(d, False);
        if (own) sent = !inst_error;
        uint64_t deadline = nui_wsi_get_ticks() + (uint64_t)(timeout_ms > 0 ? timeout_ms : 1000);
        while (!sent && !own && !inst_error) {
            if (!XPending(d)) {
                uint64_t now = nui_wsi_get_ticks();
                if (now >= deadline) break;
                uint64_t left = deadline - now;
                struct timeval tv = { (time_t)(left / 1000), (suseconds_t)((left % 1000) * 1000) };
                fd_set fds;
                FD_ZERO(&fds);
                FD_SET(ConnectionNumber(d), &fds);
                select(ConnectionNumber(d) + 1, &fds, NULL, NULL, &tv);
                continue;
            }
            XNextEvent(d, &e);
            if (e.type == DestroyNotify && e.xdestroywindow.window == target) break;
            if (e.type == PropertyNotify && e.xproperty.atom == prop && e.xproperty.state == PropertyDelete) sent = 1;
        }
        if (!sent && !inst_error) XDeleteProperty(d, target, prop); // it would be read too late
    }
    XSync(d, False);
    XSetErrorHandler(old_handler);
    XCloseDisplay(d);
    return sent;
}

int nui_wsi_open_url(const char* url_or_path) {
    // Refuse anything the active policy does not allow (default: safe web
    // schemes only). xdg-open would otherwise open local files and arbitrary
    // handlers. See nui_wsi_set_open_url_policy.
    if (!nui_wsi_open_url_allowed(url_or_path)) return 0;
    // Double-fork so xdg-open is reparented and never leaves a zombie process.
    pid_t p1 = fork();
    if (p1 < 0) return 0;
    if (p1 == 0) {
        pid_t p2 = fork();
        if (p2 == 0) {
            setsid();
            int dn = open("/dev/null", O_RDWR);
            if (dn >= 0) {
                dup2(dn, STDIN_FILENO);
                dup2(dn, STDOUT_FILENO);
                dup2(dn, STDERR_FILENO);
                if (dn > STDERR_FILENO) close(dn);
            }
            execlp("xdg-open", "xdg-open", url_or_path, (char*)NULL);
            _exit(127);
        }
        _exit(0);
    }
    int st = 0;
    while (waitpid(p1, &st, 0) < 0 && errno == EINTR) {}
    return 1;
}

char* nui_wsi_get_config_dir(const char* app_name) {
    // POSIX paths are already UTF-8 (the filesystem bytes). Build the result on
    // the heap sized to the actual strings so a long $XDG_CONFIG_HOME, $HOME or
    // app_name is not silently truncated the way the old fixed 1024/1280-byte
    // buffers were (LNG-P-10).
    const char* xdg = getenv("XDG_CONFIG_HOME");
    char* base = NULL;   // "<dir>" with no trailing slash, heap-allocated
    if (xdg && *xdg) {
        size_t n = strlen(xdg) + 1;
        base = (char*)malloc(n);
        if (base) memcpy(base, xdg, n);
    } else {
        const char* home = getenv("HOME");
        if (!home || !*home) return NULL;
        size_t n = strlen(home) + sizeof("/.config");  // includes the NUL
        base = (char*)malloc(n);
        if (base) snprintf(base, n, "%s/.config", home);
    }
    if (!base) return NULL;
    if (!(app_name && *app_name)) return base;   // base dir
    size_t need = strlen(base) + 1 + strlen(app_name) + 1; // "<base>/<app>\0"
    char* res = (char*)malloc(need);
    if (res) snprintf(res, need, "%s/%s", base, app_name);
    free(base);
    return res;
}

#endif // !_WIN32
