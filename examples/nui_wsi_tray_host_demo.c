// Tray icon against whatever tray the desktop has: a real StatusNotifierItem
// host (xfce4-panel, lxqt-panel, KDE, GNOME + AppIndicator, snixembed...) or
// an XEmbed tray. Maps no window. Prints every tray event; a CLICK swaps the
// icon (NewIcon), a RIGHT_CLICK changes the tooltip (NewToolTip / NewTitle),
// a DOUBLE_CLICK ends it. tools/sni-real-host.sh drives it under Xvfb.
//
//   nui_wsi_tray_host_demo [seconds]     (default 60; NUI_X11_TRAY=sni|xembed)
#include <stdio.h>
#include <stdlib.h>
#include "nui.h"

static NuiImage* make_icon(int size, uint32_t fg, uint32_t bg) {
    uint32_t* px = (uint32_t*)malloc((size_t)size * size * sizeof(uint32_t));
    if (!px) return NULL;
    int c = size / 2, r = size / 2 - 2;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int dx = x - c, dy = y - c;
            px[y * size + x] = dx * dx + dy * dy <= r * r ? fg : bg;
        }
    }
    NuiImage* img = nui_gfx_create_image(size, size, px);
    free(px);
    return img;
}

static const char* action_name(int a) {
    switch (a) {
    case NUI_EVT_TRAY_CLICK: return "CLICK";
    case NUI_EVT_TRAY_RIGHT_CLICK: return "RIGHT_CLICK";
    case NUI_EVT_TRAY_DOUBLE_CLICK: return "DOUBLE_CLICK";
    default: return "?";
    }
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    int seconds = argc > 1 ? atoi(argv[1]) : 60;
    NuiWindow* win = nui_wsi_create_window("nui_wsi_tray_host_demo", 64, 64);
    if (!win) { printf("FAIL: no window\n"); return 1; }
    NuiImage* red = make_icon(22, 0xFFE02020u, 0xFF2040C0u);
    NuiImage* green = make_icon(22, 0xFF20C040u, 0xFFF0C000u);
    NuiTrayIcon* tray = nui_wsi_create_tray_icon(win, 5, red, "nui tray demo");
    if (!tray) { printf("FAIL: nui_wsi_create_tray_icon returned NULL\n"); return 1; }
    printf("READY tray icon created\n");

    uint64_t end = nui_wsi_get_ticks() + (uint64_t)seconds * 1000u;
    int clicks = 0, rights = 0, done = 0;
    while (!done && nui_wsi_get_ticks() < end) {
        NuiEvent ev;
        if (!nui_evt_wait_timeout(&ev, 500)) continue;
        if (ev.type != NUI_EVT_TYPE_TRAY) continue;
        printf("EVENT tray id=%d action=%s\n", ev.tray.id, action_name(ev.tray.action));
        if (ev.tray.action == NUI_EVT_TRAY_CLICK) {
            clicks++;
            nui_wsi_set_tray_icon(tray, clicks % 2 ? green : red);
        } else if (ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK) {
            char tip[64];
            snprintf(tip, sizeof(tip), "right clicks: %d", ++rights);
            nui_wsi_set_tray_tooltip(tray, tip);
        } else if (ev.tray.action == NUI_EVT_TRAY_DOUBLE_CLICK) {
            done = 1;
        }
    }
    printf("END clicks=%d right_clicks=%d double=%d\n", clicks, rights, done);
    nui_wsi_destroy_tray_icon(tray);
    nui_gfx_free_image(red);
    nui_gfx_free_image(green);
    nui_wsi_destroy_window(win);
    return 0;
}
