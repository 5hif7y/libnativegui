// Bridge nui_input -> libnativegui's event loop (nui_evt_set_backend). See
// nui_input_evt.h.
#include "nui_input_evt.h"
#include <string.h>

// Decodes one UTF-8 character; 0 if invalid or empty.
static uint32_t utf8_first(const char* text) {
    const unsigned char* s = (const unsigned char*)text;
    if (s[0] < 0x80) return s[0];
    int n = (s[0] & 0xE0) == 0xC0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : (s[0] & 0xF8) == 0xF0 ? 4 : 0;
    if (!n) return 0;
    uint32_t cp = s[0] & (0x7F >> n);
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    return cp;
}

int nui_input_evt_translate(const NuiInputEvent* in, NuiEvent out[2], NuiWindow* window) {
    NuiEvent* e = &out[0];
    memset(e, 0, sizeof(*e));
    e->window = window;
    switch (in->type) {
        case NUI_INPUT_EVENT_QUIT:
            e->type = NUI_EVT_TYPE_QUIT;
            return 1;
        case NUI_INPUT_EVENT_WINDOW_RESIZED:
            e->type = NUI_EVT_TYPE_WINDOW_RESIZE;
            e->resize.width = in->data.window.w;
            e->resize.height = in->data.window.h;
            return 1;
        case NUI_INPUT_EVENT_KEY_DOWN:
        case NUI_INPUT_EVENT_KEY_UP:
            e->type = in->type == NUI_INPUT_EVENT_KEY_DOWN ? NUI_EVT_TYPE_KEY_DOWN : NUI_EVT_TYPE_KEY_UP;
            e->key.keycode = in->data.key.keycode;
            e->key.mod = (int)in->data.key.mod; // NUI_INPUT_MOD_* == NUI_EVT_MOD_*
            return 1;
        case NUI_INPUT_EVENT_TEXT_INPUT: {
            uint32_t cp = utf8_first(in->data.text);
            if (!cp) return 0;
            e->type = NUI_EVT_TYPE_TEXT_INPUT;
            if (sizeof(wchar_t) == 2 && cp > 0xFFFF) {
                cp -= 0x10000;
                e->text.character = (wchar_t)(0xD800 + (cp >> 10));
                out[1] = *e;
                out[1].text.character = (wchar_t)(0xDC00 + (cp & 0x3FF));
                return 2;
            }
            e->text.character = (wchar_t)cp;
            return 1;
        }
        case NUI_INPUT_EVENT_MOUSE_MOVE:
            e->type = NUI_EVT_TYPE_MOUSE_MOTION;
            e->mouse_motion.x = in->data.mouse_move.x;
            e->mouse_motion.y = in->data.mouse_move.y;
            return 1;
        case NUI_INPUT_EVENT_MOUSE_DOWN:
        case NUI_INPUT_EVENT_MOUSE_UP:
            e->type = in->type == NUI_INPUT_EVENT_MOUSE_DOWN ? NUI_EVT_TYPE_MOUSE_BUTTON_DOWN : NUI_EVT_TYPE_MOUSE_BUTTON_UP;
            e->mouse_button.x = in->data.mouse_btn.x;
            e->mouse_button.y = in->data.mouse_btn.y;
            e->mouse_button.button = in->data.mouse_btn.button;
            e->mouse_button.clicks = in->data.mouse_btn.clicks ? in->data.mouse_btn.clicks : 1;
            e->mouse_button.mod = in->data.mouse_btn.mod;
            return 1;
        case NUI_INPUT_EVENT_MOUSE_WHEEL: {
            float d = in->data.wheel.dy != 0.0f ? in->data.wheel.dy : in->data.wheel.dx;
            if (d == 0.0f) return 0;
            e->type = NUI_EVT_TYPE_MOUSE_WHEEL;
            e->wheel.x = in->data.wheel.x;
            e->wheel.y = in->data.wheel.y;
            e->wheel.delta = (int)(d * 120.0f + (d > 0 ? 0.5f : -0.5f));
            e->wheel.horizontal = in->data.wheel.dy == 0.0f;
            return 1;
        }
    }
    return 0;
}

static int bridge_poll(void* user_data, NuiEvent* event) {
    NuiInputEvtBridge* b = (NuiInputEvtBridge*)user_data;
    if (b->has_pending) {
        *event = b->pending;
        b->has_pending = 0;
        return 1;
    }
    NuiInputEvent ne;
    NuiEvent out[2];
    while (nui_input_poll_event(&ne)) {
        int n = nui_input_evt_translate(&ne, out, b->window);
        if (n == 0) continue;
        *event = out[0];
        if (n == 2) {
            b->pending = out[1];
            b->has_pending = 1;
        }
        return 1;
    }
    return 0;
}

static int bridge_wait(void* user_data, NuiEvent* event, int timeout_ms) {
    NuiInputEvtBridge* b = (NuiInputEvtBridge*)user_data;
    if (bridge_poll(b, event)) return 1;
    uint64_t deadline = timeout_ms >= 0 ? nui_input_get_ticks() + (uint64_t)timeout_ms : 0;
    for (;;) {
        int left = -1;
        if (timeout_ms >= 0) {
            uint64_t now = nui_input_get_ticks();
            if (now >= deadline) return 0;
            left = (int)(deadline - now);
        }
        NuiInputEvent ne;
        NuiEvent out[2];
        if (!nui_input_wait_event_timeout(&ne, left)) return 0;
        int n = nui_input_evt_translate(&ne, out, b->window);
        if (n == 0) continue;
        *event = out[0];
        if (n == 2) {
            b->pending = out[1];
            b->has_pending = 1;
        }
        return 1;
    }
}

void nui_input_evt_backend(NuiEventBackend* backend, NuiInputEvtBridge* bridge, NuiWindow* window, int flags) {
    memset(bridge, 0, sizeof(*bridge));
    bridge->window = window;
    memset(backend, 0, sizeof(*backend));
    backend->poll_event = bridge_poll;
    backend->wait_event = bridge_wait;
    backend->user_data = bridge;
    backend->flags = flags & NUI_EVT_BACKEND_REPLACE;
    intptr_t h = nui_input_get_wait_handle();
    if (!(flags & NUI_EVT_BACKEND_REPLACE) && h != -1) {
        backend->flags |= NUI_EVT_BACKEND_WAKE_HANDLE;
        backend->wake_handle = h;
    }
}
