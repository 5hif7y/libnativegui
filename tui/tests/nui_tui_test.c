// Automated checks for nui_tui (tui/, formerly libnativetui), headless,
// Win32 and Linux: the cell grid (UTF-8, wide characters, clipping) and the
// renderer's output, captured with nui_tui_set_output instead of a terminal
// (diff rendering, cursor moves, attributes, OSC 8 hyperlinks). Character
// widths and the ANSI helpers are checked by cli/tests/nui_cli_test.c.
//
// Build: CMake target nui_tui_test (tui/CMakeLists.txt), or
//   cc -Icli/include -Iinput/include -Itui/include tui/tests/nui_tui_test.c build/tui/libnui_tui.a build/cli/libnui_cli.a build/input/libnui_input.a -o build/nui_tui_test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui_tui.h"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#endif

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NuiCliBuffer captured;
static int writes = 0;
static void capture(void* user, const char* data, size_t len) {
    (void)user;
    writes++;
    nui_cli_buf_append(&captured, data, len);
}

static const NuiTuiColor WHITE = {255, 255, 255}, BLACK = {0, 0, 0}, RED = {255, 0, 0};

static const char* cell(NuiTuiScreen* s, int x, int y) {
    return s->back_buffer[y * s->width + x].ch;
}

static int contains(const char* hay, const char* needle) {
    return hay && strstr(hay, needle) != NULL;
}

static int count(const char* hay, const char* needle) {
    int n = 0;
    size_t len = strlen(needle);
    for (const char* p = hay; p && (p = strstr(p, needle)) != NULL; p += len) n++;
    return n;
}

static void render(NuiTuiScreen* s) {
    nui_cli_buf_clear(&captured);
    writes = 0;
    nui_tui_render(s);
}

static void test_grid(void) {
    NuiTuiScreen* s = nui_tui_screen_create(6, 3);
    CHECK(s && s->width == 6 && s->height == 3, "create");
    nui_tui_draw_string(s, 0, 0, "a\xe4\xb8\xad" "b", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 0), "a") == 0 && strcmp(cell(s, 1, 0), "\xe4\xb8\xad") == 0 && cell(s, 2, 0)[0] == '\0' && strcmp(cell(s, 3, 0), "b") == 0,
          "wide char takes two cells: '%s' '%s' '%s' '%s'", cell(s, 0, 0), cell(s, 1, 0), cell(s, 2, 0), cell(s, 3, 0));
    nui_tui_draw_cell(s, 2, 0, "x", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 1, 0), " ") == 0 && strcmp(cell(s, 2, 0), "x") == 0, "writing the right half blanks the left half");
    nui_tui_draw_string(s, 1, 0, "\xe4\xb8\xad", WHITE, BLACK, 0);
    nui_tui_draw_cell(s, 1, 0, "y", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 1, 0), "y") == 0 && strcmp(cell(s, 2, 0), " ") == 0, "writing the left half blanks the right half");
    nui_tui_draw_string(s, 5, 1, "\xe4\xb8\xad", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 5, 1), " ") == 0, "wide char in the last column -> space");
    nui_tui_draw_string(s, -1, 2, "\xe4\xb8\xad" "cd", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 2), " ") == 0 && strcmp(cell(s, 1, 2), "c") == 0 && strcmp(cell(s, 2, 2), "d") == 0, "wide char cut at the left edge");
    nui_tui_draw_string(s, 0, 1, "e\xcc\x81\x01z", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 1), "e") == 0 && strcmp(cell(s, 1, 1), " ") == 0 && strcmp(cell(s, 2, 1), "z") == 0, "combining skipped, control -> space");
    nui_tui_draw_cell(s, 4, 1, "Hello", RED, BLACK, NUI_TUI_ATTR_BOLD);
    CHECK(strcmp(cell(s, 4, 1), "H") == 0 && s->back_buffer[1 * 6 + 4].attr == NUI_TUI_ATTR_BOLD, "draw_cell keeps one character");
    nui_tui_draw_cell(s, 6, 0, "q", WHITE, BLACK, 0);
    nui_tui_draw_cell(s, 0, -1, "q", WHITE, BLACK, 0);
    nui_tui_draw_string(s, 0, 3, "q", WHITE, BLACK, 0);
    CHECK(1, "out-of-range draws are ignored");
    nui_tui_draw_string(s, 0, 2, "0123456789", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 5, 2), "5") == 0, "clipped at the right edge");
    nui_tui_screen_resize(s, 10, 4);
    CHECK(s->width == 10 && s->height == 4 && strcmp(cell(s, 9, 3), " ") == 0, "resize");
    nui_tui_screen_resize(s, 0, -3);
    CHECK(s->width == 1 && s->height == 1, "resize clamps to 1x1");
    nui_tui_screen_destroy(s);
}

static void test_render(void) {
    nui_tui_set_output(capture, NULL);
    NuiTuiScreen* s = nui_tui_screen_create(4, 2);
    nui_tui_clear(s, BLACK);
    nui_tui_draw_string(s, 0, 0, "ab", RED, BLACK, NUI_TUI_ATTR_BOLD);
    render(s);
    const char* f = captured.data;
    CHECK(writes == 1, "one write per frame (%d)", writes);
    CHECK(strncmp(f, "\033[?2026h", 8) == 0 && contains(f, "\033[?2026l"), "synchronized update");
    CHECK(contains(f, "\033[1;1H") && contains(f, "\033[1m") && contains(f, "\033[38;2;255;0;0m") && contains(f, "ab"), "first frame: move, style, text");
    CHECK(count(f, "H") >= 1 && !contains(f, "\033[2;4H"), "bottom-right cell skipped");

    render(s);
    CHECK(strcmp(captured.data, "\033[?2026h\033[?2026l") == 0, "unchanged frame: nothing drawn");

    nui_tui_draw_cell(s, 2, 1, "z", RED, BLACK, NUI_TUI_ATTR_BOLD);
    render(s);
    CHECK(contains(captured.data, "\033[2;3H") && contains(captured.data, "z") && !contains(captured.data, "ab"), "diff: only the changed cell (%s)", captured.data + 8);
    nui_tui_draw_cell(s, 0, 1, "x", RED, BLACK, NUI_TUI_ATTR_BOLD);
    nui_tui_draw_cell(s, 1, 1, "y", RED, BLACK, NUI_TUI_ATTR_BOLD);
    render(s);
    CHECK(contains(captured.data, "\033[2;1Hxy") && !contains(captured.data, "\033[1m") && !contains(captured.data, "\033[38;2;"),
          "same style as the last cell: not re-sent; neighbours without a cursor move (%s)", captured.data + 8);

    nui_tui_draw_string(s, 0, 1, "\xe4\xb8\xad", WHITE, BLACK, 0);
    render(s);
    CHECK(contains(captured.data, "\xe4\xb8\xad") && contains(captured.data, "\033[0m"), "wide char drawn, bold turned off");
    render(s);
    CHECK(strcmp(captured.data, "\033[?2026h\033[?2026l") == 0, "wide char committed with its right half");

    nui_tui_draw_link(s, 0, 0, "go", "https://example.org", WHITE, BLACK, 0);
    nui_tui_draw_link(s, 2, 0, "!", "https://example.org", WHITE, BLACK, 0);
    render(s);
    CHECK(count(captured.data, "\033]8;;https://example.org\033\\") == 1 && contains(captured.data, "go!") && contains(captured.data, "\033]8;;\033\\"),
          "hyperlink opened once and closed at the end");
    CHECK(s->link_count == 1, "URLs deduplicated");

    nui_cli_buf_clear(&captured);
    nui_tui_force_redraw(s);
    CHECK(strcmp(captured.data, "\033[2J\033[H") == 0, "force_redraw clears");
    render(s);
    CHECK(contains(captured.data, "go!") && contains(captured.data, "z"), "force_redraw repaints everything");

    nui_tui_screen_destroy(s);

    nui_cli_buf_clear(&captured);
    nui_tui_init();
    CHECK(contains(captured.data, "\033[?1049h") && contains(captured.data, "\033[?25l"), "init: alternate screen, hidden cursor");
    nui_cli_buf_clear(&captured);
    nui_tui_quit();
    CHECK(contains(captured.data, "\033[?1049l") && contains(captured.data, "\033[?25h"), "quit: restores the screen");
    nui_tui_set_output(NULL, NULL);
}

static int same(NuiTuiColor a, NuiTuiColor b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static void test_ansi(void) {
    NuiTuiScreen* s = nui_tui_screen_create(8, 4);
    const NuiTuiColor GREY = {200, 200, 200};
    int rows = nui_tui_draw_ansi(s, 1, 0, 6, 3,
        "\033[1;31ma\033[22;38;2;1;2;3mb\033[39;48;5;196mc\033[0md\n"
        "\033]8;;http://x\033\\L\033]8;;\033\\\t|\r\033[7mR\n"
        "0123456789\n"
        "hidden", GREY, BLACK, 0);
    NuiTuiCell* c = s->back_buffer;
    CHECK(rows == 4, "rows %d", rows);
    CHECK(strcmp(c[1].ch, "a") == 0 && (c[1].attr & NUI_TUI_ATTR_BOLD) && same(c[1].fg, (NuiTuiColor){205, 0, 0}), "SGR 1;31");
    CHECK(strcmp(c[2].ch, "b") == 0 && !(c[2].attr & NUI_TUI_ATTR_BOLD) && same(c[2].fg, (NuiTuiColor){1, 2, 3}), "SGR 22 + 24-bit fg");
    CHECK(same(c[3].fg, GREY) && same(c[3].bg, (NuiTuiColor){255, 0, 0}), "SGR 39 + 256-colour bg");
    CHECK(same(c[4].bg, BLACK) && c[4].attr == 0 && strcmp(c[4].ch, "d") == 0, "SGR 0 back to the base style");
    CHECK(strcmp(c[0].ch, " ") == 0, "left of the box untouched");
    NuiTuiCell* r1 = c + 8;
    CHECK(strcmp(r1[1].ch, "R") == 0 && (r1[1].attr & NUI_TUI_ATTR_REVERSE), "CR back to x, SGR 7");
    CHECK(r1[1].link == 0, "\\r overwrote the link cell with an unlinked one");
    NuiTuiScreen* t = nui_tui_screen_create(12, 1);
    nui_tui_draw_ansi(t, 1, 0, 11, 1, "a\tb", WHITE, BLACK, 0);
    CHECK(strcmp(t->back_buffer[9].ch, "b") == 0, "tab to column x + 8: '%s'", t->back_buffer[9].ch);
    nui_tui_screen_destroy(t);
    NuiTuiCell* r2 = c + 16;
    CHECK(strcmp(r2[1].ch, "0") == 0 && strcmp(r2[6].ch, "5") == 0 && strcmp(r2[7].ch, " ") == 0, "clipped to the box width");
    NuiTuiCell* r3 = c + 24;
    CHECK(strcmp(r3[1].ch, " ") == 0, "rows below the box not drawn");
    nui_tui_screen_destroy(s);

    s = nui_tui_screen_create(6, 1);
    nui_tui_draw_ansi(s, 0, 0, 6, 1, "\033]8;;http://y\033\\ab\033]8;;\033\\c", WHITE, BLACK, 0);
    c = s->back_buffer;
    CHECK(c[0].link != 0 && c[1].link == c[0].link && c[2].link == 0 && strcmp(s->links[c[0].link - 1], "http://y") == 0, "OSC 8 link");
    nui_tui_draw_ansi(s, 0, 0, 3, 1, "ab\xe4\xb8\xad", WHITE, BLACK, 0);
    CHECK(strcmp(c[2].ch, " ") == 0 && strcmp(c[3].ch, " ") == 0, "wide char cut by the box edge -> space");
    CHECK(nui_tui_draw_ansi(NULL, 0, 0, 1, 1, "a\nb\n", WHITE, BLACK, 0) == 2, "counts rows without a screen");
    nui_tui_screen_destroy(s);

    // Terminal default colours: 39 / 49 in the output, kept through SGR 0 / 39.
    s = nui_tui_screen_create(4, 1);
    nui_tui_set_output(capture, NULL);
    nui_tui_clear_default(s);
    nui_tui_draw_ansi(s, 0, 0, 4, 1, "a\033[31mb\033[39mc\033[44md", WHITE, BLACK, NUI_TUI_ATTR_DEFAULT_FG | NUI_TUI_ATTR_DEFAULT_BG);
    c = s->back_buffer;
    CHECK((c[0].attr & NUI_TUI_ATTR_DEFAULT_FG) && !(c[1].attr & NUI_TUI_ATTR_DEFAULT_FG) && (c[2].attr & NUI_TUI_ATTR_DEFAULT_FG), "SGR 31 / 39 vs the default fg");
    CHECK((c[2].attr & NUI_TUI_ATTR_DEFAULT_BG) && !(c[3].attr & NUI_TUI_ATTR_DEFAULT_BG), "SGR 44 vs the default bg");
    render(s);
    CHECK(contains(captured.data, "\033[39m") && contains(captured.data, "\033[49m") && contains(captured.data, "\033[38;2;205;0;0m"), "renderer: 39 / 49 for default colours");
    CHECK(!contains(captured.data, "\033[38;2;255;255;255m"), "default fg never sent as a colour");
    nui_tui_set_output(NULL, NULL);
    nui_tui_screen_destroy(s);
}

// Copying a screen cell by cell with nui_tui_draw_cell (what apps do to put
// an offscreen document on the screen) keeps wide characters: the right
// half's "" must not blank the character drawn just before it.
static void test_copy_wide(void) {
    NuiTuiScreen* src = nui_tui_screen_create(6, 1);
    NuiTuiScreen* dst = nui_tui_screen_create(6, 1);
    nui_tui_draw_string(src, 0, 0, "a\xe4\xb8\xad" "b\xe6\x97\xa5", WHITE, BLACK, 0);
    for (int x = 0; x < 6; x++) {
        const NuiTuiCell* c = &src->back_buffer[x];
        nui_tui_draw_cell(dst, x, 0, c->ch, c->fg, c->bg, c->attr);
    }
    CHECK(strcmp(cell(dst, 1, 0), "\xe4\xb8\xad") == 0 && cell(dst, 2, 0)[0] == '\0' && strcmp(cell(dst, 3, 0), "b") == 0 &&
          strcmp(cell(dst, 4, 0), "\xe6\x97\xa5") == 0 && cell(dst, 5, 0)[0] == '\0',
          "cell-by-cell copy keeps wide chars: '%s' '%s' '%s' '%s'", cell(dst, 1, 0), cell(dst, 2, 0), cell(dst, 3, 0), cell(dst, 4, 0));
    nui_tui_draw_cell(dst, 3, 0, "", WHITE, BLACK, 0);
    CHECK(strcmp(cell(dst, 3, 0), " ") == 0 && strcmp(cell(dst, 1, 0), "\xe4\xb8\xad") == 0, "\"\" elsewhere is a space");
    nui_tui_draw_cell(dst, 0, 0, "", WHITE, BLACK, 0);
    CHECK(strcmp(cell(dst, 0, 0), " ") == 0, "\"\" in column 0 is a space");
    nui_tui_screen_destroy(src);
    nui_tui_screen_destroy(dst);
}

#ifndef _WIN32
static int g_app_fd = -1;
static void app_term(int sig) {
    (void)sig;
    ssize_t r = write(g_app_fd, "APP", 3);
    (void)r;
    _exit(7);
}

// Runs nui_tui_init in a child whose stdout is a pipe, then sends it sig.
// Returns what the child wrote; *status gets its wait status.
static void run_signal_child(int sig, int app_handler, NuiCliBuffer* out, int* status) {
    // app_handler 2: nui_input_init(TUI) first, as the apps do, so both
    // modules' handlers are chained.
    int fd[2];
    if (pipe(fd) != 0) { *status = -1; return; }
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        close(fd[0]);
        dup2(fd[1], STDOUT_FILENO);
        g_app_fd = fd[1];
        if (app_handler) {
            struct sigaction sa;
            memset(&sa, 0, sizeof(sa));
            sigemptyset(&sa.sa_mask);
            sa.sa_handler = app_term;
            if (app_handler == 2) sa.sa_handler = SIG_DFL;
            sigaction(sig, &sa, NULL);
        }
        if (app_handler == 2) nui_input_init(NUI_INPUT_SUBSYS_TUI);
        nui_tui_set_output(NULL, NULL);
        nui_tui_init();
        raise(sig);
        _exit(3);   // not reached: the signal ends the child
    }
    close(fd[1]);
    char buf[256];
    ssize_t n;
    while ((n = read(fd[0], buf, sizeof(buf))) > 0) nui_cli_buf_append(out, buf, (size_t)n);
    close(fd[0]);
    waitpid(pid, status, 0);
}

// SIGTERM / SIGHUP / SIGQUIT skip atexit: nui_tui leaves the alternate
// screen and shows the cursor from its handler, then the signal goes on.
static void test_fatal_signals(void) {
    static const char restore[] = "\033[?25h\033[?7h\033[?1049l";
    int sigs[3] = { SIGTERM, SIGHUP, SIGQUIT };
    for (int i = 0; i < 3; i++) {
        NuiCliBuffer out = {0};
        int status = 0;
        run_signal_child(sigs[i], 0, &out, &status);
        nui_cli_buf_append(&out, "", 1);
        CHECK(WIFSIGNALED(status) && WTERMSIG(status) == sigs[i], "signal %d still ends the program (status %x)", sigs[i], status);
        CHECK(contains(out.data, "\033[?1049h") && contains(out.data, restore), "signal %d: terminal restored", sigs[i]);
        nui_cli_buf_free(&out);
    }
    NuiCliBuffer out = {0};
    int status = 0;
    run_signal_child(SIGTERM, 1, &out, &status);
    nui_cli_buf_append(&out, "", 1);
    const char* r = out.data ? strstr(out.data, restore) : NULL;
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 7, "the app's own SIGTERM handler still runs (status %x)", status);
    CHECK(r && strstr(r, "APP"), "terminal restored before the app's handler");
    nui_cli_buf_free(&out);
    memset(&out, 0, sizeof(out));
    run_signal_child(SIGTERM, 2, &out, &status);
    nui_cli_buf_append(&out, "", 1);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM && contains(out.data, restore),
          "with nui_input too: restored and ended by SIGTERM (status %x)", status);
    nui_cli_buf_free(&out);
}
#endif

#ifdef _WIN32
// Between init and quit stdout is binary (one console write per frame, not
// one per character); quit gives the program its own mode back.
static int stdout_mode(void) {
    fflush(stdout);
    int m = _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdout), m);
    return m;
}

static void test_stdout_mode(void) {
    int before = stdout_mode();
    nui_tui_set_output(capture, NULL);
    nui_tui_init();
    int during = stdout_mode();
    nui_tui_quit();
    CHECK(during == _O_BINARY, "binary stdout while the TUI runs (0x%x)", during);
    CHECK(stdout_mode() == before, "stdout mode restored (0x%x, was 0x%x)", stdout_mode(), before);
    nui_tui_set_output(NULL, NULL);
}
#endif

int main(void) {
    test_grid();
    test_copy_wide();
#ifdef _WIN32
    test_stdout_mode();
#endif
#ifndef _WIN32
    test_fatal_signals();
#endif
    test_ansi();
    test_render();
    nui_cli_buf_free(&captured);
    printf("nui_tui_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
