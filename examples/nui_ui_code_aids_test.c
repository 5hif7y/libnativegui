// Automated headless test: the code view's own line numbers
// (line_number_fn) and tooltips of several lines.
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static int asked_min = 1000, asked_max = -1;
static int get_line(int i, NuiUiCodeLine* out, void* user) {
    (void)user;
    out->text = i % 2 ? "    int x;" : "{";
    out->spans = NULL;
    out->span_count = 0;
    return 1;
}
static int number(int i, void* user) {
    (void)user;
    if (i < asked_min) asked_min = i;
    if (i > asked_max) asked_max = i;
    return i % 2 ? 0 : 100000 + i;
}

static NuiUiContext* ui;
static const char* tip;
static NuiUiCodeViewState st;

static void frame(int own_numbers) {
    do {
        nui_ui_begin(ui);
        NuiUiCodeViewOpts o;
        memset(&o, 0, sizeof(o));
        o.show_line_numbers = 1;
        o.highlight_line = o.scroll_to_line = -1;
        o.state = &st;
        if (own_numbers) { o.line_number_fn = number; o.line_number_max = 100060; }
        nui_ui_code_view(ui, "code", (NuiUiRect){ 0, 0, 400, 200 }, 60, get_line, NULL, &o);
        nui_ui_tooltip(ui, (NuiUiRect){ 0, 200, 400, 100 }, tip);
    } while (nui_ui_end(ui));
}

// The height of the tooltip: the most rows a column has of its color.
static int tooltip_rows(NuiWindow* c, uint32_t color) {
    int w, h, most = 0;
    uint32_t* px = nui_wsi_get_backbuffer(c, &w, &h);
    for (int x = 0; x < w; x++) {
        int n = 0;
        for (int y = 200; y < h; y++) n += (px[y * w + x] & 0xFFFFFF) == (color & 0xFFFFFF);
        if (n > most) most = n;
    }
    return most;
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(400, 300);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    CHECK(c && f);
    if (!c || !f) return 1;
    ui = nui_ui_create(c, f, NULL);
    NuiUiTheme t = *nui_ui_get_theme(ui);
    t.panel = 0xFF123456; // the tooltip's color, told apart from the rest
    nui_ui_set_theme(ui, &t);

    frame(0);
    int narrow = st.origin_x;
    frame(1);
    CHECK(asked_min == 0 && asked_max > 5 && asked_max < 60); // the visible ones
    CHECK(st.origin_x > narrow);                              // room for six digits

    NuiEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_MOTION;
    ev.mouse_motion.x = 20; ev.mouse_motion.y = 220;
    nui_ui_handle_event(ui, &ev);
    tip = "one";
    frame(0);
    int one = tooltip_rows(c, t.panel);
    tip = "one\ntwo\nthree";
    frame(0);
    int three = tooltip_rows(c, t.panel);
    tip = "a long line that does not fit in the four hundred pixels of the window and goes on in the next one";
    frame(0);
    int wrapped = tooltip_rows(c, t.panel);
    int line = (three - one) / 2;
    CHECK(one > 0 && line >= 10);
    CHECK(wrapped >= one + line);
    tip = "averyveryveryveryveryveryveryveryveryveryveryveryveryveryveryveryveryveryveryverylongwordwithoutspaces";
    frame(0);
    CHECK(tooltip_rows(c, t.panel) >= one + line);

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_wsi_destroy_window(c);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
