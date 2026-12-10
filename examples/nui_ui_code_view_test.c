// Automated headless test for nui_ui_code_view (feat/ui-code-view).
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

typedef struct {
    int lines_fetched;
    int gutter_calls;
    int last_gutter_line;
} MockDoc;

static int get_line_cb(int idx, NuiUiCodeLine* out, void* user) {
    MockDoc* d = (MockDoc*)user;
    d->lines_fetched++;
    static char buf[128];
    static NuiUiCodeSpan spans[2];
    snprintf(buf, sizeof(buf), "int func_%d(void) { return %d; }", idx, idx);
    spans[0].start = 0; spans[0].len = 3; spans[0].color = 0xFF569CD6u;
    spans[1].start = 19; spans[1].len = 6; spans[1].color = 0xFFC586C0u;
    out->text = buf;
    out->spans = spans;
    out->span_count = 2;
    return 1;
}

static void gutter_cb(NuiUiContext* ui, int idx, NuiUiRect gr, void* user) {
    MockDoc* d = (MockDoc*)user;
    d->gutter_calls++;
    d->last_gutter_line = idx;
    if (idx % 5 == 0) {
        nui_gfx_fill_rect_gradient(nui_ui_get_window(ui), gr.x + 2, gr.y + 1, gr.w - 4, gr.h - 2,
                                   0xFF00FF00u, 0xFFFF0000u, 1);
    }
}

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(500, 240);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    NuiUiContext* ui = nui_ui_create(c, f, NULL);
    CHECK(c && f && ui, "setup canvas/font/ui");

    MockDoc doc = { 0, 0, -1 };
    int sx = 0, sy = 0;
    int sl = -1, sc = 0, el = -1, ec = 0;
    NuiUiCodeViewOpts opts;
    memset(&opts, 0, sizeof(opts));
    opts.show_line_numbers = 1;
    opts.gutter_width = 64;
    opts.gutter_fn = gutter_cb;
    opts.gutter_user = &doc;
    opts.highlight_line = 2;
    opts.scroll_to_line = -1;
    opts.scroll_x = &sx;
    opts.scroll_y = &sy;
    opts.sel_start_line = &sl;
    opts.sel_start_col = &sc;
    opts.sel_end_line = &el;
    opts.sel_end_col = &ec;

    // 1. Virtualization: 2000 lines should only fetch & draw visible rows (< 40)
    do {
        nui_ui_begin(ui);
        nui_ui_code_view(ui, "src", (NuiUiRect){ 10, 10, 480, 200 }, 2000, get_line_cb, &doc, &opts);
    } while (nui_ui_end(ui));
    CHECK(doc.lines_fetched > 0 && doc.lines_fetched < 50, "virtualized code view only fetches visible lines");
    CHECK(doc.gutter_calls > 0 && doc.gutter_calls < 50, "gutter callback invoked for visible lines");

    // 2. scroll_to_line jumps to line 500
    doc.lines_fetched = 0;
    doc.gutter_calls = 0;
    opts.scroll_to_line = 500;
    do {
        nui_ui_begin(ui);
        nui_ui_code_view(ui, "src", (NuiUiRect){ 10, 10, 480, 200 }, 2000, get_line_cb, &doc, &opts);
        opts.scroll_to_line = -1;
    } while (nui_ui_end(ui));
    CHECK(sy > 0, "scroll_to_line updated scroll_y");
    CHECK(doc.last_gutter_line >= 500, "gutter rendered around line 500");

    // 3. Click selects a line
    NuiEvent ev; memset(&ev, 0, sizeof(ev));
    ev.type = NUI_EVT_TYPE_MOUSE_MOTION; ev.window = c; ev.mouse_motion.x = 180; ev.mouse_motion.y = 40;
    nui_ui_handle_event(ui, &ev);
    ev.type = NUI_EVT_TYPE_MOUSE_BUTTON_DOWN; ev.mouse_button.button = 1; ev.mouse_button.x = 180; ev.mouse_button.y = 40; ev.mouse_button.clicks = 1;
    nui_ui_handle_event(ui, &ev);
    int clicked_line = -1;
    do {
        nui_ui_begin(ui);
        int cl = nui_ui_code_view(ui, "src", (NuiUiRect){ 10, 10, 480, 200 }, 2000, get_line_cb, &doc, &opts);
        if (cl >= 0) clicked_line = cl;
    } while (nui_ui_end(ui));
    CHECK(clicked_line >= 490 && clicked_line <= 520, "click in scrolled code view returns clicked line near 500");
    CHECK(sl == clicked_line, "selection anchor set on click");

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
