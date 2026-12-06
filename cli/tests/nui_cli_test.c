// Automated checks for nui_cli (cli/), headless, Win32 and Linux: UTF-8
// decoding, character widths, the output buffer and the ANSI / OSC 8
// helpers. Split out of libnativetui's tui_test.
//
// Build: CMake target nui_cli_test (cli/CMakeLists.txt), or
//   cc -Icli/include cli/tests/nui_cli_test.c build/cli/libnui_cli.a -o build/nui_cli_test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui_cli.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_widths(void) {
    int len;
    CHECK(nui_cli_utf8_decode("a", &len) == 'a' && len == 1, "decode ASCII");
    CHECK(nui_cli_utf8_decode("\xc3\xb1", &len) == 0xF1 && len == 2, "decode 2 bytes");
    CHECK(nui_cli_utf8_decode("\xe4\xb8\xad", &len) == 0x4E2D && len == 3, "decode 3 bytes");
    CHECK(nui_cli_utf8_decode("\xf0\x9f\x98\x80", &len) == 0x1F600 && len == 4, "decode 4 bytes");
    CHECK(nui_cli_utf8_decode("\xff", &len) == 0xFFFD && len == 1, "invalid byte -> U+FFFD");
    CHECK(nui_cli_utf8_decode("\xc3", &len) == 0xFFFD && len == 1, "cut sequence -> U+FFFD");
    CHECK(nui_cli_utf8_decode("", &len) == 0 && len == 0, "end of string");

    CHECK(nui_cli_wcwidth('a') == 1 && nui_cli_wcwidth(0xF1) == 1 && nui_cli_wcwidth(0x2500) == 1, "narrow");
    CHECK(nui_cli_wcwidth(0x4E2D) == 2 && nui_cli_wcwidth(0xAC00) == 2 && nui_cli_wcwidth(0xFF21) == 2 && nui_cli_wcwidth(0x3042) == 2, "CJK, Hangul, fullwidth, kana");
    CHECK(nui_cli_wcwidth(0x1F600) == 2 && nui_cli_wcwidth(0x1F680) == 2 && nui_cli_wcwidth(0x2705) == 2, "emoji");
    CHECK(nui_cli_wcwidth(0x0301) == 0 && nui_cli_wcwidth(0x200B) == 0 && nui_cli_wcwidth(0xFE0F) == 0 && nui_cli_wcwidth(0x200D) == 0, "zero width");
    CHECK(nui_cli_wcwidth(0x07) == -1 && nui_cli_wcwidth(0x1B) == -1 && nui_cli_wcwidth(0x85) == -1, "controls");
    CHECK(nui_cli_str_width("ab\xc3\xb1\xe4\xb8\xad\xf0\x9f\x98\x80") == 7, "string width %d", nui_cli_str_width("ab\xc3\xb1\xe4\xb8\xad\xf0\x9f\x98\x80"));
    CHECK(nui_cli_str_width("e\xcc\x81") == 1, "combining mark adds nothing");
}

static void test_ansi_helpers(void) {
    NuiCliBuffer b;
    memset(&b, 0, sizeof(b));
    nui_cli_ansi_move(&b, 0, 0);
    nui_cli_ansi_move(&b, 9, 4);
    CHECK(strcmp(b.data, "\033[1;1H\033[5;10H") == 0, "move: %s", b.data + 1);
    nui_cli_buf_clear(&b);
    nui_cli_ansi_style(&b, (NuiCliColor){1, 2, 3}, (NuiCliColor){4, 5, 6}, NUI_CLI_ATTR_BOLD | NUI_CLI_ATTR_UNDERLINE);
    CHECK(strcmp(b.data, "\033[1m\033[4m\033[38;2;1;2;3m\033[48;2;4;5;6m") == 0, "style");
    nui_cli_buf_clear(&b);
    nui_cli_ansi_hyperlink(&b, "https://example.org/a b\x07", "site");
    CHECK(strcmp(b.data, "\033]8;;https://example.org/a b\033\\site\033]8;;\033\\") == 0, "OSC 8 hyperlink, control chars dropped");
    nui_cli_buf_clear(&b);
    for (int i = 0; i < 1000; i++) nui_cli_buf_printf(&b, "%04d", i);
    CHECK(b.len == 4000 && strncmp(b.data + 3996, "0999", 4) == 0, "buffer grows");
    nui_cli_buf_clear(&b);
    nui_cli_buf_printf(&b, "%s", "x");
    char big[600];
    memset(big, 'y', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    nui_cli_buf_printf(&b, "%s!", big);
    CHECK(b.len == 601 && b.data[600] == '!', "printf longer than the stack buffer");
    nui_cli_buf_free(&b);
    CHECK(b.data == NULL && b.len == 0, "free");
}

// The building blocks used directly (a custom renderer writing its own bytes).
static void test_ansi_direct(void) {
    NuiCliBuffer b;
    memset(&b, 0, sizeof(b));
    nui_cli_buf_puts(&b, NULL);
    nui_cli_buf_puts(&b, "");
    CHECK(b.len == 0, "puts(NULL) and puts(\"\") add nothing");
    nui_cli_buf_puts(&b, "ab");
    nui_cli_buf_puts(&b, "c");
    CHECK(b.len == 3 && b.data && strcmp(b.data, "abc") == 0, "puts appends");
    nui_cli_buf_clear(&b);
    NuiCliColor fg = {255, 0, 128}, bg = {0, 10, 200};
    nui_cli_ansi_fg(&b, fg);
    nui_cli_ansi_bg(&b, bg);
    nui_cli_ansi_reset(&b);
    CHECK(strcmp(b.data, "\033[38;2;255;0;128m\033[48;2;0;10;200m\033[0m") == 0, "fg, bg, reset");
    nui_cli_buf_clear(&b);
    nui_cli_ansi_link(&b, "https://x.org/?a=1;b=2");
    nui_cli_buf_puts(&b, "t");
    nui_cli_ansi_link(&b, NULL);
    nui_cli_ansi_link(&b, "");
    CHECK(strcmp(b.data, "\033]8;;https://x.org/?a=1;b=2\033\\t\033]8;;\033\\\033]8;;\033\\") == 0,
          "link: open, close with NULL and with \"\"");
    // A URL from untrusted text must not end the OSC sequence and start its
    // own: ESC, BEL and the C1 controls (U+0080..U+009F, among them U+009C,
    // the String Terminator, as C2 9C in UTF-8) are dropped. Other UTF-8 stays.
    nui_cli_buf_clear(&b);
    nui_cli_ansi_link(&b, "a\033\\\a\xc2\x9c\xc2\x9b" "2J\xc2\x85z\xc3\xb1");
    CHECK(strcmp(b.data, "\033]8;;a\\2Jz\xc3\xb1\033\\") == 0, "link: C0 and C1 controls dropped, UTF-8 kept");
    nui_cli_buf_free(&b);
}

static void test_ansi_text(void) {
    const char* styled = "\033[1;38;2;1;2;3ma\xe4\xb8\xad\033[0m\033]8;;http://x\033\\b\033]8;;\a\033(Bc";
    CHECK(nui_cli_ansi_seq_len("\033[1;2m") == 6, "CSI length");
    CHECK(nui_cli_ansi_seq_len("\033]8;;u\033\\x") == 8, "OSC with ST");
    CHECK(nui_cli_ansi_seq_len("\033]0;t\a") == 6, "OSC with BEL");
    CHECK(nui_cli_ansi_seq_len("\033(B") == 3, "ESC ( B");
    CHECK(nui_cli_ansi_seq_len("\033[12") == 4, "unterminated CSI runs to the end");
    CHECK(nui_cli_ansi_seq_len("x") == 0, "not an escape");
    CHECK(nui_cli_ansi_str_width(styled) == 5, "styled width %d", nui_cli_ansi_str_width(styled));
    NuiCliBuffer b = {0};
    nui_cli_ansi_strip(&b, styled);
    CHECK(b.data && strcmp(b.data, "a\xe4\xb8\xad" "bc") == 0, "strip");
    nui_cli_buf_clear(&b);
    nui_cli_ansi_clipboard(&b, "hi!\xc3\xb1", 5);
    CHECK(strcmp(b.data, "\033]52;c;aGkhw7E=\033\\") == 0, "OSC 52: %s", b.data + 1);
    nui_cli_buf_clear(&b);
    nui_cli_ansi_clipboard(&b, "", 0);
    CHECK(strcmp(b.data, "\033]52;c;\033\\") == 0, "OSC 52 empty");
    nui_cli_buf_free(&b);
}

int main(void) {
    test_widths();
    test_ansi_text();
    test_ansi_helpers();
    test_ansi_direct();
    int w = 0, h = 0;
    if (nui_cli_get_terminal_size(&w, &h)) CHECK(w > 0 && h > 0, "terminal size %dx%d", w, h);
    printf("nui_cli_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
