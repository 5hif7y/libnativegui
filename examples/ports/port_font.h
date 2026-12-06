// Font lookup shared by the libnativegui ports (examples/ports). nui_gfx_load_font takes
// a .ttf path and silently falls back to a fixed list when it cannot open
// it, so a font *name* ("Consolas") or a missing file never fails there:
// this helper checks the file first. Order: the given path, $NUI_FONT (else
// the old $GW_FONT), the usual system fonts, then nui_gfx_load_font's own
// fallback list.
#ifndef PORT_FONT_H
#define PORT_FONT_H

#include <stdio.h>
#include <stdlib.h>
#include "nui.h"

#define PORT_FONT_MONO 0
#define PORT_FONT_SANS 1

static int port_file_exists(const char* path) {
    FILE* f = path && *path ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    fclose(f);
    return 1;
}

static NuiFont* port_load_font(const char* path, float size, int kind) {
    static const char* mono[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\consola.ttf",
        "C:\\Windows\\Fonts\\cour.ttf",
#else
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf",
        "/usr/share/fonts/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
        "/usr/share/fonts/liberation-mono/LiberationMono-Regular.ttf",
#endif
        NULL
    };
    static const char* sans[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
#endif
        NULL
    };
    if (port_file_exists(path)) return nui_gfx_load_font(path, size);
    const char* env = getenv("NUI_FONT");
    if (!env || !*env) env = getenv("GW_FONT"); // the name before nui_
    if (port_file_exists(env)) return nui_gfx_load_font(env, size);
    const char** list = kind == PORT_FONT_SANS ? sans : mono;
    for (int i = 0; list[i]; i++)
        if (port_file_exists(list[i])) return nui_gfx_load_font(list[i], size);
    return nui_gfx_load_font(NULL, size);
}

#endif // PORT_FONT_H
