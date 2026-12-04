// Interactive demo of gw_ui (feat/portmaster-ui): a Portmaster-like layout
// with fake data. Close the window to quit; the tray icon has a menu. The
// fourth page shows the feature/ui-widgets extensions: splitters, table,
// text area, image fit with wheel zoom, menu button, multi-select, modal
// and the light / dark global theme. Font: $NUI_FONT or the platform default.
//
// Build (Developer prompt, repo root, after building the library):
//   cl /nologo /MD /Iinclude examples\gw_ui_demo.c build\nativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /Fe:build\gw_ui_demo.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gw.h"
#include "gw_ui.h"

#define TIMER_CARET 1

static int imax_demo(int a, int b) { return a > b ? a : b; }

static const char* SHIELD_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<path fill='#ffffff' d='M12 2 4 5v6c0 5 3.4 9.7 8 11 4.6-1.3 8-6 8-11V5z'/></svg>";
static const char* GLOBE_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<circle cx='12' cy='12' r='9' fill='none' stroke='#ffffff' stroke-width='2'/>"
    "<path d='M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18' fill='none' stroke='#ffffff' stroke-width='2'/></svg>";
static const char* GRID_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<rect x='3' y='3' width='7' height='7' rx='1.5' fill='#ffffff'/><rect x='14' y='3' width='7' height='7' rx='1.5' fill='#ffffff'/>"
    "<rect x='3' y='14' width='7' height='7' rx='1.5' fill='#ffffff'/><rect x='14' y='14' width='7' height='7' rx='1.5' fill='none' stroke='#ffffff' stroke-width='2'/></svg>";
static const char* PICTURE_SVG =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 160 100'>"
    "<rect width='160' height='100' fill='#2b5f9e'/><circle cx='120' cy='28' r='12' fill='#f5d76e'/>"
    "<path d='M0 100 50 40 85 80 110 55 160 100z' fill='#3e8e5e'/></svg>";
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
    // "Widgets" page
    int split_main, split_right;
    GWUI_Column cols[3];
    int table_sel;
    int show[2];             // Allowed, Blocked
    NuiGapBuf* notes;
    float zoom;
    int light, about_open;
} State;

static const char* font_path(int bold) {
    const char* f = getenv("NUI_FONT");
    if (!f || !*f) f = getenv("GW_FONT"); // the name before nui_
    if (f && *f) return f;
#ifdef _WIN32
    return bold ? "C:\\Windows\\Fonts\\segoeuib.ttf" : "C:\\Windows\\Fonts\\segoeui.ttf";
#else
    return bold ? "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf" : "/usr/share/fonts/TTF/DejaVuSans.ttf";
#endif
}

static void widgets_page(GWUI* ui, State* s, GW_Image* picture, GW_Font* big) {
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    int head[4] = { 0, 130, 190, 150 };
    GWUI_Row(ui, 4, head, 36);
    GWUI_LabelEx(ui, "Widgets", big, t->text, GWUI_ALIGN_LEFT);
    static const char* actions[] = { "Clear notes", "Reset layout", "", "About..." };
    int act = GWUI_MenuButton(ui, "Actions", actions, 4);
    if (act == 0) nui_gapbuf_set_text(s->notes, "", 0);
    if (act == 1) { s->split_main = 520; s->split_right = 220; s->zoom = 1.0f; }
    if (act == 3) s->about_open = 1;
    static const char* kinds[] = { "Allowed", "Blocked" };
    GWUI_MultiSelect(ui, "show", kinds, 2, s->show);
    int light = s->light;
    GWUI_Toggle(ui, "Light theme", &s->light);
    if (light != s->light) {
        GWUI_Theme th = s->light ? GWUI_LightTheme() : GWUI_DefaultTheme();
        GWUI_SetGlobalTheme(&th);
    }

    // The rest: table | (picture / notes).
    GWUI_Row(ui, 1, NULL, 0);
    GWUI_Rect area = GWUI_NextRect(ui);
    GWUI_Rect cr = GWUI_ContentRect(ui);
    area.h = cr.y + cr.h - area.y;
    GWUI_Rect left, right, top, bottom;
    GWUI_Splitter(ui, "main", area, GWUI_SPLIT_LEFT_RIGHT, &s->split_main, 260, 220, &left, &right);
    GWUI_Splitter(ui, "right", right, GWUI_SPLIT_TOP_BOTTOM, &s->split_right, 80, 100, &top, &bottom);

    int idx[NCONN], n = 0;
    for (int i = 0; i < NCONN; i++)
        if (s->show[CONNS[i].blocked ? 1 : 0]) idx[n++] = i;
    int first, end;
    GWUI_BeginTable(ui, "conns", left, s->cols, 3, n, 0, &first, &end);
    for (int k = first; k < end; k++) {
        const Conn* c = &CONNS[idx[k]];
        GWUI_PushIDInt(ui, idx[k]);
        if (GWUI_TableRow(ui, k, idx[k] == s->table_sel)) s->table_sel = idx[k];
        GWUI_TableText(ui, 0, c->app, 0);
        GWUI_TableText(ui, 1, c->domain, t->text_dim);
        GWUI_Badge(ui, c->blocked ? "Blocked" : "Allowed", c->blocked ? t->danger : t->success);
        GWUI_PopID(ui);
    }
    GWUI_EndTable(ui);

    // Picture: fitted, wheel to zoom; a card with a soft shadow behind it.
    GW_Window* win = GWUI_GetWindow(ui);
    GWUI_Rect pic = { top.x + 8, top.y, top.w - 8, top.h - 8 };
    GW_FillRoundRectWithShadow(win, pic.x, pic.y, pic.w, pic.h, t->radius, t->panel, t->border, 8, 0, 3, 0x40000000);
    GWUI_Rect inner = { pic.x + 6, pic.y + 6, pic.w - 12, pic.h - 12 };
    GWUI_DrawImageFit(ui, inner, picture, s->zoom);
    GWUI_WheelZoom(ui, inner, &s->zoom, 0.25f, 8.0f);

    GWUI_BeginPanel(ui, (GWUI_Rect){ bottom.x, bottom.y, bottom.w, bottom.h }, 0);
    GWUI_Rect nb = GWUI_ContentRect(ui);
    GWUI_Row(ui, 1, NULL, 20);
    GWUI_LabelDim(ui, "Notes (gap buffer text area)");
    GWUI_Row(ui, 1, NULL, imax_demo(60, nb.h - 26));
    GWUI_TextArea(ui, "notes", s->notes);
    GWUI_EndPanel(ui);

    if (GWUI_BeginModal(ui, "About these widgets", 420, 230, &s->about_open)) {
        GWUI_Paragraph(ui, "Splitters, table view, multi-line text area on a gap buffer, image fit "
                           "with wheel zoom, menu button, multi-select and this modal, ported to gw_ui "
                           "from FTIRdex and native-notes. Esc, the close button or a click outside closes it.",
                       NULL, t->text);
        GWUI_Row(ui, 2, (int[]){ 0, 120 }, 30);
        GWUI_NextRect(ui); // spacer: the button goes right
        if (GWUI_ButtonEx(ui, "Close", GWUI_BUTTON_PRIMARY, NULL)) s->about_open = 0;
        GWUI_EndModal(ui);
    }
}

static void draw(GWUI* ui, State* s, GW_Image** icons, GW_Font* big) {
    GW_Image* picture = icons[4];
    const GWUI_Theme* t = GWUI_GetTheme(ui);
    int w, h;
    GW_GetWindowSize(GWUI_GetWindow(ui), &w, &h);
    do {
        GWUI_Begin(ui);
        // Sidebar
        GWUI_BeginPanel(ui, (GWUI_Rect){ 0, 0, 64, h }, t->panel);
        static const char* names[] = { "##nav-monitor", "##nav-spn", "##nav-settings", "##nav-widgets" };
        int one[1] = { 0 };
        GWUI_Row(ui, 1, one, 44);
        for (int i = 0; i < 4; i++) {
            if (GWUI_ButtonEx(ui, names[i], s->page == i ? GWUI_BUTTON_PRIMARY : GWUI_BUTTON_FLAT, icons[i])) s->page = i;
        }
        GWUI_EndPanel(ui);

        GWUI_BeginPanel(ui, (GWUI_Rect){ 64, 0, w - 64, h }, 0);
        if (s->page == 0) {
            int head[3] = { 0, 160, 110 };
            GWUI_Row(ui, 3, head, 36);
            GWUI_LabelEx(ui, "Network Activity", big, t->text, GWUI_ALIGN_LEFT);
            GWUI_TextInput(ui, "filter", s->filter, sizeof(s->filter), "Filter...");
            int on = s->interception;
            if (GWUI_ButtonEx(ui, on ? "Pause##ic" : "Resume##ic", on ? GWUI_BUTTON_NORMAL : GWUI_BUTTON_PRIMARY, NULL)) s->interception = !s->interception;
            static const char* tabs[] = { "All", "Allowed", "Blocked" };
            GWUI_Row(ui, 1, NULL, 34);
            GWUI_Tabs(ui, tabs, 3, &s->tab);
            GWUI_Rect area = GWUI_NextRect(ui);
            GWUI_Rect cr = GWUI_ContentRect(ui);
            area.h = cr.y + cr.h - area.y;
            GWUI_BeginScroll(ui, "conns", area);
            int cols[4] = { 140, 0, 90, 80 };
            for (int i = 0; i < NCONN; i++) {
                const Conn* c = &CONNS[i];
                if (s->tab == 1 && c->blocked) continue;
                if (s->tab == 2 && !c->blocked) continue;
                if (s->filter[0] && !strstr(c->domain, s->filter) && !strstr(c->app, s->filter)) continue;
                GWUI_PushIDInt(ui, i);
                GWUI_Row(ui, 4, cols, 32);
                GWUI_Rect rowr = GWUI_NextRect(ui);
                GWUI_Rect full = { rowr.x, rowr.y, GWUI_ContentRect(ui).w, rowr.h };
                int hov, held;
                if (GWUI_Interact(ui, GWUI_GetID(ui, "row"), full, &hov, &held)) s->selected = i;
                if (s->selected == i) GW_FillRoundRect(GWUI_GetWindow(ui), full.x, full.y, full.w, full.h, 4, t->selection);
                else if (hov) GW_FillRoundRect(GWUI_GetWindow(ui), full.x, full.y, full.w, full.h, 4, t->hover);
                GWUI_DrawText(ui, (GWUI_Rect){ rowr.x + 8, rowr.y, rowr.w - 8, rowr.h }, c->app, NULL, t->text, GWUI_ALIGN_LEFT);
                GWUI_LabelDim(ui, c->domain);
                GWUI_Badge(ui, c->blocked ? "Blocked" : "Allowed", c->blocked ? t->danger : t->success);
                char kb[32];
                if (c->bytes) snprintf(kb, sizeof(kb), "%.1f KB", c->bytes / 1024.0); else snprintf(kb, sizeof(kb), "-");
                GWUI_LabelEx(ui, kb, NULL, t->text_dim, GWUI_ALIGN_RIGHT);
                GWUI_PopID(ui);
            }
            GWUI_EndScroll(ui);
        } else if (s->page == 1) {
            GWUI_Row(ui, 1, NULL, 36);
            GWUI_LabelEx(ui, "Safing Privacy Network", big, t->text, GWUI_ALIGN_LEFT);
            GWUI_LabelDim(ui, "Your own hubs: route app traffic through a multi-hop path.");
            int half[2] = { 0, 0 };
            GWUI_Row(ui, 2, half, 30);
            GWUI_Toggle(ui, "Use SPN", &s->spn_on);
            static const char* countries[] = { "Automatic", "Germany (vps)", "Netherlands", "Argentina" };
            GWUI_Select(ui, "exit", countries, 4, &s->exit_country);
            GWUI_Row(ui, 1, NULL, 30);
            GWUI_Label(ui, s->spn_on ? "Connected: 2 hops" : "Disconnected");
            GWUI_Progress(ui, s->spn_on ? 0.72f : 0.0f, t->success);
        } else if (s->page == 3) {
            widgets_page(ui, s, picture, big);
        } else {
            GWUI_Row(ui, 1, NULL, 36);
            GWUI_LabelEx(ui, "Settings", big, t->text, GWUI_ALIGN_LEFT);
            GWUI_Row(ui, 1, NULL, 30);
            GWUI_Toggle(ui, "Block ads", &s->block_ads);
            GWUI_Toggle(ui, "Block trackers", &s->block_trackers);
            GWUI_Checkbox(ui, "Prompt for new apps", &s->prompt_new);
            GWUI_Separator(ui);
            int two[2] = { 200, 220 };
            GWUI_Row(ui, 2, two, 30);
            GWUI_Label(ui, "Default network action");
            static const char* acts[] = { "Allow", "Block", "Prompt" };
            GWUI_Select(ui, "defact", acts, 3, &s->default_action);
        }
        GWUI_EndPanel(ui);
    } while (GWUI_End(ui));
    GW_Present(GWUI_GetWindow(ui));
}

// Writes the backbuffer as a 32-bit BMP (for --shot).
static int save_bmp(GW_Window* win, const char* path) {
    int w, h;
    uint32_t* px = GW_GetBackbuffer(win, &w, &h);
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
    if (!shot) GW_EnableHighDpi();
    GW_Window* win = GW_CreateWindow("gw_ui demo", 980, 640);
    if (!win) return 1;
    float scale = GW_GetDpiScale(win);
    GW_Font* font = GW_LoadFont(font_path(0), 15.0f * scale);
    GW_Font* small = GW_LoadFont(font_path(0), 12.0f * scale);
    GW_Font* big = GW_LoadFont(font_path(1), 20.0f * scale);
    if (!big) big = font;
    GWUI* ui = GWUI_Create(win, font, small);
    if (!ui) { printf("no font: set NUI_FONT to a .ttf file\n"); return 1; }
    GW_Image* icons[5] = {
        GW_LoadSVGFromMemory(SHIELD_SVG, (int)strlen(SHIELD_SVG), 64, 64),
        GW_LoadSVGFromMemory(GLOBE_SVG, (int)strlen(GLOBE_SVG), 64, 64),
        GW_LoadSVGFromMemory(GEAR_SVG, (int)strlen(GEAR_SVG), 64, 64),
        GW_LoadSVGFromMemory(GRID_SVG, (int)strlen(GRID_SVG), 64, 64),
        GW_LoadSVGFromMemory(PICTURE_SVG, (int)strlen(PICTURE_SVG), 640, 400),
    };
    GW_SetWindowIcon(win, icons[0]);
    GW_SetMinWindowSize(win, 640, 420);
    State s;
    memset(&s, 0, sizeof(s));
    s.interception = 1;
    s.block_ads = 1;
    s.selected = -1;
    s.split_main = 520;
    s.split_right = 220;
    s.cols[0] = (GWUI_Column){ "App", 120, GWUI_ALIGN_LEFT };
    s.cols[1] = (GWUI_Column){ "Domain", 0, GWUI_ALIGN_LEFT };
    s.cols[2] = (GWUI_Column){ "Verdict", 90, GWUI_ALIGN_LEFT };
    s.table_sel = -1;
    s.show[0] = s.show[1] = 1;
    s.zoom = 1.0f;
    s.notes = nui_gapbuf_create(256);
    const char* hello = "Type here: arrows, Shift to select, Ctrl+A/C/X/V,\nPageUp/PageDown, wheel and scrollbar.\n";
    nui_gapbuf_set_text(s.notes, hello, strlen(hello));
    if (shot) {
        // Render one frame of a page without showing anything, then exit.
        // Page 4 = the widgets page in the light theme with its modal open.
        s.page = shot_page < 4 ? shot_page : 3;
        s.selected = 1;
        s.spn_on = 1;
        s.table_sel = 3;
        if (shot_page >= 4) {
            GWUI_Theme light = GWUI_LightTheme();
            GWUI_SetGlobalTheme(&light);
            s.light = 1;
            s.about_open = 1;
        }
        draw(ui, &s, icons, big);
        int ok = save_bmp(win, shot);
        GWUI_Destroy(ui);
        GW_DestroyWindow(win);
        return ok ? 0 : 1;
    }
    GW_TrayIcon* tray = GW_CreateTrayIcon(win, 1, icons[0], "gw_ui demo");
    GW_ShowWindow(win, 1);
    GW_SetTimer(win, TIMER_CARET, 530);

    GW_Event ev;
    int running = 1;
    draw(ui, &s, icons, big);
    while (running && GW_WaitEvent(&ev)) {
        GWUI_HandleEvent(ui, &ev);
        switch (ev.type) {
            case GW_EVENT_QUIT: running = 0; continue;
            case GW_EVENT_TIMER: if (!GWUI_TextFocused(ui)) continue; break; // caret blink only
            case GW_EVENT_TRAY:
                if (ev.tray.action == GW_TRAY_RIGHT_CLICK) {
                    const char* items[] = { "Open", "Pause interception", "", "Quit" };
                    int r = GW_ShowPopupMenu(win, items, 4);
                    if (r == 0) GW_FocusWindow(win);
                    if (r == 1) s.interception = 0;
                    if (r == 3) running = 0;
                } else {
                    GW_FocusWindow(win);
                }
                break;
            default: break;
        }
        draw(ui, &s, icons, big);
    }
    GW_DestroyTrayIcon(tray);
    for (int i = 0; i < 5; i++) GW_FreeImage(icons[i]);
    nui_gapbuf_destroy(s.notes);
    GWUI_Destroy(ui);
    if (big != font) GW_FreeFont(big);
    GW_FreeFont(font); GW_FreeFont(small);
    GW_DestroyWindow(win);
    return 0;
}
