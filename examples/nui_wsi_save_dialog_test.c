// ctest-label: visible  (maps the X11 save dialog; read by CMakeLists.txt)
// Automated checks for nui_wsi_show_save_file_dialog_ex (default extension).
//   - Both platforms: nui__wsi_append_default_ext, the rule the X11 dialogs use,
//     as a pure function.
//   - X11: the built-in save dialog, driven by a helper thread with its own
//     X connection that types into it (as nui_wsi_dialog_test does). Needs a
//     display and a font (NUI_FONT or NUI_TEST_FONT, or a system DejaVu...).
//   - Win32 with --native: the system dialog. A helper thread finds it by
//     title, puts a path in its file name box and presses Save. It shows a
//     dialog for a moment, hence opt-in.
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_wsi_save_dialog_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_wsi_save_dialog_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_wsi_save_dialog_test.c build/libnativegui.a -lX11 -lm -lpthread -o build/nui_wsi_save_dialog_test
#ifdef _WIN32
#include <windows.h>
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_internal.h" // nui__wsi_append_default_ext

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the rule, as a pure function ----------------------------------------- */

// path -> expected (NULL = unchanged), with ext, in a 256-byte buffer.
static void ext_case(const char* path, const char* ext, const char* expected) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", path);
    int r = nui__wsi_append_default_ext(buf, sizeof(buf), ext);
    const char* want = expected ? expected : path;
    CHECK(r == (expected ? 1 : 0) && strcmp(buf, want) == 0, "\"%s\" + \"%s\" -> \"%s\" (got \"%s\", %d)",
          path, ext ? ext : "(null)", want, buf, r);
}

static void pure_tests(void) {
    ext_case("notes", "png", "notes.png");
    ext_case("notes", ".png", "notes.png");
    ext_case("notes", "..png", "notes.png");
    ext_case("mi_boceto", "excalidraw", "mi_boceto.excalidraw");
    ext_case("notes.txt", "png", NULL);
    ext_case("archive.tar", "gz", NULL);
    ext_case("v1.2", "png", NULL);
    ext_case("notes.", "png", NULL);                    // trailing dot: kept
    ext_case(".notes", "png", ".notes.png");            // leading dot: no extension
    ext_case("..", "png", NULL);
    ext_case("", "png", NULL);
    ext_case("/tmp/sub/", "png", NULL);                 // no file name
    ext_case("/tmp/my.dir/notes", "png", "/tmp/my.dir/notes.png"); // dots of folders do not count
    ext_case("/tmp/my.dir/notes.txt", "png", NULL);
    ext_case("r\xc3\xa9sum\xc3\xa9", "pdf", "r\xc3\xa9sum\xc3\xa9.pdf"); // UTF-8 name
    ext_case("notes", NULL, NULL);
    ext_case("notes", "", NULL);
    ext_case("notes", ".", NULL);
#ifdef _WIN32
    ext_case("C:\\my.dir\\notes", "png", "C:\\my.dir\\notes.png");
    ext_case("C:\\dir\\notes.txt", "png", NULL);
    ext_case("C:notes", "png", "C:notes.png");
#else
    ext_case("my.dir\\notes", "png", NULL); // '\' is part of a file name here
#endif
    // Size limit: exact fit, one byte short (unchanged, -1).
    char fit[10] = "notes";
    CHECK(nui__wsi_append_default_ext(fit, sizeof(fit), "png") == 1 && strcmp(fit, "notes.png") == 0, "exact fit: %s", fit);
    char tiny[9] = "notes";
    CHECK(nui__wsi_append_default_ext(tiny, sizeof(tiny), "png") == -1 && strcmp(tiny, "notes") == 0, "too small -> -1, unchanged: %s", tiny);
}

#ifndef _WIN32
/* ---- X11: the built-in dialog, typed into by "the user" ------------------- */

// Only windows of this process: under ctest -j the other dialog test runs on
// the same display and its dialogs have the same titles ("Confirm"); typing
// into the other process's dialog left ours open for good. libnativegui
// sets _NET_WM_PID on its windows.
static int ours(Display* d, Window w) {
    Atom type; int fmt; unsigned long n = 0, after; unsigned char* data = NULL;
    int mine = 0;
    if (XGetWindowProperty(d, w, XInternAtom(d, "_NET_WM_PID", False), 0, 1, False, XA_CARDINAL,
                           &type, &fmt, &n, &after, &data) == Success && data) {
        mine = n == 1 && fmt == 32 && (pid_t)*(long*)data == getpid();
        XFree(data);
    }
    return mine;
}

// The first viewable window of this process with that title (the message
// box measures its text in a hidden window with the same title).
static Window find_by_name(Display* d, Window w, const char* name) {
    char* wn = NULL;
    if (XFetchName(d, w, &wn) && wn) {
        int eq = strcmp(wn, name) == 0;
        XFree(wn);
        XWindowAttributes a;
        if (eq && ours(d, w) && XGetWindowAttributes(d, w, &a) && a.map_state == IsViewable) return w;
    }
    Window root, parent, *kids = NULL;
    unsigned n = 0;
    if (!XQueryTree(d, w, &root, &parent, &kids, &n)) return 0;
    Window found = 0;
    for (unsigned i = 0; i < n && !found; i++) found = find_by_name(d, kids[i], name);
    if (kids) XFree(kids);
    return found;
}

static Window wait_window(Display* d, const char* name) {
    for (int i = 0; i < 400; i++) { // 20 s, as in nui_wsi_dialog_test: a busy machine needs more than 5
        Window w = find_by_name(d, DefaultRootWindow(d), name);
        if (w) {
            XWindowAttributes a;
            if (XGetWindowAttributes(d, w, &a) && a.map_state == IsViewable) {
                usleep(250 * 1000); // let it draw its first frame
                return w;
            }
        }
        usleep(50 * 1000);
    }
    return 0;
}

// When the press closes the dialog the release goes to a gone window and
// libnativegui's (per-process) X error handler prints a BadWindow: expected.
static void send_key(Display* d, Window w, KeySym ks, unsigned state) {
    XEvent e;
    memset(&e, 0, sizeof(e));
    e.xkey.type = KeyPress;
    e.xkey.display = d;
    e.xkey.window = w;
    e.xkey.root = DefaultRootWindow(d);
    e.xkey.keycode = XKeysymToKeycode(d, ks);
    e.xkey.state = state;
    e.xkey.same_screen = True;
    XSendEvent(d, w, True, KeyPressMask, &e);
    e.xkey.type = KeyRelease;
    XSendEvent(d, w, True, KeyReleaseMask, &e);
    XFlush(d);
    usleep(30 * 1000);
}

static void type_text(Display* d, Window w, const char* s) {
    for (; *s; s++) {
        KeySym ks = (*s == '.') ? XK_period : (*s == '_') ? XK_underscore : (KeySym)(unsigned char)*s;
        send_key(d, w, ks, *s == '_' ? ShiftMask : 0);
    }
}

typedef struct { const char* title; const char* text; const char* confirm_title; int ok, confirmed; } Script;

static void* user(void* p) {
    Script* sc = (Script*)p;
    Display* d = XOpenDisplay(NULL);
    if (!d) return NULL;
    Window w = wait_window(d, sc->title);
    if (w) {
        type_text(d, w, sc->text);
        send_key(d, w, XK_Return, 0);
        sc->ok = 1;
        if (sc->confirm_title) {
            Window c = wait_window(d, sc->confirm_title);
            if (c) send_key(d, c, XK_Return, 0); // Replace
            sc->confirmed = c != 0;
        }
    }
    XCloseDisplay(d);
    return NULL;
}

// Runs the Ex dialog (or the plain one when ext is "-") while "the user"
// types name + Enter; returns the result (malloc'd or NULL).
static char* save_as(NuiWindow* owner, Script* sc, const char* ext) {
    pthread_t t;
    pthread_create(&t, NULL, user, sc);
    char* r = strcmp(ext ? ext : "", "-") == 0
        ? nui_wsi_show_save_file_dialog(owner, sc->title, NULL)
        : nui_wsi_show_save_file_dialog_ex(owner, sc->title, "Drawings|*.excalidraw|All files|*.*", ext);
    pthread_join(t, NULL);
    return r;
}

static void dialog_tests(void) {
    // The X11 dialogs read $NUI_FONT (or the old $GW_FONT); without either,
    // they get the test font.
    const char* tf = getenv("NUI_TEST_FONT");
    if (!tf || !*tf) tf = getenv("GW_TEST_FONT");
    if (!getenv("NUI_FONT") && !getenv("GW_FONT") && tf && *tf) setenv("NUI_FONT", tf, 1);
    NuiWindow* main_w = nui_wsi_create_window("nui_wsi_save_dialog_test main", 200, 120);
    CHECK(main_w != NULL, "main window");
    if (!main_w) return;
    char tmpl[] = "/tmp/nui_wsi_save_dialog_test_XXXXXX";
    char* dir = mkdtemp(tmpl);
    CHECK(dir != NULL, "temp dir");
    if (!dir || chdir(dir) != 0) return;
    char real[512], want[600], path[600];
    if (!realpath(dir, real)) snprintf(real, sizeof(real), "%s", dir);
    snprintf(path, sizeof(path), "%s/a.excalidraw", real);
    FILE* f = fopen(path, "w");
    if (f) { fputs("x", f); fclose(f); }

    Script s1 = { "Save ext 1", "mi_boceto", NULL, 0, 0 };
    char* got = save_as(main_w, &s1, "excalidraw");
    snprintf(want, sizeof(want), "%s/mi_boceto.excalidraw", real);
    CHECK(s1.ok && got && strcmp(got, want) == 0, "name without extension gets it: %s (got %s)", want, got ? got : "(null)");
    free(got);

    Script s2 = { "Save ext 2", "notes.txt", NULL, 0, 0 };
    got = save_as(main_w, &s2, "excalidraw");
    snprintf(want, sizeof(want), "%s/notes.txt", real);
    CHECK(s2.ok && got && strcmp(got, want) == 0, "name with an extension is kept: %s (got %s)", want, got ? got : "(null)");
    free(got);

    Script s3 = { "Save ext 3", "a", "Confirm", 0, 0 };
    got = save_as(main_w, &s3, "excalidraw");
    snprintf(want, sizeof(want), "%s/a.excalidraw", real);
    CHECK(s3.confirmed && got && strcmp(got, want) == 0,
          "\"a\" when a.excalidraw exists asks to replace it, Enter = Replace (got %s, asked %d)", got ? got : "(null)", s3.confirmed);
    free(got);

    Script s4 = { "Save ext 4", "pic", NULL, 0, 0 };
    got = save_as(main_w, &s4, ".png");
    snprintf(want, sizeof(want), "%s/pic.png", real);
    CHECK(s4.ok && got && strcmp(got, want) == 0, "\".png\" works like \"png\": %s (got %s)", want, got ? got : "(null)");
    free(got);

    Script s5 = { "Save ext 5", "plain", NULL, 0, 0 };
    got = save_as(main_w, &s5, NULL);
    snprintf(want, sizeof(want), "%s/plain", real);
    CHECK(s5.ok && got && strcmp(got, want) == 0, "Ex with NULL adds nothing: %s (got %s)", want, got ? got : "(null)");
    free(got);

    Script s6 = { "Save ext 6", "old", NULL, 0, 0 };
    got = save_as(main_w, &s6, "-");
    snprintf(want, sizeof(want), "%s/old", real);
    CHECK(s6.ok && got && strcmp(got, want) == 0, "nui_wsi_show_save_file_dialog unchanged: %s (got %s)", want, got ? got : "(null)");
    free(got);

    remove(path);
    rmdir(real);
    nui_wsi_destroy_window(main_w);
}

#else
/* ---- Win32 --native: the system dialog -------------------------------------- */

typedef struct { const wchar_t* title; wchar_t path[MAX_PATH]; int ok; } NativeScript;

typedef struct { HWND edit; } EditSearch;

static int class_is(HWND h, const wchar_t* name) {
    wchar_t cls[64];
    return h && GetClassNameW(h, cls, 64) && wcscmp(cls, name) == 0;
}

// The file name box of the Vista+ dialog: a visible Edit in a ComboBox in a
// FloatNotifySink (the address bar's Edit is in a ComboBoxEx32).
static BOOL CALLBACK find_name_edit(HWND h, LPARAM lp) {
    if (!class_is(h, L"Edit") || !IsWindowVisible(h)) return TRUE;
    HWND combo = GetParent(h);
    if (class_is(combo, L"ComboBox") && class_is(GetParent(combo), L"FloatNotifySink")) {
        ((EditSearch*)lp)->edit = h;
        return FALSE;
    }
    return TRUE;
}

// Waits for the dialog and its file name box (it builds them in steps),
// types the path and presses Save. If that fails it cancels the dialog,
// so the test cannot hang.
static DWORD WINAPI native_user(LPVOID p) {
    NativeScript* sc = (NativeScript*)p;
    HWND dlg = NULL;
    for (int i = 0; i < 150 && !sc->ok; i++) { // 15 s
        Sleep(100);
        if (!dlg) dlg = FindWindowW(L"#32770", sc->title);
        if (!dlg) continue;
        EditSearch es = { NULL };
        EnumChildWindows(dlg, find_name_edit, (LPARAM)&es);
        if (!es.edit) continue;
        Sleep(200);
        SendMessageW(es.edit, WM_SETTEXT, 0, (LPARAM)sc->path);
        SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), (LPARAM)GetDlgItem(dlg, IDOK));
        sc->ok = 1;
    }
    // Still open (not filled in, or Save did not close it): cancel it.
    for (int i = 0; i < 50 && dlg && IsWindow(dlg); i++) Sleep(100);
    if (dlg && IsWindow(dlg)) { sc->ok = 0; PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0); }
    return 0;
}

static char* native_save(const char* title, const char* typed_utf8, const char* ext) {
    NativeScript sc;
    memset(&sc, 0, sizeof(sc));
    wchar_t wtitle[128];
    nui_wsi_utf8_to_wide(title, wtitle, 128);
    sc.title = wtitle;
    nui_wsi_utf8_to_wide(typed_utf8, sc.path, MAX_PATH);
    HANDLE t = CreateThread(NULL, 0, native_user, &sc, 0, NULL);
    char* r = nui_wsi_show_save_file_dialog_ex(NULL, title, "Drawings (*.excalidraw)|*.excalidraw|All files|*.*", ext);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    if (!sc.ok) printf("(dialog \"%s\" not found or not filled in)\n", title);
    return r;
}

static void native_tests(void) {
    char tmp[MAX_PATH], dir[MAX_PATH], typed[MAX_PATH], want[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    snprintf(dir, sizeof(dir), "%snui_wsi_save_dialog_test_%lu", tmp, (unsigned long)GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);

    snprintf(typed, sizeof(typed), "%s\\mi_boceto", dir);
    char* got = native_save("nui_wsi_save_dialog_test 1", typed, "excalidraw");
    snprintf(want, sizeof(want), "%s\\mi_boceto.excalidraw", dir);
    CHECK(got && _stricmp(got, want) == 0, "native: name without extension gets the whole extension: %s (got %s)", want, got ? got : "(null)");
    free(got);

    snprintf(typed, sizeof(typed), "%s\\notes.txt", dir);
    got = native_save("nui_wsi_save_dialog_test 2", typed, ".excalidraw");
    snprintf(want, sizeof(want), "%s\\notes.txt", dir);
    CHECK(got && _stricmp(got, want) == 0, "native: a registered extension is kept (\".ext\" accepted): %s (got %s)", want, got ? got : "(null)");
    free(got);

    snprintf(typed, sizeof(typed), "%s\\plain", dir);
    got = native_save("nui_wsi_save_dialog_test 3", typed, NULL);
    snprintf(want, sizeof(want), "%s\\plain", dir);
    CHECK(got && _stricmp(got, want) == 0, "native: NULL adds nothing: %s (got %s)", want, got ? got : "(null)");
    free(got);

    // Windows' own rule for a name with an unregistered "extension": shown, not checked.
    snprintf(typed, sizeof(typed), "%s\\v1.2", dir);
    got = native_save("nui_wsi_save_dialog_test 4", typed, "excalidraw");
    printf("info: native \"v1.2\" + excalidraw -> %s\n", got ? got : "(null)");
    free(got);

    RemoveDirectoryA(dir);
}
#endif

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    pure_tests();
#ifdef _WIN32
    if (argc > 1 && strcmp(argv[1], "--native") == 0) native_tests();
#else
    dialog_tests();
#endif
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
