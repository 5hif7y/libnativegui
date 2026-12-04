// Interactive demo of nui_ui (feat/portmaster-ui): a Portmaster-like layout
// with fake data. Close the window to quit; the tray icon has a menu.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\gw_ui_demo.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\gw_ui_demo.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nui.h"
#include "nui_ui.h"

#define TIMER_CARET 1

static const char* SHIELD_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<path fill='#ffffff' d='M12 2 4 5v6c0 5 3.4 9.7 8 11 4.6-1.3 8-6 8-11V5z'/></svg>";
static const char* GLOBE_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<circle cx='12' cy='12' r='9' fill='none' stroke='#ffffff' stroke-width='2'/>"
    "<path d='M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18' fill='none' stroke='#ffffff' stroke-width='2'/></svg>";
static const char* GEAR_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<circle cx='12' cy='12' r='3.5' fill='none' stroke='#ffffff' stroke-width='2'/>"
    "<path d='M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9l2.1 2.1M17 17l2.1 2.1M4.9 19.1 7 17M17 7l2.1-2.1' stroke='#ffffff' stroke-width='2'/></svg>";

typedef struct { const char* app; const char* domain; int blocked; int bytes; } Conn;
static const Conn CONNS[] = {
    { "firefox.exe", "www.wikipedia.org", 0, 48210 },
    { "firefox.exe", "tracker.example-ads.com", 1, 0 },
    { "svchost.exe", "settings-win.data.microsoft.com", 1, 0 },
    { "spotify.exe", "apresolve.spotify.com", 0, 1220 },
    { "code.exe", "update.code.visualstudio.com", 0, 9400 },
    { "steam.exe", "api.steampowered.com", 0, 30311 },
    { "discord.exe", "gateway.discord.gg", 0, 77120 },
    { "chrome.exe", "doubleclick.net", 1, 0 },
    { "git.exe", "github.com", 0, 512000 },
    { "odin.exe", "odin-lang.org", 0, 2048 },
    { "teams.exe", "teams.microsoft.com", 0, 4500 },
    { "unknown.exe", "evil-c2.example", 1, 0 },
};
#define NCONN ((int)(sizeof(CONNS) / sizeof(CONNS[0])))

typedef struct {
    int page;           // 0 monitor, 1 spn, 2 settings
    int tab;
    char filter[64];
    int selected;
    int spn_on, block_ads, block_trackers, prompt_new;
    int default_action;
    int exit_country;
    int interception;
} State;

static void draw(NuiUiContext* ui, State* s, NuiImage** icons, NuiFont* big) {
    const NuiUiTheme* t = nui_ui_get_theme(ui);
    int w, h;
    nui_wsi_get_window_size(nui_ui_get_window(ui), &w, &h);
    do {
        nui_ui_begin(ui);
        // Sidebar
        nui_ui_begin_panel(ui, (NuiUiRect){ 0, 0, 64, h }, t->panel);
        static const char* names[] = { "##nav-monitor", "##nav-spn", "##nav-settings" };
        int one[1] = { 0 };
        nui_ui_row(ui, 1, one, 44);
        for (int i = 0; i < 3; i++) {
            if (nui_ui_button_ex(ui, names[i], s->page == i ? NUI_UI_BUTTON_PRIMARY : NUI_UI_BUTTON_FLAT, icons[i])) s->page = i;
        }
        nui_ui_end_panel(ui);

        nui_ui_begin_panel(ui, (NuiUiRect){ 64, 0, w - 64, h }, 0);
        if (s->page == 0) {
            int head[3] = { 0, 160, 110 };
            nui_ui_row(ui, 3, head, 36);
            nui_ui_label_ex(ui, "Network Activity", big, t->text, NUI_UI_ALIGN_LEFT);
            nui_ui_text_input(ui, "filter", s->filter, sizeof(s->filter), "Filter...");
            int on = s->interception;
            if (nui_ui_button_ex(ui, on ? "Pause##ic" : "Resume##ic", on ? NUI_UI_BUTTON_NORMAL : NUI_UI_BUTTON_PRIMARY, NULL)) s->interception = !s->interception;
            static const char* tabs[] = { "All", "Allowed", "Blocked" };
            nui_ui_row(ui, 1, NULL, 34);
            nui_ui_tabs(ui, tabs, 3, &s->tab);
            NuiUiRect area = nui_ui_next_rect(ui);
            NuiUiRect cr = nui_ui_content_rect(ui);
            area.h = cr.y + cr.h - area.y;
            nui_ui_begin_scroll(ui, "conns", area);
            int cols[4] = { 140, 0, 90, 80 };
            for (int i = 0; i < NCONN; i++) {
                const Conn* c = &CONNS[i];
                if (s->tab == 1 && c->blocked) continue;
                if (s->tab == 2 && !c->blocked) continue;
                if (s->filter[0] && !strstr(c->domain, s->filter) && !strstr(c->app, s->filter)) continue;
                nui_ui_push_id_int(ui, i);
                nui_ui_row(ui, 4, cols, 32);
                NuiUiRect rowr = nui_ui_next_rect(ui);
                NuiUiRect full = { rowr.x, rowr.y, nui_ui_content_rect(ui).w, rowr.h };
                int hov, held;
                if (nui_ui_interact(ui, nui_ui_get_id(ui, "row"), full, &hov, &held)) s->selected = i;
                if (s->selected == i) nui_gfx_fill_round_rect(nui_ui_get_window(ui), full.x, full.y, full.w, full.h, 4, t->selection);
                else if (hov) nui_gfx_fill_round_rect(nui_ui_get_window(ui), full.x, full.y, full.w, full.h, 4, t->hover);
                nui_ui_draw_text(ui, (NuiUiRect){ rowr.x + 8, rowr.y, rowr.w - 8, rowr.h }, c->app, NULL, t->text, NUI_UI_ALIGN_LEFT);
                nui_ui_label_dim(ui, c->domain);
                nui_ui_badge(ui, c->blocked ? "Blocked" : "Allowed", c->blocked ? t->danger : t->success);
                char kb[32];
                if (c->bytes) snprintf(kb, sizeof(kb), "%.1f KB", c->bytes / 1024.0); else snprintf(kb, sizeof(kb), "-");
                nui_ui_label_ex(ui, kb, NULL, t->text_dim, NUI_UI_ALIGN_RIGHT);
                nui_ui_pop_id(ui);
            }
            nui_ui_end_scroll(ui);
        } else if (s->page == 1) {
            nui_ui_row(ui, 1, NULL, 36);
            nui_ui_label_ex(ui, "Safing Privacy Network", big, t->text, NUI_UI_ALIGN_LEFT);
            nui_ui_label_dim(ui, "Your own hubs: route app traffic through a multi-hop path.");
            int half[2] = { 0, 0 };
            nui_ui_row(ui, 2, half, 30);
            nui_ui_toggle(ui, "Use SPN", &s->spn_on);
            static const char* countries[] = { "Automatic", "Germany (vps)", "Netherlands", "Argentina" };
            nui_ui_select(ui, "exit", countries, 4, &s->exit_country);
            nui_ui_row(ui, 1, NULL, 30);
            nui_ui_label(ui, s->spn_on ? "Connected: 2 hops" : "Disconnected");
            nui_ui_progress(ui, s->spn_on ? 0.72f : 0.0f, t->success);
        } else {
            nui_ui_row(ui, 1, NULL, 36);
            nui_ui_label_ex(ui, "Settings", big, t->text, NUI_UI_ALIGN_LEFT);
            nui_ui_row(ui, 1, NULL, 30);
            nui_ui_toggle(ui, "Block ads", &s->block_ads);
            nui_ui_toggle(ui, "Block trackers", &s->block_trackers);
            nui_ui_checkbox(ui, "Prompt for new apps", &s->prompt_new);
            nui_ui_separator(ui);
            int two[2] = { 200, 220 };
            nui_ui_row(ui, 2, two, 30);
            nui_ui_label(ui, "Default network action");
            static const char* acts[] = { "Allow", "Block", "Prompt" };
            nui_ui_select(ui, "defact", acts, 3, &s->default_action);
        }
        nui_ui_end_panel(ui);
    } while (nui_ui_end(ui));
    nui_wsi_present(nui_ui_get_window(ui));
}

// Writes the backbuffer as a 32-bit BMP (for --shot).
static int save_bmp(NuiWindow* win, const char* path) {
    int w, h;
    uint32_t* px = nui_wsi_get_backbuffer(win, &w, &h);
    FILE* f = fopen(path, "wb");
    if (!f || !px) return 0;
    unsigned int data = (unsigned int)(w * h * 4);
    unsigned char hdr[54] = { 'B', 'M' };
    unsigned int file = 54 + data;
    memcpy(hdr + 2, &file, 4);
    hdr[10] = 54;
    hdr[14] = 40;
    memcpy(hdr + 18, &w, 4);
    int nh = -h; // top-down
    memcpy(hdr + 22, &nh, 4);
    hdr[26] = 1;
    hdr[28] = 32;
    memcpy(hdr + 34, &data, 4);
    fwrite(hdr, 1, 54, f);
    for (int i = 0; i < w * h; i++) { uint32_t p = px[i] | 0xFF000000u; fwrite(&p, 4, 1, f); }
    fclose(f);
    return 1;
}

int main(int argc, char** argv) {
    const char* shot = (argc > 2 && strcmp(argv[1], "--shot") == 0) ? argv[2] : NULL;
    int shot_page = argc > 3 ? atoi(argv[3]) : 0;
    if (!shot) nui_wsi_enable_high_dpi();
    NuiWindow* win = nui_wsi_create_window("nui_ui demo", 980, 640);
    if (!win) return 1;
    float scale = nui_wsi_get_dpi_scale(win);
    NuiFont* font = nui_gfx_load_font("C:\\Windows\\Fonts\\segoeui.ttf", 15.0f * scale);
    NuiFont* small = nui_gfx_load_font("C:\\Windows\\Fonts\\segoeui.ttf", 12.0f * scale);
    NuiFont* big = nui_gfx_load_font("C:\\Windows\\Fonts\\segoeuib.ttf", 20.0f * scale);
    NuiUiContext* ui = nui_ui_create(win, font, small);
    NuiImage* icons[3] = {
        nui_gfx_load_svg_from_memory(SHIELD_SVG, (int)strlen(SHIELD_SVG), 64, 64),
        nui_gfx_load_svg_from_memory(GLOBE_SVG, (int)strlen(GLOBE_SVG), 64, 64),
        nui_gfx_load_svg_from_memory(GEAR_SVG, (int)strlen(GEAR_SVG), 64, 64),
    };
    nui_wsi_set_window_icon(win, icons[0]);
    nui_wsi_set_min_window_size(win, 640, 420);
    State s;
    memset(&s, 0, sizeof(s));
    s.interception = 1;
    s.block_ads = 1;
    s.selected = -1;
    if (shot) {
        // Render one frame of a page without showing anything, then exit.
        s.page = shot_page;
        s.selected = 1;
        s.spn_on = 1;
        draw(ui, &s, icons, big);
        int ok = save_bmp(win, shot);
        nui_ui_destroy(ui);
        nui_wsi_destroy_window(win);
        return ok ? 0 : 1;
    }
    NuiTrayIcon* tray = nui_wsi_create_tray_icon(win, 1, icons[0], "nui_ui demo");
    nui_wsi_show_window(win, 1);
    nui_wsi_set_timer(win, TIMER_CARET, 530);

    NuiEvent ev;
    int running = 1;
    draw(ui, &s, icons, big);
    while (running && nui_evt_wait(&ev)) {
        nui_ui_handle_event(ui, &ev);
        switch (ev.type) {
            case NUI_EVT_TYPE_QUIT: running = 0; continue;
            case NUI_EVT_TYPE_TIMER: if (!nui_ui_text_focused(ui)) continue; break; // caret blink only
            case NUI_EVT_TYPE_TRAY:
                if (ev.tray.action == NUI_EVT_TRAY_RIGHT_CLICK) {
                    const char* items[] = { "Open", "Pause interception", "", "Quit" };
                    int r = nui_wsi_show_popup_menu(win, items, 4);
                    if (r == 0) nui_wsi_focus_window(win);
                    if (r == 1) s.interception = 0;
                    if (r == 3) running = 0;
                } else {
                    nui_wsi_focus_window(win);
                }
                break;
            default: break;
        }
        draw(ui, &s, icons, big);
    }
    nui_wsi_destroy_tray_icon(tray);
    for (int i = 0; i < 3; i++) nui_gfx_free_image(icons[i]);
    nui_ui_destroy(ui);
    nui_gfx_free_font(font); nui_gfx_free_font(small); nui_gfx_free_font(big);
    nui_wsi_destroy_window(win);
    return 0;
}
