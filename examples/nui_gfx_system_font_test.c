// Automated headless test for nui_gfx_find_system_font (feat/x11-system-fonts).
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

int main(void) {
    char* ui_path = nui_gfx_find_system_font(NUI_GFX_FONT_UI);
    char* mono_path = nui_gfx_find_system_font(NUI_GFX_FONT_MONO);
    CHECK(ui_path != NULL && ui_path[0] != '\0', "find UI system font");
    CHECK(mono_path != NULL && mono_path[0] != '\0', "find MONO system font");

    if (ui_path) {
        NuiFont* f = nui_gfx_load_font(ui_path, 15.0f);
        CHECK(f != NULL, "load discovered UI font");
        if (f) {
            int w = 0, h = 0;
            nui_gfx_measure_text_utf8(f, "Luke Stackwalker", &w, &h);
            CHECK(w > 0 && h > 0, "measure text with discovered UI font");
            nui_gfx_free_font(f);
        }
        nui_wsi_free(ui_path);
    }

    if (mono_path) {
        NuiFont* f = nui_gfx_load_font(mono_path, 14.0f);
        CHECK(f != NULL, "load discovered MONO font");
        if (f) {
            int w = 0, h = 0;
            nui_gfx_measure_text_utf8(f, "0x00401000 mov rax, rbx", &w, &h);
            CHECK(w > 0 && h > 0, "measure text with discovered MONO font");
            nui_gfx_free_font(f);
        }
        nui_wsi_free(mono_path);
    }

    // NULL font path should now fall back via nui_gfx_find_system_font.
    NuiFont* fallback = nui_gfx_load_font(NULL, 14.0f);
    CHECK(fallback != NULL, "nui_gfx_load_font(NULL, ...) falls back to system font");
    if (fallback) nui_gfx_free_font(fallback);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
