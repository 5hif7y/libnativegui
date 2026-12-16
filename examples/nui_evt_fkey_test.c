// Automated headless test for function key constants (feat/evt-function-keys).
#include "nui.h"
#include <stdio.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

int main(void) {
    CHECK(NUI_EVT_KEY_F1 == 0x101, "F1 == 0x101");
    CHECK(NUI_EVT_KEY_F2 == NUI_EVT_KEY_F1 + 1, "F2 contiguous");
    CHECK(NUI_EVT_KEY_F5 == NUI_EVT_KEY_F1 + 4, "F5 contiguous");
    CHECK(NUI_EVT_KEY_F12 == 0x10C, "F12 == 0x10C");

    // Ensure no overlap with ASCII letters (upper or lower) or existing navigation keys.
    for (int k = NUI_EVT_KEY_F1; k <= NUI_EVT_KEY_F12; k++) {
        CHECK(k > 0xFF, "F-key above ASCII/Latin-1 range");
        CHECK(k != NUI_EVT_KEY_ESCAPE && k != NUI_EVT_KEY_ENTER && k != NUI_EVT_KEY_TAB,
              "F-key does not overlap special keys");
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
