#ifndef _WIN32

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#ifdef NUI_WSI_X11_SHM
#include <X11/extensions/XShm.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "nui_internal.h"
#include <unistd.h>
#include <fcntl.h>
#include <pty.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <signal.h>
#include <errno.h>
#include <sys/select.h>
#include <time.h>

// Dialogs. With NUI_WSI_X11_EXTERNAL_DIALOGS (CMake NATIVEGUI_X11_DIALOGS=ON) they
// use MessageBox-X11 and sofd (x_fib), which must be linked in: neither is
// part of this repository. Without it (the default), nui_wsi_x11_dialogs.c draws
// them with nui_gfx + nui_ui.
#ifdef NUI_WSI_X11_EXTERNAL_DIALOGS
typedef struct {
    wchar_t *label;
    int result;
} X11_Button;

extern int Messagebox(const char* title, const wchar_t* text, const X11_Button* buttons, int numButtons);

extern int x_fib_show (Display *dpy, Window parent, int x, int y);
extern void x_fib_close (Display *dpy);
extern int x_fib_handle_events (Display *dpy, XEvent *event);
extern int x_fib_status ();
extern char *x_fib_filename ();
extern int x_fib_configure (int k, const char *v);
#endif

// Event queue for X11
#define EVENT_QUEUE_SIZE 256
static NuiEvent event_queue[EVENT_QUEUE_SIZE];
// Pen data of each queued mouse event (nui_evt_get_pointer); valid only
// where pointer_valid is set.
static NuiEvtPointer pointer_queue[EVENT_QUEUE_SIZE];
static unsigned char pointer_valid[EVENT_QUEUE_SIZE];
static int queue_head = 0;
static int queue_tail = 0;
static Atom WM_DELETE_WINDOW;

extern NuiWindow* g_active_window;

/* Several windows share one X connection (global_dpy, opened by the first
 * nui_wsi_create_window, closed with the last nui_wsi_destroy_window). Events carry the
 * NuiWindow they belong to: X events by their XID (windows[]), timers and
 * user events by the window they were created for. */
#define NUI__WSI_MAX_WINDOWS 32
static NuiWindow* windows[NUI__WSI_MAX_WINDOWS];
static int window_count = 0;
static NuiWindow* cur_event_window = NULL; // window of the X event being processed

static NuiWindow* find_window(Window w) {
    for (int i = 0; i < NUI__WSI_MAX_WINDOWS; i++)
        if (windows[i] && (Window)windows[i]->win == w) return windows[i];
    return NULL;
}

static void push_event_ptr(NuiEvent ev, const NuiEvtPointer* ptr) {
    if (!ev.window) ev.window = cur_event_window ? cur_event_window : g_active_window;
    // Coalesce consecutive high-frequency motion / expose / resize events for the same window.
    if (queue_head != queue_tail &&
        (ev.type == NUI_EVT_TYPE_MOUSE_MOTION ||
         ev.type == NUI_EVT_TYPE_WINDOW_EXPOSE ||
         ev.type == NUI_EVT_TYPE_WINDOW_RESIZE)) {
        int prev = (queue_head - 1 + EVENT_QUEUE_SIZE) % EVENT_QUEUE_SIZE;
        if (event_queue[prev].type == ev.type && event_queue[prev].window == ev.window) {
            event_queue[prev] = ev;
            pointer_valid[prev] = ptr != NULL;
            if (ptr) pointer_queue[prev] = *ptr;
            return;
        }
    }
    int next_head = (queue_head + 1) % EVENT_QUEUE_SIZE;
    if (next_head != queue_tail) {
        event_queue[queue_head] = ev;
        pointer_valid[queue_head] = ptr != NULL;
        if (ptr) pointer_queue[queue_head] = *ptr;
        queue_head = next_head;
    }
}

static void push_event(NuiEvent ev) { push_event_ptr(ev, NULL); }

// For other X11 sources (dialogs re-queue events of other windows). A
// re-queued mouse event becomes a plain mouse (its pen data is not kept).
void nui__wsi_x11_push_event(NuiEvent ev) {
    if (ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN || ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_UP ||
        ev.type == NUI_EVT_TYPE_MOUSE_MOTION) {
        NuiEvtPointer p;
        nui__evt_pointer_mouse(&p, ev.type == NUI_EVT_TYPE_MOUSE_BUTTON_DOWN);
        push_event_ptr(ev, &p);
    } else {
        push_event(ev);
    }
}
NuiWindow* nui__wsi_x11_find_window(unsigned long xid) { return find_window((Window)xid); }

static int pop_event(NuiEvent* ev) {
    while (queue_head != queue_tail) {
        int slot = queue_tail;
        *ev = event_queue[slot];
        queue_tail = (queue_tail + 1) % EVENT_QUEUE_SIZE;
        if (ev->type != NUI_EVT_TYPE_NONE || ev->window) { // NONE + NULL = dropped
            nui__evt_set_pointer(pointer_valid[slot] ? &pointer_queue[slot] : NULL);
            return 1;
        }
    }
    return 0;
}

// Pen data of a core pointer event: the XInput 2 sample with the same
// timestamp if there is one, else a mouse. held: buttons down after the
// event. The UP that releases the last button has pressure 0.
static void x11_pointer(Time time, int held, NuiEvtPointer* p) {
    if (!nui__wsi_x11_pen_lookup((unsigned long)time, p)) nui__evt_pointer_mouse(p, held);
    else if (!held) p->pressure = 0.0f;
}

#define NUI__X11_BUTTONS_MASK (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)

static Display* global_dpy = NULL;
static Window global_win = 0;

static void process_xevent_for(XEvent* xev);

#define NUI__WSI_MAX_HOOKS 8
static nui__wsi_x11_event_hook event_hooks[NUI__WSI_MAX_HOOKS];

void nui__wsi_x11_add_event_hook(nui__wsi_x11_event_hook hook) {
    for (int i = 0; i < NUI__WSI_MAX_HOOKS; i++) {
        if (event_hooks[i] == hook) return;
        if (!event_hooks[i]) { event_hooks[i] = hook; return; }
    }
}

// Input method (XIM): dead keys and compose sequences. Opened with the
// display; windows get an XIC (pre-edit and status: none, i.e. composed
// text arrives as plain key presses). Without one, text comes from keysyms.
static XIM nui__wsi_xim = NULL;

static void process_xevent(XEvent* xev) {
    for (int i = 0; i < NUI__WSI_MAX_HOOKS && event_hooks[i]; i++)
        if (event_hooks[i](xev)) return;
    cur_event_window = find_window(xev->xany.window);
    process_xevent_for(xev);
    cur_event_window = NULL;
}

static int x11_alloc_backbuffer(NuiWindow* win, int width, int height);
static void x11_free_backbuffer(NuiWindow* win);

static void process_xevent_for(XEvent* xev) {
    switch (xev->type) {
        case ClientMessage: {
            if ((Atom)xev->xclient.data.l[0] == WM_DELETE_WINDOW) {
                NuiEvent ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = NUI_EVT_TYPE_QUIT;
                push_event(ev);
            }
            break;
        }
        
        case Expose: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_WINDOW_EXPOSE;
            push_event(ev);
            break;
        }
        
        case ConfigureNotify: {
            NuiWindow* cw = cur_event_window;
            if (cw) {
                int new_w = xev->xconfigure.width;
                int new_h = xev->xconfigure.height;
                // Drain any queued newer ConfigureNotify for this window before reallocating.
                XEvent next_cfg;
                while (XCheckTypedWindowEvent((Display*)cw->dpy, (Window)cw->win, ConfigureNotify, &next_cfg)) {
                    new_w = next_cfg.xconfigure.width;
                    new_h = next_cfg.xconfigure.height;
                }
                if (new_w > 0 && new_h > 0 && (new_w != cw->width || new_h != cw->height)) {
                    x11_free_backbuffer(cw);
                    if (x11_alloc_backbuffer(cw, new_w, new_h)) {
                        NuiEvent ev;
                        memset(&ev, 0, sizeof(ev));
                        ev.type = NUI_EVT_TYPE_WINDOW_RESIZE;
                        ev.resize.width = new_w;
                        ev.resize.height = new_h;
                        push_event(ev);
                    }
                }
            }
            break;
        }
        
        case MotionNotify: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_MOUSE_MOTION;
            ev.mouse_motion.x = xev->xmotion.x;
            ev.mouse_motion.y = xev->xmotion.y;
            NuiEvtPointer p;
            x11_pointer(xev->xmotion.time, (xev->xmotion.state & (Button1Mask | Button2Mask | Button3Mask)) != 0, &p);
            push_event_ptr(ev, &p);
            break;
        }
        
        case ButtonPress:
        case ButtonRelease: {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            unsigned b = xev->xbutton.button;
            int mods = 0;
            if (xev->xbutton.state & ShiftMask)   mods |= NUI_EVT_MOD_SHIFT;
            if (xev->xbutton.state & ControlMask) mods |= NUI_EVT_MOD_CTRL;
            if (xev->xbutton.state & Mod1Mask)    mods |= NUI_EVT_MOD_ALT;
            // Buttons 4-7 are the wheel (4/5 vertical, 6/7 horizontal).
            if (b >= 4 && b <= 7 && cur_event_window && cur_event_window->wheel_mode == NUI_EVT_WHEEL_EVENTS) {
                if (xev->type == ButtonPress) {
                    ev.type = NUI_EVT_TYPE_MOUSE_WHEEL;
                    ev.wheel.x = xev->xbutton.x;
                    ev.wheel.y = xev->xbutton.y;
                    ev.wheel.delta = (b == 4 || b == 7) ? 120 : -120;
                    ev.wheel.mod = mods;
                    ev.wheel.horizontal = (b >= 6);
                    push_event(ev);
                }
                break;
            }
            ev.type = (xev->type == ButtonPress) ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
            ev.mouse_button.x = xev->xbutton.x;
            ev.mouse_button.y = xev->xbutton.y;
            ev.mouse_button.button = (int)b; // 1=left, 2=middle, 3=right
            ev.mouse_button.mod = mods;
            ev.mouse_button.clicks = 1;
            if (xev->type == ButtonPress) {
                // Double click: same button again within 400 ms and 4 px.
                static Time last_time = 0;
                static unsigned last_button = 0;
                static int last_x = -1000, last_y = -1000;
                if (b == last_button && xev->xbutton.time - last_time <= 400 &&
                    abs(xev->xbutton.x - last_x) <= 4 && abs(xev->xbutton.y - last_y) <= 4) {
                    ev.mouse_button.clicks = 2;
                    last_button = 0; // a third click starts over
                } else {
                    last_button = b;
                }
                last_time = xev->xbutton.time;
                last_x = xev->xbutton.x;
                last_y = xev->xbutton.y;
            }
            // state: the buttons before this event.
            unsigned held = xev->xbutton.state & NUI__X11_BUTTONS_MASK;
            if (b >= 1 && b <= 5) {
                unsigned self = Button1Mask << (b - 1);
                held = xev->type == ButtonPress ? (held | self) : (held & ~self);
            } else if (xev->type == ButtonPress) {
                held |= Button1Mask; // a button past 5 is held too
            }
            NuiEvtPointer p;
            x11_pointer(xev->xbutton.time, held != 0, &p);
            push_event_ptr(ev, &p);
            break;
        }

        case FocusIn:
        case FocusOut: {
            if (cur_event_window && cur_event_window->xic) {
                if (xev->type == FocusIn) XSetICFocus((XIC)cur_event_window->xic);
                else XUnsetICFocus((XIC)cur_event_window->xic);
            }
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = (xev->type == FocusIn) ? NUI_EVT_TYPE_FOCUS_GAINED : NUI_EVT_TYPE_FOCUS_LOST;
            push_event(ev);
            break;
        }
        
        case KeyPress:
        case KeyRelease: {
            // Key code from the plain keysym (unshifted letters are mapped to
            // 'A'..'Z' like Win32's virtual keys, so Ctrl+A/C/V/X match).
            KeySym keysym;
            char text_buf[8] = {0};
            int len = XLookupString(&xev->xkey, text_buf, sizeof(text_buf), &keysym, NULL);

            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = (xev->type == KeyPress) ? NUI_EVT_TYPE_KEY_DOWN : NUI_EVT_TYPE_KEY_UP;

            int keycode = 0;
            switch (keysym) {
                case XK_BackSpace: keycode = NUI_EVT_KEY_BACKSPACE; break;
                case XK_ISO_Left_Tab: // Shift+Tab
                case XK_Tab:       keycode = NUI_EVT_KEY_TAB; break;
                case XK_Return:
                case XK_KP_Enter:  keycode = NUI_EVT_KEY_ENTER; break;
                case XK_Escape:    keycode = NUI_EVT_KEY_ESCAPE; break;
                // The keypad with Num Lock off sends its own keysyms for the same keys.
                case XK_KP_Left:
                case XK_Left:      keycode = NUI_EVT_KEY_LEFT; break;
                case XK_KP_Up:
                case XK_Up:        keycode = NUI_EVT_KEY_UP; break;
                case XK_KP_Right:
                case XK_Right:     keycode = NUI_EVT_KEY_RIGHT; break;
                case XK_KP_Down:
                case XK_Down:      keycode = NUI_EVT_KEY_DOWN; break;
                case XK_KP_Delete:
                case XK_Delete:    keycode = NUI_EVT_KEY_DELETE; break;
                case XK_KP_Home:
                case XK_Home:      keycode = NUI_EVT_KEY_HOME; break;
                case XK_KP_End:
                case XK_End:       keycode = NUI_EVT_KEY_END; break;
                case XK_KP_Page_Up:
                case XK_Page_Up:   keycode = NUI_EVT_KEY_PAGEUP; break;
                case XK_KP_Page_Down:
                case XK_Page_Down: keycode = NUI_EVT_KEY_PAGEDOWN; break;
                default:
                    if (keysym >= XK_F1 && keysym <= XK_F12) keycode = NUI_EVT_KEY_F1 + (int)(keysym - XK_F1);
                    else if (keysym >= XK_a && keysym <= XK_z) keycode = (int)(keysym - XK_a + 'A');
                    else if ((keysym >= 0x21 && keysym <= 0x28) || keysym == 0x2E) {
                        // Avoid colliding ASCII punctuation keysyms (! " # $ % & ' ( .)
                        // with Win32-numbered NUI_EVT_KEY_PAGEUP..DOWN / DELETE (0x21..0x28, 0x2E).
                        KeySym base = XLookupKeysym(&xev->xkey, 0);
                        if (base >= '0' && base <= '9') keycode = (int)base;
                        else if (keysym == XK_period) keycode = 0xBE;
                        else if (keysym == XK_apostrophe) keycode = 0xDE;
                        else keycode = 0x01000000 | (int)keysym;
                    }
                    else keycode = (int)keysym;
                    break;
            }
            ev.key.keycode = keycode;

            int mods = 0;
            if (xev->xkey.state & ShiftMask)   mods |= NUI_EVT_MOD_SHIFT;
            if (xev->xkey.state & ControlMask) mods |= NUI_EVT_MOD_CTRL;
            if (xev->xkey.state & Mod1Mask)    mods |= NUI_EVT_MOD_ALT;
            ev.key.mod = mods;
            push_event(ev);

            if (xev->type != KeyPress || (xev->xkey.state & ControlMask)) break;

            // Text. With an input method: Xutf8LookupString (composed
            // characters, independent of the C locale's charset). Without:
            // Latin-1 keysyms are their codepoint, 0x01xxxxxx keysyms carry
            // one, else the ASCII XLookupString gave. Control characters
            // (Enter, Tab, Backspace, Ctrl+letter) are keys, not text.
            unsigned cps[32];
            int ncp = 0;
            XIC ic = cur_event_window ? (XIC)cur_event_window->xic : NULL;
            if (ic) {
                char u8[128];
                Status st = 0;
                KeySym ks2;
                int n = Xutf8LookupString(ic, &xev->xkey, u8, (int)sizeof(u8) - 1, &ks2, &st);
                if ((st == XLookupChars || st == XLookupBoth) && n > 0) {
                    u8[n] = 0;
                    wchar_t w[32];
                    int nw = nui_wsi_utf8_to_wide(u8, w, 32) - 1;
                    for (int i = 0; i < nw && ncp < 32; i++) cps[ncp++] = (unsigned)w[i];
                }
            } else {
                unsigned cp = 0;
                if (keysym >= 0x20 && keysym <= 0xFF) cp = (unsigned)keysym;
                else if ((keysym & 0xFF000000) == 0x01000000) cp = (unsigned)(keysym & 0x00FFFFFF);
                else if (len == 1 && (unsigned char)text_buf[0] >= 0x20 && (unsigned char)text_buf[0] < 0x7F) cp = (unsigned char)text_buf[0];
                if (cp) cps[ncp++] = cp;
            }
            for (int i = 0; i < ncp; i++) {
                unsigned cp = cps[i];
                if (cp < 0x20 || cp == 0x7F || cp > 0x10FFFF) continue;
                NuiEvent text_ev;
                memset(&text_ev, 0, sizeof(text_ev));
                text_ev.type = NUI_EVT_TYPE_TEXT_INPUT;
                text_ev.text.character = (wchar_t)cp;
                push_event(text_ev);
            }
            break;
        }
    }
}

// Global active window pointer for resize events
NuiWindow* g_active_window = NULL;

static int nui__x11_shm_probe_failed = 0;

static int nui__wsi_x11_error_handler(Display* d, XErrorEvent* e) {
    nui__x11_shm_probe_failed = 1;
    char msg[160];
    XGetErrorText(d, e->error_code, msg, sizeof(msg));
    fprintf(stderr, "libnativegui: X11 error: %s (request %d.%d, resource 0x%lx)\n",
            msg, e->request_code, e->minor_code, e->resourceid);
    return 0;
}

static void x11_free_backbuffer(NuiWindow* win) {
    if (!win) return;
#ifdef NUI_WSI_X11_SHM
    if (win->use_shm && win->shm_info) {
        Display* dpy = (Display*)win->dpy;
        XShmSegmentInfo* si = (XShmSegmentInfo*)win->shm_info;
        if (dpy) {
            XShmDetach(dpy, si);
            XSync(dpy, False);
        }
        if (win->ximage) {
            XImage* img = (XImage*)win->ximage;
            img->data = NULL; // owned by shmdt, not free()
            XDestroyImage(img);
            win->ximage = NULL;
        }
        if (si->shmaddr && si->shmaddr != (char*)-1) shmdt(si->shmaddr);
        free(si);
        win->shm_info = NULL;
        win->use_shm = 0;
        win->backbuffer = NULL;
        return;
    }
#endif
    if (win->ximage) {
        XDestroyImage((XImage*)win->ximage);
        win->ximage = NULL;
        win->backbuffer = NULL;
    } else if (win->backbuffer) {
        free(win->backbuffer);
        win->backbuffer = NULL;
    }
}

static int x11_alloc_backbuffer(NuiWindow* win, int width, int height) {
    if (!win || !win->dpy || width <= 0 || height <= 0) return 0;
    Display* dpy = (Display*)win->dpy;
    int ds = DefaultScreen(dpy);
    win->width = width;
    win->height = height;
    win->use_shm = 0;
    win->shm_info = NULL;

#ifdef NUI_WSI_X11_SHM
    static int shm_checked = 0;
    static int shm_available = 0;
    if (!shm_checked) {
        shm_checked = 1;
        shm_available = XShmQueryExtension(dpy) ? 1 : 0;
    }
    if (shm_available) {
        XShmSegmentInfo* si = (XShmSegmentInfo*)calloc(1, sizeof(XShmSegmentInfo));
        if (si) {
            XImage* img = XShmCreateImage(dpy, DefaultVisual(dpy, ds), (unsigned)DefaultDepth(dpy, ds),
                                          ZPixmap, NULL, si, (unsigned)width, (unsigned)height);
            if (img && img->bits_per_pixel == 32 && img->bytes_per_line == width * 4) {
                size_t bytes = (size_t)img->bytes_per_line * (size_t)img->height;
                si->shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
                if (si->shmid >= 0) {
                    si->shmaddr = (char*)shmat(si->shmid, NULL, 0);
                    if (si->shmaddr != (char*)-1) {
                        img->data = si->shmaddr;
                        si->readOnly = False;
                        nui__x11_shm_probe_failed = 0;
                        Status attached = XShmAttach(dpy, si);
                        XSync(dpy, False);
                        shmctl(si->shmid, IPC_RMID, NULL); // auto-reclaim even on abrupt exit
                        if (attached && !nui__x11_shm_probe_failed) {
                            win->ximage = img;
                            win->backbuffer = (uint32_t*)si->shmaddr;
                            win->shm_info = si;
                            win->use_shm = 1;
                            return 1;
                        }
                        if (nui__x11_shm_probe_failed) shm_available = 0;
                        shmdt(si->shmaddr);
                    } else {
                        shmctl(si->shmid, IPC_RMID, NULL);
                    }
                }
            }
            if (img) {
                img->data = NULL;
                XDestroyImage(img);
            }
            free(si);
        }
    }
#endif

    win->backbuffer = (uint32_t*)malloc((size_t)width * (size_t)height * sizeof(uint32_t));
    if (!win->backbuffer) return 0;
    win->ximage = XCreateImage(
        dpy,
        DefaultVisual(dpy, ds),
        DefaultDepth(dpy, ds),
        ZPixmap,
        0,
        (char*)win->backbuffer,
        (unsigned)width,
        (unsigned)height,
        32,
        0
    );
    if (!win->ximage) {
        free(win->backbuffer);
        win->backbuffer = NULL;
        return 0;
    }
    return 1;
}

static int ensure_user_pipe(void); // extensions, below
static void nui__wsi_kill_window_timers(NuiWindow* win);

// WM_NAME is Latin-1 (STRING) by the ICCCM, so a UTF-8 title there shows as
// mojibake; window managers show _NET_WM_NAME (UTF8_STRING, EWMH) when it is
// set. Both are set. NULL = empty.
static void set_title_props(Display* dpy, Window w, const char* title) {
    if (!title) title = "";
    XStoreName(dpy, w, title);
    XChangeProperty(dpy, w, XInternAtom(dpy, "_NET_WM_NAME", False), XInternAtom(dpy, "UTF8_STRING", False),
                    8, PropModeReplace, (const unsigned char*)title, (int)strlen(title));
}

// EWMH: the process that owns the window (_NET_WM_PID, with the
// WM_CLIENT_MACHINE it is valid on). Window managers use it to offer killing
// a client that stopped answering; tests use it to tell their own dialogs
// from those of another process on the same display (they share titles).
static void set_owner_props(Display* dpy, Window w) {
    char host[256];
    if (gethostname(host, sizeof(host)) != 0) return;
    host[sizeof(host) - 1] = 0;
    XTextProperty tp;
    char* list[1] = { host };
    if (XStringListToTextProperty(list, 1, &tp)) {
        XSetWMClientMachine(dpy, w, &tp);
        XFree(tp.value);
    }
    long pid = (long)getpid();
    XChangeProperty(dpy, w, XInternAtom(dpy, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace,
                    (const unsigned char*)&pid, 1);
}

NuiWindow* nui_wsi_create_window(const char* title, int width, int height) {
    if (window_count >= NUI__WSI_MAX_WINDOWS) {
        fprintf(stderr, "libnativegui: too many windows (%d).\n", NUI__WSI_MAX_WINDOWS);
        return NULL;
    }
    if (!global_dpy) {
        // Xlib's default error handler exits the process on any protocol
        // error (BadMatch, BadWindow...); log them instead.
        XSetErrorHandler(nui__wsi_x11_error_handler);
        global_dpy = XOpenDisplay(NULL);
        if (!global_dpy) {
            fprintf(stderr, "libnativegui: Failed to open X11 Display.\n");
            return NULL;
        }
        WM_DELETE_WINDOW = XInternAtom(global_dpy, "WM_DELETE_WINDOW", False);
        XSetLocaleModifiers(""); // honours XMODIFIERS (@im=ibus, fcitx...)
        nui__wsi_xim = XOpenIM(global_dpy, NULL, NULL, NULL);
        if (!nui__wsi_xim) {
            XSetLocaleModifiers("@im=none"); // Xlib's built-in compose only
            nui__wsi_xim = XOpenIM(global_dpy, NULL, NULL, NULL);
        }
        nui__wsi_x11_pen_open(global_dpy); // XInput 2 pen data, if available
    }
    Display* dpy = global_dpy;
    
    int ds = DefaultScreen(dpy);
    Window win = XCreateSimpleWindow(
        dpy,
        RootWindow(dpy, ds),
        0, 0, width, height, 1,
        BlackPixel(dpy, ds),
        WhitePixel(dpy, ds)
    );
    // Avoid X11 erasing the window background on expose/resize before our backbuffer presents.
    XSetWindowBackgroundPixmap(dpy, win, None);
    
    set_title_props(dpy, win, title);
    set_owner_props(dpy, win);
    
    XSelectInput(
        dpy, win,
        ExposureMask | KeyPressMask | KeyReleaseMask |
        ButtonPressMask | ButtonReleaseMask |
        PointerMotionMask | StructureNotifyMask | FocusChangeMask |
        PropertyChangeMask
    );
    
    XSetWMProtocols(dpy, win, &WM_DELETE_WINDOW, 1);
    XIC xic = NULL;
    if (nui__wsi_xim) {
        xic = XCreateIC(nui__wsi_xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                        XNClientWindow, win, XNFocusWindow, win, (char*)NULL);
        if (xic) {
            long im_events = 0;
            if (!XGetICValues(xic, XNFilterEvents, &im_events, (char*)NULL) && im_events) {
                XWindowAttributes wa;
                XGetWindowAttributes(dpy, win, &wa);
                XSelectInput(dpy, win, wa.your_event_mask | im_events);
            }
        }
    }
    
    NuiWindow* gwin = (NuiWindow*)malloc(sizeof(NuiWindow));
    if (!gwin) {
        XDestroyWindow(dpy, win);
        if (window_count == 0) { XCloseDisplay(dpy); global_dpy = NULL; }
        return NULL;
    }
    memset(gwin, 0, sizeof(NuiWindow));
    gwin->dpy = (void*)dpy;
    gwin->win = (unsigned long)win;
    gwin->xic = (void*)xic;
    gwin->width = width;
    gwin->height = height;
    gwin->gc = (void*)XCreateGC(dpy, win, 0, NULL);
    x11_alloc_backbuffer(gwin, width, height);
    
    global_win = win;
    g_active_window = gwin;
    for (int i = 0; i < NUI__WSI_MAX_WINDOWS; i++) if (!windows[i]) { windows[i] = gwin; break; }
    window_count++;
    // Extensions: nui_evt_post_user may be called from another thread right
    // after the window exists, before the first wait.
    ensure_user_pipe();
    
    return gwin;
}

void nui_wsi_destroy_window(NuiWindow* win) {
    if (!win) return;
    Display* dpy = (Display*)win->dpy;
    Window w = (Window)win->win;
    GC gc = (GC)win->gc;
    
    x11_free_backbuffer(win);
    
    if (win->xic) XDestroyIC((XIC)win->xic);
    XFreeGC(dpy, gc);
    XDestroyWindow(dpy, w);

    for (int i = 0; i < NUI__WSI_MAX_WINDOWS; i++) if (windows[i] == win) windows[i] = NULL;
    window_count--;
    // Queued events of this window would point to freed memory: drop them.
    for (int i = queue_tail; i != queue_head; i = (i + 1) % EVENT_QUEUE_SIZE)
        if (event_queue[i].window == win) event_queue[i].type = NUI_EVT_TYPE_NONE, event_queue[i].window = NULL;
    // Its timers go with it (Win32 kills a window's timers on destroy).
    nui__wsi_kill_window_timers(win);
    if (g_active_window == win) {
        g_active_window = NULL;
        for (int i = 0; i < NUI__WSI_MAX_WINDOWS; i++) if (windows[i]) { g_active_window = windows[i]; break; }
    }
    if (window_count == 0) {
        if (nui__wsi_xim) { XCloseIM(nui__wsi_xim); nui__wsi_xim = NULL; }
        nui__wsi_x11_pen_close();
        XCloseDisplay(dpy);
        global_dpy = NULL;
        global_win = 0;
    } else {
        XFlush(dpy);
    }
    free(win);
}

void nui_wsi_show_window(NuiWindow* win, int show) {
    if (!win) return;
    Display* dpy = (Display*)win->dpy;
    Window w = (Window)win->win;
    if (show) {
        XMapWindow(dpy, w);
    } else {
        XUnmapWindow(dpy, w);
    }
    XFlush(dpy);
}

// Fullscreen via EWMH: ask the window manager to add/remove
// _NET_WM_STATE_FULLSCREEN. An EWMH-aware WM covers the monitor and hides
// its decorations and panels; it also restores the previous geometry when
// the state is removed, so no placement is saved here. Window managers that
// ignore the hint leave the window unchanged (is_fullscreen still tracks the
// requested state).
void nui_wsi_set_fullscreen(NuiWindow* win, int fullscreen) {
    if (!win || !win->dpy) return;
    Display* dpy = (Display*)win->dpy;
    Window w = (Window)win->win;
    Atom wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
    Atom fs = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
    XEvent xev = {0};
    xev.type = ClientMessage;
    xev.xclient.window = w;
    xev.xclient.message_type = wm_state;
    xev.xclient.format = 32;
    xev.xclient.data.l[0] = fullscreen ? 1 : 0; // _NET_WM_STATE_ADD / _REMOVE
    xev.xclient.data.l[1] = (long)fs;
    xev.xclient.data.l[2] = 0;
    xev.xclient.data.l[3] = 1; // source indication: normal application
    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureNotifyMask | SubstructureRedirectMask, &xev);
    XFlush(dpy);
    win->is_fullscreen = fullscreen ? 1 : 0;
}

int nui_wsi_is_fullscreen(NuiWindow* win) {
    return win ? win->is_fullscreen : 0;
}

// Printing is not implemented on X11 yet (it needs a CUPS/print-dialog
// backend). The functions are stubs so the API is present on both
// platforms; a caller sees a job that never becomes ready.
int nui_wsi_print_begin_dialog(NuiWindow* win, NuiPrintJob* job) {
    (void)win;
    if (job) memset(job, 0, sizeof(*job));
    return 0;
}

int nui_wsi_print_begin_device(const char* device, NuiPrintJob* job) {
    (void)device;
    if (job) memset(job, 0, sizeof(*job));
    return 0;
}

int nui_wsi_print_run(NuiPrintJob* job, const char* job_name,
                      const char* output_file, NuiPrintPageCb page_cb, void* user) {
    (void)job; (void)job_name; (void)output_file; (void)page_cb; (void)user;
    return 0;
}

void nui_wsi_print_cancel(NuiPrintJob* job) {
    (void)job;
}

void nui_wsi_get_window_size(NuiWindow* win, int* width, int* height) {
    if (!win) return;
    if (width) *width = win->width;
    if (height) *height = win->height;
}

void nui_wsi_set_window_title(NuiWindow* win, const char* title) {
    if (!win || !win->dpy) return;
    Display* dpy = (Display*)win->dpy;
    set_title_props(dpy, (Window)win->win, title);
    XFlush(dpy);
}

/* ---- Extensions (feat/portmaster-ui): user events, timers, timeouts -------
 * nui_evt_post_user writes a small record to a self-pipe; writes up to
 * PIPE_BUF bytes are atomic, so any thread may post. The event loop waits
 * with select() on the X connection and the pipe, with a timeout from the
 * next timer and the caller's deadline. */

typedef struct {
    NuiWindow* win;
    int code;
    void* data;
} UserMsg;

static int user_pipe[2] = { -1, -1 };

static int ensure_user_pipe(void) {
    if (user_pipe[0] >= 0) return 1;
    if (pipe(user_pipe) != 0) return 0;
    fcntl(user_pipe[0], F_SETFL, fcntl(user_pipe[0], F_GETFL) | O_NONBLOCK);
    fcntl(user_pipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(user_pipe[1], F_SETFD, FD_CLOEXEC);
    return 1;
}

int nui_evt_post_user(NuiWindow* win, int code, void* data) {
    if (!win || user_pipe[1] < 0) return 0;
    UserMsg m;
    m.win = win;
    m.code = code;
    m.data = data;
    ssize_t n;
    do { n = write(user_pipe[1], &m, sizeof(m)); } while (n < 0 && errno == EINTR);
    return n == (ssize_t)sizeof(m);
}

// A user event with a reserved code, at most one in the pipe per window:
// drain_user_pipe clears wakeup_pending when it takes the record in. So a
// reader thread calling it for every chunk never fills the pipe (whose
// write end blocks when full).
void nui_evt_wakeup(NuiWindow* win) {
    if (!win) return;
    if (__atomic_exchange_n(&win->wakeup_pending, 1, __ATOMIC_ACQ_REL) != 0) return;
    if (!nui_evt_post_user(win, NUI_EVT_USER_WAKEUP, NULL)) __atomic_store_n(&win->wakeup_pending, 0, __ATOMIC_RELEASE);
}

static void drain_user_pipe(void) {
    if (user_pipe[0] < 0) return;
    UserMsg m;
    while (read(user_pipe[0], &m, sizeof(m)) == (ssize_t)sizeof(m)) {
        NuiEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = NUI_EVT_TYPE_USER;
        ev.window = m.win;
        ev.user.code = m.code;
        ev.user.data = m.data;
        if (m.code == NUI_EVT_USER_WAKEUP) {
            // The window may be gone since the post: only touch a live one.
            for (int i = 0; i < NUI__WSI_MAX_WINDOWS; i++)
                if (windows[i] == m.win) { __atomic_store_n(&m.win->wakeup_pending, 0, __ATOMIC_RELEASE); break; }
        }
        push_event(ev);
    }
}

uint64_t nui_wsi_get_ticks(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

#define NUI__WSI_MAX_TIMERS 32
static struct { int used; int id; int interval; uint64_t due; NuiWindow* win; } timers[NUI__WSI_MAX_TIMERS];

int nui_wsi_set_timer(NuiWindow* win, int id, int interval_ms) {
    if (!win || interval_ms <= 0) return 0;
    int free_slot = -1;
    for (int i = 0; i < NUI__WSI_MAX_TIMERS; i++) {
        if (timers[i].used && timers[i].id == id && timers[i].win == win) { free_slot = i; break; }
        if (!timers[i].used && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) return 0;
    timers[free_slot].used = 1;
    timers[free_slot].id = id;
    timers[free_slot].win = win;
    timers[free_slot].interval = interval_ms;
    timers[free_slot].due = nui_wsi_get_ticks() + (uint64_t)interval_ms;
    return 1;
}

void nui_wsi_kill_timer(NuiWindow* win, int id) {
    for (int i = 0; i < NUI__WSI_MAX_TIMERS; i++) {
        if (timers[i].used && timers[i].id == id && timers[i].win == win) timers[i].used = 0;
    }
}

static void nui__wsi_kill_window_timers(NuiWindow* win) {
    for (int i = 0; i < NUI__WSI_MAX_TIMERS; i++)
        if (timers[i].used && timers[i].win == win) timers[i].used = 0;
}

// Pushes due timers; returns ms until the next one (-1 = none).
static int fire_timers(void) {
    uint64_t now = nui_wsi_get_ticks();
    int64_t next = -1;
    for (int i = 0; i < NUI__WSI_MAX_TIMERS; i++) {
        if (!timers[i].used) continue;
        if (timers[i].due <= now) {
            NuiEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = NUI_EVT_TYPE_TIMER;
            ev.window = timers[i].win;
            ev.timer.id = timers[i].id;
            push_event(ev);
            // Like WM_TIMER: missed ticks coalesce into one.
            timers[i].due = now + (uint64_t)timers[i].interval;
        }
        int64_t left = (int64_t)(timers[i].due - now);
        if (next < 0 || left < next) next = left;
    }
    return (int)next;
}

/* Extra fd sources (the StatusNotifierItem tray's D-Bus connections,
 * nui_wsi_x11_sni.c): dispatch runs on every pass of the wait / poll loop,
 * before the queue is read, and the fds join the select(). */
#define NUI__WSI_MAX_SOURCES 4
static struct { nui__wsi_x11_source_fds fds; nui__wsi_x11_source_dispatch dispatch; } sources[NUI__WSI_MAX_SOURCES];

void nui__wsi_x11_add_source(nui__wsi_x11_source_fds fds, nui__wsi_x11_source_dispatch dispatch) {
    for (int i = 0; i < NUI__WSI_MAX_SOURCES; i++) {
        if (sources[i].dispatch == dispatch) return;
        if (!sources[i].dispatch) { sources[i].fds = fds; sources[i].dispatch = dispatch; return; }
    }
}

static void dispatch_sources(void) {
    for (int i = 0; i < NUI__WSI_MAX_SOURCES && sources[i].dispatch; i++) sources[i].dispatch();
    nui__wsi_x11_tray_dispatch(); // may open a tray menu (modal)
}

static void add_source_fds(fd_set* set, int* maxfd) {
    for (int i = 0; i < NUI__WSI_MAX_SOURCES && sources[i].dispatch; i++) {
        int fds[8];
        int n = sources[i].fds ? sources[i].fds(fds, 8) : 0;
        for (int k = 0; k < n && k < 8; k++) {
            if (fds[k] < 0 || fds[k] >= FD_SETSIZE) continue;
            FD_SET(fds[k], set);
            if (fds[k] > *maxfd) *maxfd = fds[k];
        }
    }
}

static void pump_x(void) {
    XEvent xev;
    while (XPending(global_dpy) > 0) {
        XNextEvent(global_dpy, &xev);
        if (XFilterEvent(&xev, None)) continue; // consumed by the input method
        process_xevent(&xev);
    }
}

// Native event source; the public nui_evt_wait / nui_evt_poll /
// nui_evt_wait_timeout (nui_evt_backend.c) call these unless an event
// backend is installed (nui_evt_set_backend). wake (an event backend's fd)
// joins the select() and ends the wait with NUI_EVT_TYPE_NONE when readable.
int nui__evt_native_wait_event_timeout(NuiEvent* event, int timeout_ms, intptr_t wake) {
    if (!event) return 0;
    if (pop_event(event)) return 1;
    int wake_fd = wake != NUI__EVT_NO_WAKE ? (int)wake : -1;
    if (!global_dpy) {
        // No windows: nothing to wait for but the backend's fd, if any.
        if (wake_fd < 0) return 0;
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(wake_fd, &fds);
        struct timeval tv, *tvp = NULL;
        if (timeout_ms >= 0) {
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            tvp = &tv;
        }
        select(wake_fd + 1, &fds, NULL, NULL, tvp);
        memset(event, 0, sizeof(*event));
        event->type = NUI_EVT_TYPE_NONE;
        return 0;
    }
    ensure_user_pipe();
    uint64_t deadline = timeout_ms >= 0 ? nui_wsi_get_ticks() + (uint64_t)timeout_ms : 0;
    for (;;) {
        pump_x();
        dispatch_sources();
        drain_user_pipe();
        int next_timer = fire_timers();
        if (pop_event(event)) return 1;

        int wait = -1;
        if (timeout_ms >= 0) {
            uint64_t now = nui_wsi_get_ticks();
            if (now >= deadline) break;
            wait = (int)(deadline - now);
        }
        if (next_timer >= 0 && (wait < 0 || next_timer < wait)) wait = next_timer;

        XFlush(global_dpy);
        int xfd = ConnectionNumber(global_dpy);
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(xfd, &fds);
        FD_SET(user_pipe[0], &fds);
        int maxfd = xfd > user_pipe[0] ? xfd : user_pipe[0];
        if (wake_fd >= 0) {
            FD_SET(wake_fd, &fds);
            if (wake_fd > maxfd) maxfd = wake_fd;
        }
        add_source_fds(&fds, &maxfd);
        struct timeval tv, *tvp = NULL;
        if (wait >= 0) {
            tv.tv_sec = wait / 1000;
            tv.tv_usec = (wait % 1000) * 1000;
            tvp = &tv;
        }
        int n = select(maxfd + 1, &fds, NULL, NULL, tvp);
        if (n < 0 && errno != EINTR) break;
        if (n > 0 && wake_fd >= 0 && FD_ISSET(wake_fd, &fds)) break; // the event backend has input
    }
    memset(event, 0, sizeof(*event));
    event->type = NUI_EVT_TYPE_NONE;
    return 0;
}

int nui__evt_native_wait_event(NuiEvent* event) {
    if (!event) return 0;
    if (pop_event(event)) return 1;
    if (!global_dpy) return 0;
    // Same loop as WaitEventTimeout, without a deadline.
    return nui__evt_native_wait_event_timeout(event, -1, NUI__EVT_NO_WAKE);
}

int nui__evt_native_poll_event(NuiEvent* event) {
    if (!event) return 0;

    if (pop_event(event)) {
        return 1;
    }

    if (!global_dpy) return 0;

    pump_x();
    dispatch_sources();
    drain_user_pipe();
    fire_timers();
    return pop_event(event);
}

uint32_t* nui_wsi_get_backbuffer(NuiWindow* win, int* width, int* height) {
    if (!win) return NULL;
    if (width) *width = win->width;
    if (height) *height = win->height;
    return win->backbuffer;
}

void nui_wsi_present(NuiWindow* win) {
    if (!win || !win->dpy || !win->win || !win->gc || !win->ximage) return;
    Display* dpy = (Display*)win->dpy;
    Window w = (Window)win->win;
    GC gc = (GC)win->gc;
    XImage* ximage = (XImage*)win->ximage;
#ifdef NUI_WSI_X11_SHM
    if (win->use_shm) {
        XShmPutImage(dpy, w, gc, ximage, 0, 0, 0, 0, (unsigned)win->width, (unsigned)win->height, False);
        // Wait until the X server finishes reading the shared backbuffer so the
        // next frame's clear/draw cannot race with XShmPutImage and flash black.
        XSync(dpy, False);
        return;
    }
#endif
    XPutImage(dpy, w, gc, ximage, 0, 0, 0, 0, (unsigned)win->width, (unsigned)win->height);
    XFlush(dpy);
}

#ifdef NUI_WSI_X11_EXTERNAL_DIALOGS

int nui_wsi_show_message_box(NuiWindow* parent, const char* title, const wchar_t* text, const wchar_t** buttons, int num_buttons) {
    // Map to MessageBox-X11 buttons
    X11_Button* x11_buttons = (X11_Button*)malloc(num_buttons * sizeof(X11_Button));
    if (!x11_buttons) return -1;
    
    for (int i = 0; i < num_buttons; i++) {
        x11_buttons[i].label = (wchar_t*)buttons[i];
        x11_buttons[i].result = i;
    }
    
    int res = Messagebox(title, text, x11_buttons, num_buttons);
    free(x11_buttons);
    return res;
}

char* nui_wsi_show_open_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    if (!parent) return NULL;
    Display* dpy = (Display*)parent->dpy;
    Window parent_win = (Window)parent->win;
    
    x_fib_configure(1, title ? title : "Abrir archivo");
    x_fib_show(dpy, parent_win, 0, 0);
    
    XEvent xev;
    while (x_fib_status() == 0) {
        XNextEvent(dpy, &xev);
        x_fib_handle_events(dpy, &xev);
    }
    
    if (x_fib_status() > 0) {
        return x_fib_filename(); // Caller must free this
    }
    return NULL;
}

char* nui_wsi_show_save_file_dialog(NuiWindow* parent, const char* title, const char* filter) {
    return nui_wsi_show_save_file_dialog_ex(parent, title, filter, NULL);
}

char* nui_wsi_show_save_file_dialog_ex(NuiWindow* parent, const char* title, const char* filter, const char* default_ext) {
    // simple open dialog can be used for saving too on basic X11, or configuring sofd for save
    if (!parent) return NULL;
    Display* dpy = (Display*)parent->dpy;
    Window parent_win = (Window)parent->win;
    
    x_fib_configure(1, title ? title : "Guardar archivo");
    x_fib_show(dpy, parent_win, 0, 0);
    
    XEvent xev;
    while (x_fib_status() == 0) {
        XNextEvent(dpy, &xev);
        x_fib_handle_events(dpy, &xev);
    }
    
    if (x_fib_status() > 0) {
        char* path = x_fib_filename(); // Caller must free
        // sofd knows no default extension: add it to the chosen path here.
        if (path && default_ext) {
            size_t cap = strlen(path) + strlen(default_ext) + 2;
            char* longer = (char*)realloc(path, cap);
            if (longer) {
                path = longer;
                nui__wsi_append_default_ext(path, cap, default_ext);
            }
        }
        return path;
    }
    return NULL;
}

#endif // NUI_WSI_X11_EXTERNAL_DIALOGS
// Without NUI_WSI_X11_EXTERNAL_DIALOGS the dialogs are in nui_wsi_x11_dialogs.c.


// UTF-8 <-> wchar_t (UTF-32 here), independent of the C locale (mbstowcs
// needs setlocale and fails on non-ASCII in the default "C" locale). Like
// the Win32 versions: the result is NUL-terminated and the return value
// counts the terminator; invalid UTF-8 bytes become U+FFFD.
int nui_wsi_utf8_to_wide(const char* utf8, wchar_t* wide, int max_wide_chars) {
    if (!utf8 || !wide || max_wide_chars <= 0) return 0;
    const unsigned char* s = (const unsigned char*)utf8;
    int n = 0;
    while (*s && n < max_wide_chars - 1) {
        unsigned c = *s, cp, need;
        if (c < 0x80)      { cp = c; need = 0; }
        else if (c >= 0xC2 && c < 0xE0) { cp = c & 0x1F; need = 1; }
        else if (c >= 0xE0 && c < 0xF0) { cp = c & 0x0F; need = 2; }
        else if (c >= 0xF0 && c < 0xF5) { cp = c & 0x07; need = 3; }
        else { wide[n++] = 0xFFFD; s++; continue; }
        s++;
        unsigned i = 0;
        for (; i < need && (*s & 0xC0) == 0x80; i++, s++) cp = (cp << 6) | (*s & 0x3F);
        if (i < need || (need == 2 && cp < 0x800) || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)) ||
            (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
        wide[n++] = (wchar_t)cp;
    }
    wide[n] = 0;
    return n + 1;
}

int nui_wsi_wide_to_utf8(const wchar_t* wide, char* utf8, int max_utf8_bytes) {
    if (!wide || !utf8 || max_utf8_bytes <= 0) return 0;
    int n = 0;
    for (; *wide; wide++) {
        unsigned cp = (unsigned)*wide;
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
        int len = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (n + len > max_utf8_bytes - 1) break;
        if (len == 1) utf8[n++] = (char)cp;
        else if (len == 2) { utf8[n++] = (char)(0xC0 | (cp >> 6)); utf8[n++] = (char)(0x80 | (cp & 0x3F)); }
        else if (len == 3) { utf8[n++] = (char)(0xE0 | (cp >> 12)); utf8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); utf8[n++] = (char)(0x80 | (cp & 0x3F)); }
        else { utf8[n++] = (char)(0xF0 | (cp >> 18)); utf8[n++] = (char)(0x80 | ((cp >> 12) & 0x3F)); utf8[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); utf8[n++] = (char)(0x80 | (cp & 0x3F)); }
    }
    utf8[n] = 0;
    return n + 1;
}

// X11/Linux implementation of NuiProcess
struct NuiProcess {
    int pid;
    int pty_fd;
};

char* nui_wsi_search_path(const char* filename) {
    if (!filename || !*filename) return NULL;
    if (strchr(filename, '/')) {
        if (access(filename, X_OK) == 0) {
            return strdup(filename);
        }
        return NULL;
    }
    
    char* path_env = getenv("PATH");
    if (!path_env) return NULL;
    
    char* path_copy = strdup(path_env);
    if (!path_copy) return NULL;
    char* dir = strtok(path_copy, ":");
    char full_path[512];
    
    while (dir != NULL) {
        // A path that does not fit is skipped, not checked truncated.
        int n = snprintf(full_path, sizeof(full_path), "%s/%s", dir, filename);
        if (n > 0 && (size_t)n < sizeof(full_path) && access(full_path, X_OK) == 0) {
            free(path_copy);
            return strdup(full_path);
        }
        dir = strtok(NULL, ":");
    }
    
    free(path_copy);
    return NULL;
}

NuiProcess* nui_wsi_spawn_process(const char* shell_command) {
    char* full_path = nui_wsi_search_path(shell_command);
    if (!full_path) return NULL;
    
    int master_fd;
    pid_t pid = forkpty(&master_fd, NULL, NULL, NULL);
    
    if (pid < 0) {
        free(full_path);
        return NULL;
    }
    
    if (pid == 0) {
        char* args[] = { full_path, NULL };
        execvp(full_path, args);
        exit(127);
    }
    
    free(full_path);
    
    // Set non-blocking read
    int flags = fcntl(master_fd, F_GETFL, 0);
    fcntl(master_fd, F_SETFL, flags | O_NONBLOCK);
    
    NuiProcess* proc = (NuiProcess*)malloc(sizeof(NuiProcess));
    if (!proc) {
        close(master_fd);
        kill(pid, SIGKILL);
        return NULL;
    }
    proc->pid = pid;
    proc->pty_fd = master_fd;
    
    return proc;
}

int nui_wsi_read_process(NuiProcess* proc, char* buffer, int max_len) {
    if (!proc || proc->pty_fd < 0) return -1;
    if (!buffer || max_len <= 0) return 0;
    
    ssize_t bytes_read = read(proc->pty_fd, buffer, (size_t)max_len);
    if (bytes_read < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        return -1;
    }
    return (int)bytes_read;
}

int nui_wsi_write_process(NuiProcess* proc, const char* buffer, int len) {
    if (!proc || proc->pty_fd < 0) return -1;
    if (!buffer || len <= 0) return 0;
    
    ssize_t bytes_written = write(proc->pty_fd, buffer, (size_t)len);
    if (bytes_written < 0) return -1;
    
    return (int)bytes_written;
}

void nui_wsi_close_process(NuiProcess* proc) {
    if (!proc) return;
    if (proc->pty_fd >= 0) close(proc->pty_fd);
    if (proc->pid > 0) {
        kill(proc->pid, SIGKILL);
        // SIGKILL is asynchronous: wait for the child, or it stays a zombie.
        int status;
        while (waitpid(proc->pid, &status, 0) < 0 && errno == EINTR) {}
    }
    free(proc);
}

#endif // _WIN32
