// Automated checks for the gap buffer nui_gapbuf (include/nui_gapbuf.h,
// feature/ui-widgets): inserts and deletes around a moving gap, growth,
// clamped positions, copy, set text, version. No window, no display.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\gw_gapbuffer_test.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\gw_gapbuffer_test.exe
// Linux (X11):
//   cc -Iinclude examples/gw_gapbuffer_test.c build/libnativegui.a -lX11 -lm -o build/gw_gapbuffer_test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_gapbuf.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_gap_buffer(void) {
    NuiGapBuf* gb = nui_gapbuf_create(4);
    CHECK(gb && nui_gapbuf_length(gb) == 0, "empty gap buffer");
    unsigned v0 = nui_gapbuf_version(gb);
    nui_gapbuf_insert(gb, 0, "hello", 5);
    nui_gapbuf_insert(gb, 5, " world", 6);
    nui_gapbuf_insert(gb, 0, ">", 1);
    char* t = nui_gapbuf_get_text(gb);
    CHECK(t && strcmp(t, ">hello world") == 0, "inserts: '%s'", t ? t : "");
    nui_wsi_free(t);
    CHECK(nui_gapbuf_version(gb) != v0, "version changes on edits");
    CHECK(nui_gapbuf_at(gb, 1) == 'h' && nui_gapbuf_at(gb, 11) == 'd' && nui_gapbuf_at(gb, 12) == 0, "at");
    nui_gapbuf_delete(gb, 0, 1);
    nui_gapbuf_delete(gb, 5, 100); // clamped to the end
    char out[8] = { 0 };
    size_t n = nui_gapbuf_copy(gb, 1, 3, out);
    CHECK(nui_gapbuf_length(gb) == 5 && n == 3 && memcmp(out, "ell", 3) == 0, "delete + copy: %d '%.3s'", (int)nui_gapbuf_length(gb), out);
    // Grow past the capacity many times, with the gap in the middle.
    char* big = (char*)malloc(100000);
    memset(big, 'x', 100000);
    CHECK(nui_gapbuf_insert(gb, 2, big, 100000), "big insert");
    free(big);
    CHECK(nui_gapbuf_length(gb) == 100005 && nui_gapbuf_at(gb, 2) == 'x' && nui_gapbuf_at(gb, 100002) == 'l'
          && nui_gapbuf_at(gb, 1) == 'e', "after growing");
    nui_gapbuf_delete(gb, 2, 100000);
    nui_gapbuf_insert(gb, 999, "!", 1); // past the end = append
    t = nui_gapbuf_get_text(gb);
    CHECK(t && strcmp(t, "hello!") == 0, "delete back + append: '%s'", t ? t : "");
    nui_wsi_free(t);
    CHECK(nui_gapbuf_set_text(gb, "abc", 3) && nui_gapbuf_length(gb) == 3 && nui_gapbuf_at(gb, 2) == 'c', "set text");
    nui_gapbuf_delete(gb, 3, 1); // at the end: no-op
    CHECK(nui_gapbuf_length(gb) == 3, "delete at the end is a no-op");
    nui_gapbuf_destroy(gb);
    nui_gapbuf_destroy(NULL);
}

int main(void) {
    test_gap_buffer();
    // Many small edits at moving positions against a plain string.
    NuiGapBuf* gb = nui_gapbuf_create(1);
    char ref[2048] = "";
    unsigned seed = 12345;
    int ok = 1;
    for (int i = 0; i < 3000 && ok; i++) {
        seed = seed * 1103515245u + 12345u;
        size_t len = strlen(ref);
        size_t pos = (seed >> 8) % (len + 1);
        if (((seed >> 20) & 3) != 0 && len < sizeof(ref) - 8) {
            char ins[4] = { (char)('a' + (seed >> 4) % 26), (char)('A' + (seed >> 12) % 26), 0, 0 };
            size_t n = 1 + ((seed >> 16) & 1);
            memmove(ref + pos + n, ref + pos, len - pos + 1);
            memcpy(ref + pos, ins, n);
            nui_gapbuf_insert(gb, pos, ins, n);
        } else {
            size_t n = (seed >> 24) % 4;
            if (pos + n > len) n = len - pos;
            memmove(ref + pos, ref + pos + n, len - pos - n + 1);
            nui_gapbuf_delete(gb, pos, n);
        }
        char* t = nui_gapbuf_get_text(gb);
        ok = t && strcmp(t, ref) == 0;
        nui_wsi_free(t);
    }
    CHECK(ok && nui_gapbuf_length(gb) == strlen(ref), "3000 random edits match a plain string (%d bytes)", (int)strlen(ref));
    nui_gapbuf_destroy(gb);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
