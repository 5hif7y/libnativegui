#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE // SIGWINCH, TIOCGWINSZ with -std=c99
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#include "../include/nui_input.h"

#ifndef _WIN32
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <termios.h>
#include <sys/ioctl.h>

/* POSIX backend. TUI mode: the terminal on stdin/stdout in raw mode (no
 * echo, no line buffering) with xterm mouse reporting; the bytes typed are
 * turned into events by nui_input_parse_ansi (nui_input_ansi.c). SIGWINCH gives
 * NUI_INPUT_EVENT_WINDOW_RESIZED, SIGINT (Ctrl+C) and the end of stdin give
 * NUI_INPUT_EVENT_QUIT, as the console Ctrl+C handler does on Win32.
 * GUI mode has no OS source here (libnativegui's X11 loop reads the window
 * system): only events pushed with nui_input_push_event come out. */

#define ESC_DELAY_MS 25  // how long a lone ESC waits for the rest of a sequence

uint64_t nui_input_get_ticks(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

static uint64_t get_time_ms(void) {
    return nui_input_get_ticks();
}

static NuiInputSubsystem g_subsys = NUI_INPUT_SUBSYS_GUI;
static struct termios orig_termios;
static int g_have_termios = 0;
static int g_mouse_on = 0;
static int g_mouse_wanted = 1;  // nui_input_set_mouse
static int g_stdin_eof = 0;
static int g_handlers = 0;
static volatile sig_atomic_t g_got_winch = 0, g_got_int = 0;
static struct sigaction g_old_winch, g_old_int;
static char g_in[512];      // bytes read but not parsed yet (a cut sequence)
static int g_in_len = 0;

static void on_winch(int sig) { (void)sig; g_got_winch = 1; }
static void on_int(int sig) { (void)sig; g_got_int = 1; }

// SIGTERM, SIGHUP and SIGQUIT end the program without nui_input_quit: the
// handler turns mouse reporting off and puts the terminal mode back (write()
// and tcsetattr() are async-signal-safe), restores the previous handler and
// sends the signal again, so the default action (or an earlier handler,
// such as nui_tui's) still runs.
static const int g_fatal_sigs[3] = { SIGTERM, SIGHUP, SIGQUIT };
static struct sigaction g_old_fatal[3];
static int g_fatal_installed[3];

static void on_fatal(int sig) {
    if (g_mouse_on) {
        static const char off[] = "\033[?1000l\033[?1003l\033[?1015l\033[?1006l";
        ssize_t r = write(STDOUT_FILENO, off, sizeof(off) - 1);
        (void)r;
    }
    if (g_have_termios) tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
    for (int i = 0; i < 3; i++)
        if (g_fatal_sigs[i] == sig) sigaction(sig, &g_old_fatal[i], NULL);
    raise(sig);
}

static void push_simple(uint32_t type) {
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    e.timestamp = get_time_ms();
    nui_input_push_event(&e);
}

static void push_resize(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0) {
        if (ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) != 0 || ws.ws_col == 0) return;
    }
    NuiInputEvent e;
    memset(&e, 0, sizeof(e));
    e.type = NUI_INPUT_EVENT_WINDOW_RESIZED;
    e.timestamp = get_time_ms();
    e.data.window.w = (int16_t)ws.ws_col;
    e.data.window.h = (int16_t)ws.ws_row;
    nui_input_push_event(&e);
}

void nui__input_backend_init(NuiInputSubsystem subsys) {
    g_subsys = subsys;
    if (subsys == NUI_INPUT_SUBSYS_TUI) {
        g_stdin_eof = 0;
        g_in_len = 0;
        g_got_winch = g_got_int = 0;
        if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &orig_termios) == 0) {
            g_have_termios = 1;
            struct termios raw = orig_termios;
            raw.c_lflag &= ~(ECHO | ICANON | IEXTEN);
            raw.c_iflag &= ~(IXON);
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
        }
        if (g_mouse_wanted && isatty(STDOUT_FILENO)) {
            // Enable mouse tracking via ANSI
            printf("\033[?1000h\033[?1003h\033[?1015h\033[?1006h");
            fflush(stdout);
            g_mouse_on = 1;
        }
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sigemptyset(&sa.sa_mask);
        sa.sa_handler = on_winch;   // no SA_RESTART: interrupts the wait
        sigaction(SIGWINCH, &sa, &g_old_winch);
        sa.sa_handler = on_int;
        sigaction(SIGINT, &sa, &g_old_int);
        sa.sa_handler = on_fatal;
        for (int i = 0; i < 3; i++) {
            struct sigaction old;
            sigaction(g_fatal_sigs[i], NULL, &old);
            g_fatal_installed[i] = old.sa_handler != SIG_IGN;   // keep nohup's SIG_IGN
            if (g_fatal_installed[i]) sigaction(g_fatal_sigs[i], &sa, &g_old_fatal[i]);
        }
        g_handlers = 1;
        push_resize();              // the starting size, as on Win32
    }
}

void nui__input_backend_quit(void) {
    if (g_subsys == NUI_INPUT_SUBSYS_TUI) {
        if (g_mouse_on) {
            // Disable mouse tracking
            printf("\033[?1000l\033[?1003l\033[?1015l\033[?1006l");
            fflush(stdout);
            g_mouse_on = 0;
        }
        if (g_have_termios) {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
            g_have_termios = 0;
        }
        if (g_handlers) {
            sigaction(SIGWINCH, &g_old_winch, NULL);
            sigaction(SIGINT, &g_old_int, NULL);
            for (int i = 0; i < 3; i++) {
                struct sigaction cur;
                sigaction(g_fatal_sigs[i], NULL, &cur);
                if (g_fatal_installed[i] && cur.sa_handler == on_fatal)
                    sigaction(g_fatal_sigs[i], &g_old_fatal[i], NULL);
                g_fatal_installed[i] = 0;
            }
            g_handlers = 0;
        }
    }
}

void nui_input_set_mouse(int enable) {
    g_mouse_wanted = enable ? 1 : 0;
    if (g_subsys != NUI_INPUT_SUBSYS_TUI || !g_handlers) return;   // applied by the next init
    if (g_mouse_wanted && !g_mouse_on && isatty(STDOUT_FILENO)) {
        printf("\033[?1000h\033[?1003h\033[?1015h\033[?1006h");
        fflush(stdout);
        g_mouse_on = 1;
    } else if (!g_mouse_wanted && g_mouse_on) {
        printf("\033[?1000l\033[?1003l\033[?1015l\033[?1006l");
        fflush(stdout);
        g_mouse_on = 0;
    }
}

intptr_t nui_input_get_wait_handle(void) {
    if (g_subsys == NUI_INPUT_SUBSYS_TUI && !g_stdin_eof) return (intptr_t)STDIN_FILENO;
    return -1;
}

static int stdin_readable(int timeout_ms) {
    struct pollfd p;
    p.fd = STDIN_FILENO;
    p.events = POLLIN;
    p.revents = 0;
    return poll(&p, 1, timeout_ms) > 0 && (p.revents & (POLLIN | POLLHUP | POLLERR));
}

// Reads what stdin has into g_in. Returns the bytes read; 0 if nothing (or
// interrupted). The end of stdin (or an error) gives one NUI_INPUT_EVENT_QUIT.
static int read_stdin(void) {
    int room = (int)sizeof(g_in) - g_in_len;
    if (room <= 0) return 0;
    ssize_t n = read(STDIN_FILENO, g_in + g_in_len, (size_t)room);
    if (n > 0) {
        g_in_len += (int)n;
        return (int)n;
    }
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return 0;
    g_stdin_eof = 1;
    push_simple(NUI_INPUT_EVENT_QUIT);
    return 0;
}

static void parse_input(int flush) {
    int used = nui_input_parse_ansi(g_in, g_in_len, flush || g_in_len == (int)sizeof(g_in));
    if (used > 0) {
        memmove(g_in, g_in + used, (size_t)(g_in_len - used));
        g_in_len -= used;
    }
    if (flush) g_in_len = 0;
}

void nui_input_pump_events(void) {
    if (g_subsys != NUI_INPUT_SUBSYS_TUI) return;
    if (g_got_int) {
        g_got_int = 0;
        push_simple(NUI_INPUT_EVENT_QUIT);
    }
    if (g_got_winch) {
        g_got_winch = 0;
        push_resize();
    }
    while (!g_stdin_eof && stdin_readable(0)) {
        if (read_stdin() <= 0) break;
        parse_input(0);
        if (g_in_len > 0) {
            // A cut sequence, usually a lone ESC: give the rest a moment to
            // arrive, then take what is there as typed.
            if (!g_stdin_eof && stdin_readable(ESC_DELAY_MS) && read_stdin() > 0) parse_input(0);
            if (g_in_len > 0) parse_input(1);
        }
    }
}

void nui_input_wait_for_events_timeout(int timeout_ms) {
    if (g_subsys == NUI_INPUT_SUBSYS_TUI && !g_stdin_eof) {
        if (g_got_int || g_got_winch) return;
        // Signals interrupt the poll; nui_input_pump_events turns them into events.
        stdin_readable(timeout_ms);
    } else {
        // Nothing to wait on (GUI mode, or stdin closed): pace the loop.
        int ms = (timeout_ms < 0 || timeout_ms > 50) ? 50 : timeout_ms;
        poll(NULL, 0, ms);
    }
}

#endif // !_WIN32
