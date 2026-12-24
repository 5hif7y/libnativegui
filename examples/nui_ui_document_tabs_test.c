// Headless test of nui_ui_document_tabs: select, close, pin, reorder, overflow.
#include "nui.h"
#include <stdio.h>
#include <string.h>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { checks++; if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg)); } } while (0)

static NuiUiContext* ui;
static NuiUiDocumentTab tabs[20];
static char titles[20][16];
static int count = 3, active = 0;
static NuiUiDocumentTabsResult got; // what the last event produced

static void frame(void) {
    NuiUiDocumentTabsResult o;
    int guard = 0;
    got.select = got.close = got.toggle_pin = got.move_from = got.move_to = -1;
    do {
        nui_ui_begin(ui);
        nui_ui_document_tabs(ui, "docs", (NuiUiRect){ 0, 0, 400, 30 }, tabs, count, active, &o);
        if (o.select >= 0) { got.select = o.select; active = o.select; }
        if (o.close >= 0) got.close = o.close;
        if (o.toggle_pin >= 0) got.toggle_pin = o.toggle_pin;
        if (o.move_from >= 0) {
            got.move_from = o.move_from; got.move_to = o.move_to;
            NuiUiDocumentTab t = tabs[o.move_from]; tabs[o.move_from] = tabs[o.move_to]; tabs[o.move_to] = t;
            if (active == o.move_from) active = o.move_to;
        }
    } while (nui_ui_end(ui) && ++guard < 50);
    CHECK(guard < 50, "the frame settles");
}
static void mouse(NuiEventType type, int x, int button, int clicks) {
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = type;
    if (type == NUI_EVT_TYPE_MOUSE_MOTION) { e.mouse_motion.x = x; e.mouse_motion.y = 15; }
    else { e.mouse_button.x = x; e.mouse_button.y = 15; e.mouse_button.button = button; e.mouse_button.clicks = clicks; }
    nui_ui_handle_event(ui, &e);
    frame();
}
#define MOVE NUI_EVT_TYPE_MOUSE_MOTION
#define DOWN NUI_EVT_TYPE_MOUSE_BUTTON_DOWN
#define UP   NUI_EVT_TYPE_MOUSE_BUTTON_UP

int main(void) {
    NuiWindow* c = nui_gfx_create_canvas(400, 60);
    NuiFont* f = nui_gfx_load_font(NULL, 14.0f);
    ui = nui_ui_create(c, f, NULL);
    if (!c || !f || !ui) { fprintf(stderr, "no canvas or font\n"); return 1; }
    for (int i = 0; i < 20; i++) {
        snprintf(titles[i], sizeof(titles[i]), "Doc%02d", i);
        tabs[i].id = (unsigned)i + 100; tabs[i].title = titles[i];
    }
    int tw = 0, th;
    nui_gfx_measure_text_utf8(f, "Doc00", &tw, &th);
    int w = tw + 42; // title, padding and close button
    frame();
    mouse(MOVE, w + 15, 0, 0); mouse(DOWN, w + 15, 1, 1);
    CHECK(got.select == 1, "a press selects");
    mouse(UP, w + 15, 1, 1);
    CHECK(got.close == -1 && got.move_from == -1, "and nothing else");
    mouse(DOWN, w + 15, 1, 2);
    CHECK(got.toggle_pin == 1, "a double click pins");
    mouse(UP, w + 15, 1, 2);
    mouse(MOVE, 3 * w - 14, 0, 0); mouse(DOWN, 3 * w - 14, 1, 1);
    CHECK(got.close == -1 && got.select == -1, "the close button waits for the release");
    mouse(UP, 3 * w - 14, 1, 1);
    CHECK(got.close == 2, "close button");
    mouse(MOVE, 15, 0, 0); mouse(DOWN, 15, 2, 1);
    CHECK(got.close == 0, "middle click closes");
    mouse(UP, 15, 2, 1);

    // Reorder: the first tab to the third place, one neighbour at a time
    mouse(MOVE, 15, 0, 0); mouse(DOWN, 15, 1, 1);
    mouse(MOVE, w + w / 2 + 5, 0, 0);
    CHECK(got.move_from == 0 && got.move_to == 1 && tabs[1].id == 100 && active == 1, "dragging swaps with the next");
    mouse(MOVE, 2 * w + w / 2 + 5, 0, 0);
    CHECK(tabs[2].id == 100 && tabs[0].id == 101 && active == 2, "and on");
    mouse(MOVE, 5, 0, 0); mouse(MOVE, 4, 0, 0);
    CHECK(tabs[0].id == 100 && tabs[1].id == 101 && tabs[2].id == 102, "and back");
    mouse(UP, 5, 1, 1);

    // Overflow: the active tab is brought into view; the wheel scrolls
    count = 20; active = 19;
    frame();
    mouse(MOVE, 390 - 30, 0, 0); mouse(DOWN, 390 - 30, 1, 1); mouse(UP, 390 - 30, 1, 1);
    CHECK(active == 19, "the last tab is in view");
    NuiEvent e; memset(&e, 0, sizeof(e));
    e.type = NUI_EVT_TYPE_MOUSE_WHEEL; e.wheel.x = 20; e.wheel.y = 15; e.wheel.delta = 120 * 100;
    nui_ui_handle_event(ui, &e); frame();
    mouse(DOWN, 15, 1, 1); mouse(UP, 15, 1, 1);
    CHECK(active == 0, "the wheel scrolls to the first");

    nui_ui_destroy(ui);
    nui_gfx_free_font(f);
    nui_gfx_free_canvas(c);
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
