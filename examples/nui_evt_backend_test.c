// Automated checks for the pluggable event backend (nui_evt_set_backend),
// Win32 and X11. A test injector (a locked ring buffer, optionally with a
// wake handle: a Win32 event or a POSIX pipe) feeds the GW event loop, in
// merge and replace mode, from the main thread and from a helper thread.
// The native source is exercised with nui_evt_post_user and a timer. Never
// shows the window.
//
// Build (Developer prompt, from the repo root, after building the library):
//   cl /nologo /Iinclude examples\nui_evt_backend_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\nui_evt_backend_test.exe
// Linux (X11):
//   cc -Iinclude examples/nui_evt_backend_test.c build/libnativegui.a -lX11 -lm -lpthread -o build/nui_evt_backend_test
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui_evt_backend.h"   // includes nui.h

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- Test injector: a thread-safe event queue with a wake handle -------- */

typedef struct {
    NuiEvent q[64];
    int head, tail;
    int polls, waits, last_timeout;
#ifdef _WIN32
    CRITICAL_SECTION lock;
    HANDLE wake;            // manual-reset event, set while the queue is not empty
#else
    pthread_mutex_t lock;
    int pipe_fd[2];         // one byte per push; drained when the queue empties
#endif
} Injector;

static Injector inj;

static void inj_init(void) {
    memset(&inj, 0, sizeof(inj));
#ifdef _WIN32
    InitializeCriticalSection(&inj.lock);
    inj.wake = CreateEventW(NULL, TRUE, FALSE, NULL);
#else
    pthread_mutex_init(&inj.lock, NULL);
    if (pipe(inj.pipe_fd) == 0) {
        fcntl(inj.pipe_fd[0], F_SETFL, fcntl(inj.pipe_fd[0], F_GETFL) | O_NONBLOCK);
    }
#endif
}

static void inj_lock(void) {
#ifdef _WIN32
    EnterCriticalSection(&inj.lock);
#else
    pthread_mutex_lock(&inj.lock);
#endif
}

static void inj_unlock(void) {
#ifdef _WIN32
    LeaveCriticalSection(&inj.lock);
#else
    pthread_mutex_unlock(&inj.lock);
#endif
}

static intptr_t inj_handle(void) {
#ifdef _WIN32
    return (intptr_t)inj.wake;
#else
    return (intptr_t)inj.pipe_fd[0];
#endif
}

static void inj_push(NuiEvent ev) {
    inj_lock();
    int next = (inj.head + 1) % 64;
    if (next != inj.tail) {
        inj.q[inj.head] = ev;
        inj.head = next;
    }
#ifdef _WIN32
    SetEvent(inj.wake);
#else
    char b = 1;
    if (write(inj.pipe_fd[1], &b, 1) != 1) {}
#endif
    inj_unlock();
}

static int inj_poll(void* user_data, NuiEvent* ev) {
    (void)user_data;
    inj_lock();
    inj.polls++;
    int got = 0;
    if (inj.tail != inj.head) {
        *ev = inj.q[inj.tail];
        inj.tail = (inj.tail + 1) % 64;
        got = 1;
    }
    if (inj.tail == inj.head) {
        // Empty: consume what signals the wake handle.
#ifdef _WIN32
        ResetEvent(inj.wake);
#else
        char buf[64];
        while (read(inj.pipe_fd[0], buf, sizeof(buf)) > 0) {}
#endif
    }
    inj_unlock();
    return got;
}

// For NUI_EVT_BACKEND_REPLACE: blocks on the wake handle.
static int inj_wait(void* user_data, NuiEvent* ev, int timeout_ms) {
    inj.waits++;
    inj.last_timeout = timeout_ms;
    if (inj_poll(user_data, ev)) return 1;
#ifdef _WIN32
    WaitForSingleObject(inj.wake, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms);
#else
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(inj.pipe_fd[0], &fds);
    struct timeval tv, *tvp = NULL;
    if (timeout_ms >= 0) {
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        tvp = &tv;
    }
    select(inj.pipe_fd[0] + 1, &fds, NULL, NULL, tvp);
#endif
    return inj_poll(user_data, ev);
}

static void set_injector(int flags, int with_wait) {
    NuiEventBackend b;
    memset(&b, 0, sizeof(b));
    b.poll_event = inj_poll;
    b.wait_event = with_wait ? inj_wait : NULL;
    b.user_data = &inj;
    b.flags = flags;
    b.wake_handle = (flags & NUI_EVT_BACKEND_WAKE_HANDLE) ? inj_handle() : 0;
    nui_evt_set_backend(&b);
    inj.polls = inj.waits = 0;
}

static NuiEvent key_event(NuiWindow* w, int keycode) {
    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_KEY_DOWN;
    ev.window = w;
    ev.key.keycode = keycode;
    return ev;
}

/* ---- Helper thread: pushes an injected event or posts a user event ------ */

typedef struct { int delay_ms; int inject; NuiEvent ev; NuiWindow* win; int code; } Job;

static void sleep_ms(int ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}

#ifdef _WIN32
static DWORD WINAPI job_thread(LPVOID p) {
#else
static void* job_thread(void* p) {
#endif
    Job* j = (Job*)p;
    sleep_ms(j->delay_ms);
    if (j->inject) inj_push(j->ev);
    else nui_evt_post_user(j->win, j->code, NULL);
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

#ifdef _WIN32
typedef HANDLE Thread;
static Thread start_job(Job* j) { return CreateThread(NULL, 0, job_thread, j, 0, NULL); }
static void join(Thread t) { if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); } }
#else
typedef pthread_t Thread;
static Thread start_job(Job* j) { pthread_t t; pthread_create(&t, NULL, job_thread, j); return t; }
static void join(Thread t) { pthread_join(t, NULL); }
#endif

// Waits for an event of this type (others are skipped).
static int wait_for(NuiEvent* ev, NuiEventType type, int timeout_ms) {
    uint64_t end = nui_wsi_get_ticks() + timeout_ms;
    while (nui_wsi_get_ticks() < end) {
        int left = (int)(end - nui_wsi_get_ticks());
        if (nui_evt_wait_timeout(ev, left > 0 ? left : 0) && ev->type == type) return 1;
    }
    return 0;
}

static void drain(void) {
    NuiEvent ev;
    while (nui_evt_poll(&ev)) {}
}

/* ---- A wrapping backend: reads the native source from inside the callback */

static int wrapped_calls = 0;
static int wrap_poll(void* user_data, NuiEvent* ev) {
    (void)user_data;
    wrapped_calls++;
    if (!nui_evt_poll(ev)) return 0;   // native, not this backend again
    if (ev->type == NUI_EVT_TYPE_USER) ev->user.code += 100;
    return 1;
}

static int oneshot_poll(void* user_data, NuiEvent* ev) {
    nui_evt_set_backend(NULL);          // removes itself from inside the callback
    *ev = key_event((NuiWindow*)user_data, 'Z');
    return 1;
}

int main(void) {
    NuiEvent ev;
    NuiEventBackend b;
    inj_init();

    // API: nothing installed by default; a NULL poll_event installs nothing.
    memset(&b, 0x5A, sizeof(b));
    CHECK(nui_evt_get_backend(&b) == 0 && b.poll_event == NULL && b.flags == 0, "no backend by default");
    CHECK(nui_evt_get_backend(NULL) == 0, "GetEventBackend(NULL)");
    memset(&b, 0, sizeof(b));
    nui_evt_set_backend(&b);
    CHECK(nui_evt_get_backend(NULL) == 0, "a NULL poll_event installs nothing");

    NuiWindow* w = nui_wsi_create_window("event backend test", 160, 100);
    if (!w) { printf("FAIL: no window\n"); return 1; }
    drain();

    // ---- Merge mode, polling -------------------------------------------
    set_injector(NUI_EVT_BACKEND_MERGE, 0);
    CHECK(nui_evt_get_backend(&b) == 1 && b.poll_event == inj_poll && b.user_data == &inj && b.flags == NUI_EVT_BACKEND_MERGE, "backend copied");
    inj_push(key_event(w, 'A'));
    NuiEvent mv;
    memset(&mv, 0, sizeof(mv));
    mv.type = NUI_EVT_TYPE_MOUSE_MOTION;
    mv.mouse_motion.x = 5;
    mv.mouse_motion.y = 6;
    inj_push(mv);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'A' && ev.window == w, "poll: injected key (%d)", ev.type);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_MOUSE_MOTION && ev.mouse_motion.x == 5 && ev.mouse_motion.y == 6 && ev.window == NULL, "poll: injected motion, window kept NULL");
    drain();
    CHECK(nui_evt_poll(&ev) == 0, "poll: empty");

    // Injected events come before native ones already waiting.
    nui_evt_post_user(w, 1, NULL);
    inj_push(key_event(w, 'B'));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'B', "injected first (%d)", ev.type);
    int got_user = 0;
    for (int i = 0; i < 20 && !got_user; i++)
        if (nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_USER && ev.user.code == 1) got_user = 1;
    CHECK(got_user, "merge: native user event still delivered by nui_evt_poll");

    // ---- Merge mode, waiting -------------------------------------------
    inj_push(key_event(w, 'C'));
    uint64_t t0 = nui_wsi_get_ticks();
    CHECK(nui_evt_wait(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'C', "nui_evt_wait: pending injected event");
    CHECK(nui_wsi_get_ticks() - t0 < 500, "pending injected event without waiting");

    Job job;
    memset(&job, 0, sizeof(job));
    job.delay_ms = 30;
    job.win = w;
    job.code = 42;
    Thread th = start_job(&job);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_USER, 2000) && ev.user.code == 42 && ev.window == w, "merge wait: native user event from a thread");
    join(th);

    drain();
    t0 = nui_wsi_get_ticks();
    int r = nui_evt_wait_timeout(&ev, 80);
    uint64_t dt = nui_wsi_get_ticks() - t0;
    CHECK(r == 0 && ev.type == NUI_EVT_TYPE_NONE, "merge: idle wait -> NONE (%d, %d)", r, ev.type);
    CHECK(dt >= 70 && dt < 1000, "merge: timeout took %llu ms", (unsigned long long)dt);

    // Injected from another thread, no wake handle: found by re-polling.
    memset(&job, 0, sizeof(job));
    job.delay_ms = 200;
    job.inject = 1;
    job.ev = key_event(w, 'D');
    inj.polls = 0;
    t0 = nui_wsi_get_ticks();
    th = start_job(&job);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_KEY_DOWN, 3000) && ev.key.keycode == 'D', "merge, no wake handle: event from a thread");
    dt = nui_wsi_get_ticks() - t0;
    join(th);
    CHECK(dt >= 150 && dt < 1500, "no wake handle: took %llu ms", (unsigned long long)dt);
    CHECK(inj.polls >= 5, "no wake handle: re-polled every slice (%d polls)", inj.polls);

    // Same with a wake handle: the wait sleeps on it, no periodic polling.
    set_injector(NUI_EVT_BACKEND_MERGE | NUI_EVT_BACKEND_WAKE_HANDLE, 0);
    job.ev = key_event(w, 'E');
    t0 = nui_wsi_get_ticks();
    th = start_job(&job);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_KEY_DOWN, 3000) && ev.key.keycode == 'E', "merge + wake handle: event from a thread");
    dt = nui_wsi_get_ticks() - t0;
    join(th);
    CHECK(dt >= 150 && dt < 1500, "wake handle: took %llu ms", (unsigned long long)dt);
    CHECK(inj.polls <= 4, "wake handle: no periodic polling (%d polls)", inj.polls);

    // Timers keep working while merging.
    CHECK(nui_wsi_set_timer(w, 3, 20), "set timer");
    CHECK(wait_for(&ev, NUI_EVT_TYPE_TIMER, 1000) && ev.timer.id == 3, "merge: native timer");
    nui_wsi_kill_timer(w, 3);
    drain();

    // ---- Replace mode --------------------------------------------------
    set_injector(NUI_EVT_BACKEND_REPLACE, 0);
    nui_evt_post_user(w, 7, NULL);
    CHECK(nui_evt_poll(&ev) == 0, "replace: the native queue is not read (%d)", ev.type);
    inj_push(key_event(w, 'F'));
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'F', "replace: injected event");
    t0 = nui_wsi_get_ticks();
    r = nui_evt_wait_timeout(&ev, 60);
    dt = nui_wsi_get_ticks() - t0;
    CHECK(r == 0 && ev.type == NUI_EVT_TYPE_NONE && dt >= 50 && dt < 1000, "replace, no wait_event: times out (%d, %llu ms)", r, (unsigned long long)dt);
    CHECK(inj.polls >= 3, "replace, no wait_event: re-polled (%d)", inj.polls);

    set_injector(NUI_EVT_BACKEND_REPLACE, 1);
    r = nui_evt_wait_timeout(&ev, 70);
    CHECK(r == 0 && inj.waits >= 1 && inj.last_timeout > 0 && inj.last_timeout <= 70, "replace: wait_event gets the timeout (%d, %d waits, %d ms)", r, inj.waits, inj.last_timeout);
    job.ev = key_event(w, 'G');
    job.delay_ms = 30;
    th = start_job(&job);
    CHECK(nui_evt_wait(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'G', "replace: nui_evt_wait blocks in wait_event");
    join(th);
    CHECK(inj.last_timeout < 0, "replace: nui_evt_wait waits without a limit (%d)", inj.last_timeout);

    // Back to native: the user event posted meanwhile is still there.
    nui_evt_set_backend(NULL);
    CHECK(nui_evt_get_backend(NULL) == 0, "native restored");
    CHECK(wait_for(&ev, NUI_EVT_TYPE_USER, 1000) && ev.user.code == 7, "user event kept while replaced");

    // ---- A backend wrapping the native source ---------------------------
    memset(&b, 0, sizeof(b));
    b.poll_event = wrap_poll;
    b.flags = NUI_EVT_BACKEND_REPLACE;
    nui_evt_set_backend(&b);
    nui_evt_post_user(w, 5, NULL);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_USER, 1000) && ev.user.code == 105, "wrapping backend filters native events (%d)", ev.user.code);
    CHECK(wrapped_calls > 0, "wrapping backend called");
    nui_evt_set_backend(NULL);

    // A backend may remove itself from inside its callback.
    memset(&b, 0, sizeof(b));
    b.poll_event = oneshot_poll;
    b.user_data = w;
    nui_evt_set_backend(&b);
    CHECK(nui_evt_poll(&ev) && ev.type == NUI_EVT_TYPE_KEY_DOWN && ev.key.keycode == 'Z', "one-shot backend");
    CHECK(nui_evt_get_backend(NULL) == 0, "one-shot backend removed itself");

    nui_wsi_destroy_window(w);

    // ---- Without windows (X11: no display connection) -------------------
    set_injector(NUI_EVT_BACKEND_MERGE, 0);
#ifdef _WIN32
    // Destroying the last window posts WM_QUIT: a merged wait reports it.
    r = nui_evt_wait_timeout(&ev, 500);
    CHECK(r == 0 && ev.type == NUI_EVT_TYPE_QUIT, "merge: native quit ends the wait (%d, %d)", r, ev.type);
#endif
    inj.polls = 0;
    t0 = nui_wsi_get_ticks();
    r = nui_evt_wait_timeout(&ev, 60);
    dt = nui_wsi_get_ticks() - t0;
    CHECK(r == 0 && dt >= 50 && dt < 1000, "no windows: merge wait times out (%d, %llu ms)", r, (unsigned long long)dt);
    CHECK(inj.polls >= 2 && inj.polls < 60, "no windows: no busy loop (%d polls)", inj.polls);
    job.ev = key_event(NULL, 'H');
    job.delay_ms = 50;
    th = start_job(&job);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_KEY_DOWN, 2000) && ev.key.keycode == 'H', "no windows: injected event from a thread");
    join(th);
    set_injector(NUI_EVT_BACKEND_MERGE | NUI_EVT_BACKEND_WAKE_HANDLE, 0);
    th = start_job(&job);
    CHECK(wait_for(&ev, NUI_EVT_TYPE_KEY_DOWN, 2000) && ev.key.keycode == 'H', "no windows: wake handle");
    join(th);
    nui_evt_set_backend(NULL);

    printf("nui_evt_backend_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
