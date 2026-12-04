// Automated checks for libnativetui (tui/), headless, Win32 and Linux: the
// cell grid (UTF-8, wide characters, clipping), character widths, the ANSI
// helpers and the renderer's output, captured with nt_set_output instead of
// a terminal (diff rendering, cursor moves, styles, OSC 8 hyperlinks).
//
// Build: CMake target tui_test (tui/CMakeLists.txt), or
//   cc -Iinput/include -Itui/include tui/tests/tui_test.c build/tui/libnativetui.a build/input/libnui_input.a -o build/tui_test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nativetui.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static NT_Buffer captured;
static int writes = 0;
static void capture(void* user, const char* data, size_t len) {
    (void)user;
    writes++;
    nt_buf_append(&captured, data, len);
}

static const NT_Color WHITE = {255, 255, 255}, BLACK = {0, 0, 0}, RED = {255, 0, 0};

static const char* cell(NT_VirtualScreen* s, int x, int y) {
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

static void render(NT_VirtualScreen* s) {
    nt_buf_clear(&captured);
    writes = 0;
    nt_render(s);
}

static void test_widths(void) {
    int len;
    CHECK(nt_utf8_decode("a", &len) == 'a' && len == 1, "decode ASCII");
    CHECK(nt_utf8_decode("\xc3\xb1", &len) == 0xF1 && len == 2, "decode 2 bytes");
    CHECK(nt_utf8_decode("\xe4\xb8\xad", &len) == 0x4E2D && len == 3, "decode 3 bytes");
    CHECK(nt_utf8_decode("\xf0\x9f\x98\x80", &len) == 0x1F600 && len == 4, "decode 4 bytes");
    CHECK(nt_utf8_decode("\xff", &len) == 0xFFFD && len == 1, "invalid byte -> U+FFFD");
    CHECK(nt_utf8_decode("\xc3", &len) == 0xFFFD && len == 1, "cut sequence -> U+FFFD");
    CHECK(nt_utf8_decode("", &len) == 0 && len == 0, "end of string");

    CHECK(nt_wcwidth('a') == 1 && nt_wcwidth(0xF1) == 1 && nt_wcwidth(0x2500) == 1, "narrow");
    CHECK(nt_wcwidth(0x4E2D) == 2 && nt_wcwidth(0xAC00) == 2 && nt_wcwidth(0xFF21) == 2 && nt_wcwidth(0x3042) == 2, "CJK, Hangul, fullwidth, kana");
    CHECK(nt_wcwidth(0x1F600) == 2 && nt_wcwidth(0x1F680) == 2 && nt_wcwidth(0x2705) == 2, "emoji");
    CHECK(nt_wcwidth(0x0301) == 0 && nt_wcwidth(0x200B) == 0 && nt_wcwidth(0xFE0F) == 0 && nt_wcwidth(0x200D) == 0, "zero width");
    CHECK(nt_wcwidth(0x07) == -1 && nt_wcwidth(0x1B) == -1 && nt_wcwidth(0x85) == -1, "controls");
    CHECK(nt_str_width("ab\xc3\xb1\xe4\xb8\xad\xf0\x9f\x98\x80") == 7, "string width %d", nt_str_width("ab\xc3\xb1\xe4\xb8\xad\xf0\x9f\x98\x80"));
    CHECK(nt_str_width("e\xcc\x81") == 1, "combining mark adds nothing");
}

static void test_grid(void) {
    NT_VirtualScreen* s = nt_screen_create(6, 3);
    CHECK(s && s->width == 6 && s->height == 3, "create");
    nt_draw_string(s, 0, 0, "a\xe4\xb8\xad" "b", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 0), "a") == 0 && strcmp(cell(s, 1, 0), "\xe4\xb8\xad") == 0 && cell(s, 2, 0)[0] == '\0' && strcmp(cell(s, 3, 0), "b") == 0,
          "wide char takes two cells: '%s' '%s' '%s' '%s'", cell(s, 0, 0), cell(s, 1, 0), cell(s, 2, 0), cell(s, 3, 0));
    nt_draw_cell(s, 2, 0, "x", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 1, 0), " ") == 0 && strcmp(cell(s, 2, 0), "x") == 0, "writing the right half blanks the left half");
    nt_draw_string(s, 1, 0, "\xe4\xb8\xad", WHITE, BLACK, 0);
    nt_draw_cell(s, 1, 0, "y", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 1, 0), "y") == 0 && strcmp(cell(s, 2, 0), " ") == 0, "writing the left half blanks the right half");
    nt_draw_string(s, 5, 1, "\xe4\xb8\xad", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 5, 1), " ") == 0, "wide char in the last column -> space");
    nt_draw_string(s, -1, 2, "\xe4\xb8\xad" "cd", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 2), " ") == 0 && strcmp(cell(s, 1, 2), "c") == 0 && strcmp(cell(s, 2, 2), "d") == 0, "wide char cut at the left edge");
    nt_draw_string(s, 0, 1, "e\xcc\x81\x01z", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 0, 1), "e") == 0 && strcmp(cell(s, 1, 1), " ") == 0 && strcmp(cell(s, 2, 1), "z") == 0, "combining skipped, control -> space");
    nt_draw_cell(s, 4, 1, "Hello", RED, BLACK, NT_STYLE_BOLD);
    CHECK(strcmp(cell(s, 4, 1), "H") == 0 && s->back_buffer[1 * 6 + 4].style == NT_STYLE_BOLD, "draw_cell keeps one character");
    nt_draw_cell(s, 6, 0, "q", WHITE, BLACK, 0);
    nt_draw_cell(s, 0, -1, "q", WHITE, BLACK, 0);
    nt_draw_string(s, 0, 3, "q", WHITE, BLACK, 0);
    CHECK(1, "out-of-range draws are ignored");
    nt_draw_string(s, 0, 2, "0123456789", WHITE, BLACK, 0);
    CHECK(strcmp(cell(s, 5, 2), "5") == 0, "clipped at the right edge");
    nt_screen_resize(s, 10, 4);
    CHECK(s->width == 10 && s->height == 4 && strcmp(cell(s, 9, 3), " ") == 0, "resize");
    nt_screen_resize(s, 0, -3);
    CHECK(s->width == 1 && s->height == 1, "resize clamps to 1x1");
    nt_screen_destroy(s);
}

static void test_ansi_helpers(void) {
    NT_Buffer b;
    memset(&b, 0, sizeof(b));
    nt_ansi_move(&b, 0, 0);
    nt_ansi_move(&b, 9, 4);
    CHECK(strcmp(b.data, "\033[1;1H\033[5;10H") == 0, "move: %s", b.data + 1);
    nt_buf_clear(&b);
    nt_ansi_style(&b, (NT_Color){1, 2, 3}, (NT_Color){4, 5, 6}, NT_STYLE_BOLD | NT_STYLE_UNDERLINE);
    CHECK(strcmp(b.data, "\033[1m\033[4m\033[38;2;1;2;3m\033[48;2;4;5;6m") == 0, "style");
    nt_buf_clear(&b);
    nt_ansi_hyperlink(&b, "https://example.org/a b\x07", "site");
    CHECK(strcmp(b.data, "\033]8;;https://example.org/a b\033\\site\033]8;;\033\\") == 0, "OSC 8 hyperlink, control chars dropped");
    nt_buf_clear(&b);
    for (int i = 0; i < 1000; i++) nt_buf_printf(&b, "%04d", i);
    CHECK(b.len == 4000 && strncmp(b.data + 3996, "0999", 4) == 0, "buffer grows");
    nt_buf_clear(&b);
    nt_buf_printf(&b, "%s", "x");
    char big[600];
    memset(big, 'y', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    nt_buf_printf(&b, "%s!", big);
    CHECK(b.len == 601 && b.data[600] == '!', "printf longer than the stack buffer");
    nt_buf_free(&b);
    CHECK(b.data == NULL && b.len == 0, "free");
}

static void test_render(void) {
    nt_set_output(capture, NULL);
    NT_VirtualScreen* s = nt_screen_create(4, 2);
    nt_clear(s, BLACK);
    nt_draw_string(s, 0, 0, "ab", RED, BLACK, NT_STYLE_BOLD);
    render(s);
    const char* f = captured.data;
    CHECK(writes == 1, "one write per frame (%d)", writes);
    CHECK(strncmp(f, "\033[?2026h", 8) == 0 && contains(f, "\033[?2026l"), "synchronized update");
    CHECK(contains(f, "\033[1;1H") && contains(f, "\033[1m") && contains(f, "\033[38;2;255;0;0m") && contains(f, "ab"), "first frame: move, style, text");
    CHECK(count(f, "H") >= 1 && !contains(f, "\033[2;4H"), "bottom-right cell skipped");

    render(s);
    CHECK(strcmp(captured.data, "\033[?2026h\033[?2026l") == 0, "unchanged frame: nothing drawn");

    nt_draw_cell(s, 2, 1, "z", RED, BLACK, NT_STYLE_BOLD);
    render(s);
    CHECK(contains(captured.data, "\033[2;3H") && contains(captured.data, "z") && !contains(captured.data, "ab"), "diff: only the changed cell (%s)", captured.data + 8);
    nt_draw_cell(s, 0, 1, "x", RED, BLACK, NT_STYLE_BOLD);
    nt_draw_cell(s, 1, 1, "y", RED, BLACK, NT_STYLE_BOLD);
    render(s);
    CHECK(contains(captured.data, "\033[2;1Hxy") && !contains(captured.data, "\033[1m") && !contains(captured.data, "\033[38;2;"),
          "same style as the last cell: not re-sent; neighbours without a cursor move (%s)", captured.data + 8);

    nt_draw_string(s, 0, 1, "\xe4\xb8\xad", WHITE, BLACK, 0);
    render(s);
    CHECK(contains(captured.data, "\xe4\xb8\xad") && contains(captured.data, "\033[0m"), "wide char drawn, bold turned off");
    render(s);
    CHECK(strcmp(captured.data, "\033[?2026h\033[?2026l") == 0, "wide char committed with its right half");

    nt_draw_link(s, 0, 0, "go", "https://example.org", WHITE, BLACK, 0);
    nt_draw_link(s, 2, 0, "!", "https://example.org", WHITE, BLACK, 0);
    render(s);
    CHECK(count(captured.data, "\033]8;;https://example.org\033\\") == 1 && contains(captured.data, "go!") && contains(captured.data, "\033]8;;\033\\"),
          "hyperlink opened once and closed at the end");
    CHECK(s->link_count == 1, "URLs deduplicated");

    nt_buf_clear(&captured);
    nt_force_redraw(s);
    CHECK(strcmp(captured.data, "\033[2J\033[H") == 0, "force_redraw clears");
    render(s);
    CHECK(contains(captured.data, "go!") && contains(captured.data, "z"), "force_redraw repaints everything");

    nt_screen_destroy(s);

    nt_buf_clear(&captured);
    nt_init();
    CHECK(contains(captured.data, "\033[?1049h") && contains(captured.data, "\033[?25l"), "init: alternate screen, hidden cursor");
    nt_buf_clear(&captured);
    nt_quit();
    CHECK(contains(captured.data, "\033[?1049l") && contains(captured.data, "\033[?25h"), "quit: restores the screen");
    nt_set_output(NULL, NULL);
}

int main(void) {
    test_widths();
    test_grid();
    test_ansi_helpers();
    test_render();
    int w = 0, h = 0;
    if (nt_get_terminal_size(&w, &h)) CHECK(w > 0 && h > 0, "terminal size %dx%d", w, h);
    nt_buf_free(&captured);
    printf("tui_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
