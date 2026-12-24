// Automated checks for nui_wsi_accept_files: a drop made as a file manager
// makes it (WM_DROPFILES on Windows; an XDND source on a connection of its own
// on X11) must arrive as one NUI_EVT_TYPE_DROP_FILES with the paths.
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#endif
#include <stdio.h>
#include <string.h>
#include "nui.h"
#include "nui_internal.h"

static int fails = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static int next_drop(NuiEvent* ev) {
    while (nui_evt_poll(ev)) if (ev->type == NUI_EVT_TYPE_DROP_FILES) return 1;
    nui_evt_wait_timeout(ev, 10);
    return ev->type == NUI_EVT_TYPE_DROP_FILES;
}

#ifdef _WIN32
static int drop(NuiWindow* win, NuiEvent* ev) {
    static const wchar_t files[] = L"C:\\docs\\a b.dll\0C:\\docs\\\u00f1and\u00fa.exe\0";
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + sizeof(files));
    DROPFILES* d = (DROPFILES*)GlobalLock(h);
    d->pFiles = sizeof(DROPFILES);
    d->pt.x = 12;
    d->pt.y = 34;
    d->fWide = TRUE;
    memcpy(d + 1, files, sizeof(files));
    GlobalUnlock(h);
    SendMessageW((HWND)win->hwnd, WM_DROPFILES, (WPARAM)h, 0); // (DragFinish frees it)
    for (int i = 0; i < 50; i++) if (next_drop(ev)) return 1;
    return 0;
}
static const char* kFirst = "C:\\docs\\a b.dll";
static const char* kSecond = "C:\\docs\\\xC3\xB1" "and\xC3\xBA.exe";
#else
static void message(Display* d, Window to, const char* type, long a, long b, long c, long e, long f) {
    XEvent x;
    memset(&x, 0, sizeof(x));
    x.xclient.type = ClientMessage;
    x.xclient.window = to;
    x.xclient.message_type = XInternAtom(d, type, False);
    x.xclient.format = 32;
    x.xclient.data.l[0] = a; x.xclient.data.l[1] = b; x.xclient.data.l[2] = c; x.xclient.data.l[3] = e; x.xclient.data.l[4] = f;
    XSendEvent(d, to, False, NoEventMask, &x);
    XFlush(d);
}
static int accepted = -1, finished = -1;
static int drop(NuiWindow* win, NuiEvent* ev) {
    static const char uris[] = "# a comment\r\nfile:///docs/a%20b.dll\r\nhttp://example.com/no\r\nfile://localhost/docs/%C3%B1and%C3%BA.exe\r\n";
    Display* d = XOpenDisplay(NULL);
    Window w = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0), t = (Window)win->win, child;
    Atom sel = XInternAtom(d, "XdndSelection", False), list = XInternAtom(d, "text/uri-list", False);
    XSetSelectionOwner(d, sel, w, CurrentTime);
    int x = 0, y = 0, got = 0;
    XTranslateCoordinates(d, t, DefaultRootWindow(d), 12, 34, &x, &y, &child);
    message(d, t, "XdndEnter", (long)w, 5L << 24, (long)list, 0, 0);
    message(d, t, "XdndPosition", (long)w, 0, (long)x << 16 | y, CurrentTime, (long)XInternAtom(d, "XdndActionCopy", False));
    for (int i = 0; i < 300 && !(got && finished >= 0); i++) {
        if (!got) got = next_drop(ev);
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (e.type == ClientMessage && e.xclient.message_type == XInternAtom(d, "XdndStatus", False)) {
                accepted = (int)(e.xclient.data.l[1] & 1);
                message(d, t, "XdndDrop", (long)w, 0, CurrentTime, 0, 0);
            } else if (e.type == ClientMessage && e.xclient.message_type == XInternAtom(d, "XdndFinished", False)) finished = (int)(e.xclient.data.l[1] & 1);
            else if (e.type == SelectionRequest) {
                XSelectionRequestEvent* q = &e.xselectionrequest;
                XChangeProperty(d, q->requestor, q->property, list, 8, PropModeReplace, (const unsigned char*)uris, sizeof(uris) - 1);
                XEvent r;
                memset(&r, 0, sizeof(r));
                r.xselection.type = SelectionNotify;
                r.xselection.requestor = q->requestor;
                r.xselection.selection = q->selection;
                r.xselection.target = q->target;
                r.xselection.property = q->property;
                r.xselection.time = q->time;
                XSendEvent(d, q->requestor, False, NoEventMask, &r);
                XFlush(d);
            }
        }
    }
    XCloseDisplay(d);
    return got;
}
static const char* kFirst = "/docs/a b.dll";
static const char* kSecond = "/docs/\xC3\xB1" "and\xC3\xBA.exe";
#endif

int main(void) {
    CHECK(nui_wsi_accept_files(NULL, 1) == 0);
    NuiWindow* win = nui_wsi_create_window("drop test", 200, 100);
    if (!win) { printf("SKIP: no display\n"); return 0; }
    CHECK(nui_wsi_accept_files(win, 1) == 1);
    NuiEvent ev;
    int got = drop(win, &ev);
    CHECK(got);
    if (got) {
        CHECK(ev.window == win && ev.drop.count == 2 && ev.drop.x == 12 && ev.drop.y == 34);
        CHECK(strcmp(ev.drop.paths, kFirst) == 0);
        CHECK(strcmp(ev.drop.paths + strlen(ev.drop.paths) + 1, kSecond) == 0);
        nui_wsi_free(ev.drop.paths);
    }
#ifndef _WIN32
    CHECK(accepted == 1 && finished == 1);
#endif
    CHECK(nui_wsi_accept_files(win, 0) == 1);
    nui_wsi_destroy_window(win);
    printf("%d checks, %d failures\n", checks, fails);
    return fails != 0;
}
