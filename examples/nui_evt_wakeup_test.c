// Automated checks for nui_evt_wakeup, Win32 and X11: another thread wakes
// the main thread blocked in nui_evt_wait_timeout / nui_evt_wait, the wait
// returns early with the NUI_EVT_USER_WAKEUP event, and wakeups coalesce (a
// thread calling it in a tight loop neither floods the queue nor blocks).
// Never shows the windows.
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_evt_wakeup_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_evt_wakeup_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_evt_wakeup_test.c build/libnativegui.a -lX11 -lm -lpthread -o build/nui_evt_wakeup_test
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <string.h>
#include "nui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- threads -------------------------------------------------------------- */

typedef struct {
    NuiWindow* win;
    int delay_ms;   // before the first call
    int count;      // nui_evt_wakeup calls
    volatile int done;
} Waker;

static void sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    usleep((useconds_t)ms * 1000);
#endif
}

static void waker_body(Waker* w) {
    sleep_ms(w->delay_ms);
    for (int i = 0; i < w->count; i++) nui_evt_wakeup(w->win);
    w->done = 1;
}

#ifdef _WIN32
typedef HANDLE Thread;
static DWORD WINAPI waker_main(LPVOID p) { waker_body((Waker*)p); return 0; }
static Thread start(Waker* w) { return CreateThread(NULL, 0, waker_main, w, 0, NULL); }
static void join(Thread t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
#else
typedef pthread_t Thread;
static void* waker_main(void* p) { waker_body((Waker*)p); return NULL; }
static Thread start(Waker* w) { pthread_t t; pthread_create(&t, NULL, waker_main, w); return t; }
static void join(Thread t) { pthread_join(t, NULL); }
#endif

static int is_wakeup(const NuiEvent* ev, NuiWindow* w) {
    return ev->type == NUI_EVT_TYPE_USER && ev->user.code == NUI_EVT_USER_WAKEUP && ev->user.data == NULL && ev->window == w;
}

// Takes every queued event; counts the wakeups of w and the user events
// with code (for w).
static void drain(NuiWindow* w, int* wakeups, int code, int* coded) {
    NuiEvent ev;
    while (nui_evt_poll(&ev)) {
        if (is_wakeup(&ev, w)) (*wakeups)++;
        else if (coded && ev.type == NUI_EVT_TYPE_USER && ev.user.code == code && ev.window == w) (*coded)++;
    }
}

int main(void) {
    NuiWindow* w = nui_wsi_create_window("nui_evt_wakeup_test", 160, 100);
    NuiWindow* w2 = nui_wsi_create_window("nui_evt_wakeup_test 2", 160, 100);
    if (!w || !w2) { printf("FAIL: no window\n"); return 1; }
    NuiEvent ev = {0};
    int n = 0;
    drain(w, &n, 0, NULL);

    /* a thread wakes nui_evt_wait_timeout long before its timeout */
    Waker k = { w, 60, 1, 0 };
    Thread t = start(&k);
    uint64_t t0 = nui_wsi_get_ticks();
    int got = 0, r = 0;
    while (!got && nui_wsi_get_ticks() - t0 < 5000) {
        r = nui_evt_wait_timeout(&ev, 5000);
        if (r && is_wakeup(&ev, w)) got = 1;
    }
    uint64_t dt = nui_wsi_get_ticks() - t0;
    join(t);
    CHECK(got && r == 1, "nui_evt_wait_timeout(5000) returns the wakeup (r %d, type %d, code %d)", r, ev.type, ev.user.code);
    CHECK(dt >= 40 && dt < 2000, "it returned early: after %llu ms (woken at ~60)", (unsigned long long)dt);

    /* ... and nui_evt_wait, which has no timeout (a 3 s timer guards the test) */
    nui_wsi_set_timer(w, 99, 3000);
    Waker k2 = { w, 60, 1, 0 };
    t = start(&k2);
    t0 = nui_wsi_get_ticks();
    int timer = 0;
    got = 0;
    while (!got && !timer && nui_evt_wait(&ev)) {
        if (is_wakeup(&ev, w)) got = 1;
        if (ev.type == NUI_EVT_TYPE_TIMER && ev.timer.id == 99) timer = 1;
    }
    dt = nui_wsi_get_ticks() - t0;
    join(t);
    nui_wsi_kill_timer(w, 99);
    CHECK(got && !timer && dt < 2000, "nui_evt_wait woken by the thread after %llu ms (timer fired: %d)", (unsigned long long)dt, timer);

    /* coalescing: many calls before the loop runs -> one event */
    for (int i = 0; i < 1000; i++) nui_evt_wakeup(w);
    n = 0;
    drain(w, &n, 0, NULL);
    CHECK(n == 1, "1000 calls before the loop ran -> 1 wakeup (%d)", n);
    nui_evt_wakeup(w);
    n = 0;
    drain(w, &n, 0, NULL);
    CHECK(n == 1, "the next call after delivery wakes again (%d)", n);

    /* order with user events is kept, and they are not coalesced */
    nui_evt_post_user(w, 7, NULL);
    nui_evt_wakeup(w);
    nui_evt_post_user(w, 8, NULL);
    nui_evt_post_user(w, 8, NULL);
    int seq[4] = { 0 }, ns = 0;
    while (ns < 4 && nui_evt_poll(&ev))
        if (ev.type == NUI_EVT_TYPE_USER && ev.window == w) seq[ns++] = ev.user.code;
    CHECK(ns == 4 && seq[0] == 7 && seq[1] == NUI_EVT_USER_WAKEUP && seq[2] == 8 && seq[3] == 8,
          "user 7, wakeup, user 8, user 8 in order (%d events)", ns);

    /* per window: a pending wakeup of w does not swallow one for w2 */
    nui_evt_wakeup(w);
    nui_evt_wakeup(w2);
    nui_evt_wakeup(w);
    int n1 = 0, n2 = 0;
    while (nui_evt_poll(&ev)) {
        if (is_wakeup(&ev, w)) n1++;
        if (is_wakeup(&ev, w2)) n2++;
    }
    CHECK(n1 == 1 && n2 == 1, "one wakeup each for two windows (%d, %d)", n1, n2);

    /* a thread hammering it while the main thread waits: never blocks, the
       queue does not fill, a user event posted meanwhile is not lost */
    Waker h = { w, 0, 200000, 0 };
    t = start(&h);
    nui_evt_post_user(w, 42, NULL);
    int wakeups = 0, user42 = 0;
    t0 = nui_wsi_get_ticks();
    while (nui_wsi_get_ticks() - t0 < 10000) {
        if (nui_evt_wait_timeout(&ev, 20)) {
            if (is_wakeup(&ev, w)) wakeups++;
            else if (ev.type == NUI_EVT_TYPE_USER && ev.user.code == 42) user42++;
        } else if (h.done) {
            break;
        }
    }
    int finished = h.done;
    join(t);
    drain(w, &wakeups, 42, &user42);
    CHECK(finished, "200000 calls from a thread finished while the loop ran");
    CHECK(wakeups >= 1 && wakeups < 200000, "they coalesced into %d wakeups", wakeups);
    CHECK(user42 == 1, "the user event posted meanwhile arrived once (%d)", user42);

    /* robustness */
    nui_evt_wakeup(NULL);
    CHECK(!nui_evt_poll(&ev), "nui_evt_wakeup(NULL) queues nothing (%d)", ev.type);

    nui_wsi_destroy_window(w2);
    nui_wsi_destroy_window(w);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
