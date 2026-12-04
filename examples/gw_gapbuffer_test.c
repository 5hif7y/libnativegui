// Automated checks for the gap buffer (include/gw_gapbuffer.h,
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
#include "gw.h"
#include "gw_gapbuffer.h"

static int fails = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_gap_buffer(void) {
    GW_GapBuffer* gb = GW_CreateGapBuffer(4);
    CHECK(gb && GW_GapBufferLength(gb) == 0, "empty gap buffer");
    unsigned v0 = GW_GapBufferVersion(gb);
    GW_GapBufferInsert(gb, 0, "hello", 5);
    GW_GapBufferInsert(gb, 5, " world", 6);
    GW_GapBufferInsert(gb, 0, ">", 1);
    char* t = GW_GapBufferGetText(gb);
    CHECK(t && strcmp(t, ">hello world") == 0, "inserts: '%s'", t ? t : "");
    GW_Free(t);
    CHECK(GW_GapBufferVersion(gb) != v0, "version changes on edits");
    CHECK(GW_GapBufferAt(gb, 1) == 'h' && GW_GapBufferAt(gb, 11) == 'd' && GW_GapBufferAt(gb, 12) == 0, "at");
    GW_GapBufferDelete(gb, 0, 1);
    GW_GapBufferDelete(gb, 5, 100); // clamped to the end
    char out[8] = { 0 };
    size_t n = GW_GapBufferCopy(gb, 1, 3, out);
    CHECK(GW_GapBufferLength(gb) == 5 && n == 3 && memcmp(out, "ell", 3) == 0, "delete + copy: %d '%.3s'", (int)GW_GapBufferLength(gb), out);
    // Grow past the capacity many times, with the gap in the middle.
    char* big = (char*)malloc(100000);
    memset(big, 'x', 100000);
    CHECK(GW_GapBufferInsert(gb, 2, big, 100000), "big insert");
    free(big);
    CHECK(GW_GapBufferLength(gb) == 100005 && GW_GapBufferAt(gb, 2) == 'x' && GW_GapBufferAt(gb, 100002) == 'l'
          && GW_GapBufferAt(gb, 1) == 'e', "after growing");
    GW_GapBufferDelete(gb, 2, 100000);
    GW_GapBufferInsert(gb, 999, "!", 1); // past the end = append
    t = GW_GapBufferGetText(gb);
    CHECK(t && strcmp(t, "hello!") == 0, "delete back + append: '%s'", t ? t : "");
    GW_Free(t);
    CHECK(GW_GapBufferSetText(gb, "abc", 3) && GW_GapBufferLength(gb) == 3 && GW_GapBufferAt(gb, 2) == 'c', "set text");
    GW_GapBufferDelete(gb, 3, 1); // at the end: no-op
    CHECK(GW_GapBufferLength(gb) == 3, "delete at the end is a no-op");
    GW_FreeGapBuffer(gb);
    GW_FreeGapBuffer(NULL);
}

int main(void) {
    test_gap_buffer();
    // Many small edits at moving positions against a plain string.
    GW_GapBuffer* gb = GW_CreateGapBuffer(1);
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
            GW_GapBufferInsert(gb, pos, ins, n);
        } else {
            size_t n = (seed >> 24) % 4;
            if (pos + n > len) n = len - pos;
            memmove(ref + pos, ref + pos + n, len - pos - n + 1);
            GW_GapBufferDelete(gb, pos, n);
        }
        char* t = GW_GapBufferGetText(gb);
        ok = t && strcmp(t, ref) == 0;
        GW_Free(t);
    }
    CHECK(ok && GW_GapBufferLength(gb) == strlen(ref), "3000 random edits match a plain string (%d bytes)", (int)strlen(ref));
    GW_FreeGapBuffer(gb);
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
