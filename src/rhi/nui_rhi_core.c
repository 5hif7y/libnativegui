// nui_rhi core: backend selection, backend-independent resources
// (buffers, pipelines, command buffers) and the dispatch to the backend.

#include "nui_rhi_internal.h"
#include "nui_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Device lifetime
// ---------------------------------------------------------------------------

static NuiRhiDevice* alloc_device(NuiRhiBackend backend, NuiWindow* win) {
    NuiRhiDevice* r = (NuiRhiDevice*)calloc(1, sizeof(NuiRhiDevice));
    if (r) {
        r->backend = backend;
        r->window = win;
    }
    return r;
}

NuiRhiDevice* nui_rhi_create_device(NuiWindow* win, NuiRhiBackend backend) {
    if (!win) return NULL;
    NuiRhiDevice* r = alloc_device(backend, win);
    if (!r) return NULL;
    int ok = 0;
    switch (backend) {
        case NUI_RHI_BACKEND_SOFTWARE:
            ok = nui__rhi_software_init_window(r, win);
            break;
        case NUI_RHI_BACKEND_OPENGL1:
#ifdef NATIVEGUI_RENDERER_GL1
            ok = nui__rhi_gl1_init_window(r, win);
#endif
            break;
        case NUI_RHI_BACKEND_VULKAN:
#ifdef NATIVEGUI_RENDERER_VULKAN
            ok = nui__rhi_vulkan_init_window(r, win);
#endif
            break;
        default:
            break;
    }
    if (!ok) {
        free(r);
        return NULL;
    }
    return r;
}

NuiRhiDevice* nui_rhi_create_offscreen_device(NuiRhiBackend backend, int width, int height) {
    if (width <= 0 || height <= 0) return NULL;
    if (backend != NUI_RHI_BACKEND_SOFTWARE && backend != NUI_RHI_BACKEND_VULKAN) return NULL;
    NuiRhiDevice* r = alloc_device(backend, NULL);
    if (!r) return NULL;
    int ok = 0;
    if (backend == NUI_RHI_BACKEND_SOFTWARE) {
        ok = nui__rhi_software_init_offscreen(r, width, height);
    } else {
#ifdef NATIVEGUI_RENDERER_VULKAN
        ok = nui__rhi_vulkan_init_offscreen(r, width, height);
#endif
    }
    if (!ok) {
        free(r);
        return NULL;
    }
    return r;
}

void nui_rhi_destroy_device(NuiRhiDevice* r) {
    if (!r) return;
    nui__rhi2d_destroy(r);
    if (r->ops && r->ops->destroy) r->ops->destroy(r);
    free(r);
}

NuiRhiBackend nui_rhi_get_backend(NuiRhiDevice* r) {
    return r ? r->backend : NUI_RHI_BACKEND_SOFTWARE;
}

const char* nui_rhi_get_backend_name(NuiRhiDevice* r) {
    return (r && r->ops) ? r->ops->name : "none";
}

void nui_rhi_get_size(NuiRhiDevice* r, int* width, int* height) {
    int w = 0, h = 0;
    if (r && r->ops) r->ops->get_size(r, &w, &h);
    if (width) *width = w;
    if (height) *height = h;
}

int nui_rhi_resize(NuiRhiDevice* r, int width, int height) {
    if (!r || width <= 0 || height <= 0) return 0;
    if (r->window || !r->ops->resize) return 1; // window targets follow the window
    return r->ops->resize(r, width, height);
}

void nui_rhi_set_vsync(NuiRhiDevice* r, int on) {
    if (r && r->ops->set_vsync) r->ops->set_vsync(r, on);
}

int nui_rhi_read_pixels(NuiRhiDevice* r, uint32_t* dst) {
    if (!r || !dst) return 0;
    return r->ops->read_pixels(r, dst);
}

void nui_rhi_present(NuiRhiDevice* r) {
    if (r) r->ops->present(r);
}

// ---------------------------------------------------------------------------
// Buffers
// ---------------------------------------------------------------------------

NuiRhiBuffer* nui_rhi_create_buffer(NuiRhiDevice* r, const void* data, size_t size, NuiRhiBufferType type) {
    if (!r) return NULL;
    NuiRhiBuffer* b = (NuiRhiBuffer*)calloc(1, sizeof(NuiRhiBuffer));
    if (!b) return NULL;
    b->type = type;
    if (size) {
        b->data = (unsigned char*)malloc(size);
        if (!b->data) { free(b); return NULL; }
        if (data) memcpy(b->data, data, size);
        else memset(b->data, 0, size);
    }
    b->size = b->capacity = size;
    b->generation = 1;
    return b;
}

int nui_rhi_update_buffer(NuiRhiDevice* r, NuiRhiBuffer* buf, const void* data, size_t size) {
    if (!r || !buf) return 0;
    if (size > buf->capacity) {
        size_t cap = buf->capacity ? buf->capacity : 256;
        while (cap < size) cap *= 2;
        unsigned char* p = (unsigned char*)realloc(buf->data, cap);
        if (!p) return 0;
        buf->data = p;
        buf->capacity = cap;
    }
    if (size) {
        if (data) memcpy(buf->data, data, size);
        else memset(buf->data, 0, size);
    }
    buf->size = size;
    buf->generation++;
    return 1;
}

void nui_rhi_destroy_buffer(NuiRhiDevice* r, NuiRhiBuffer* buf) {
    if (!buf) return;
    if (r && r->ops && r->ops->buffer_destroyed) r->ops->buffer_destroyed(r, buf);
    free(buf->data);
    free(buf);
}

int nui__rhi_draw_in_range(const NuiRhiBuffer* vb, const NuiRhiBuffer* ib, int floats_per_vertex,
                           int indexed, uint32_t count, uint32_t first) {
    if (!vb || count == 0) return 0;
    size_t vcount = vb->size / ((size_t)floats_per_vertex * sizeof(float));
    if (!indexed) return (uint64_t)first + count <= vcount;
    if (!ib) return 0;
    size_t icount = ib->size / sizeof(uint32_t);
    if ((uint64_t)first + count > icount) return 0;
    const uint32_t* idx = (const uint32_t*)ib->data + first;
    for (uint32_t i = 0; i < count; i++) {
        if (idx[i] >= vcount) return 0;
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------

static NuiRhiTexture* texture_alloc(int width, int height, unsigned flags) {
    if (width <= 0 || height <= 0) return NULL;
    NuiRhiTexture* t = (NuiRhiTexture*)calloc(1, sizeof(NuiRhiTexture));
    if (!t) return NULL;
    t->pixels = (uint32_t*)malloc((size_t)width * height * sizeof(uint32_t));
    if (!t->pixels) { free(t); return NULL; }
    t->width = width;
    t->height = height;
    t->flags = flags;
    t->backend_su = t->backend_sv = 1.0f;
    return t;
}

static NuiRhiTexture* texture_register(NuiRhiDevice* r, NuiRhiTexture* t) {
    if (r->ops->texture_created && !r->ops->texture_created(r, t)) {
        free(t->pixels);
        free(t);
        return NULL;
    }
    return t;
}

NuiRhiTexture* nui_rhi_create_texture(NuiRhiDevice* r, const void* pixels, int width, int height, int channels, unsigned flags) {
    if (!r || !pixels || (channels != 1 && channels != 3 && channels != 4)) return NULL;
    NuiRhiTexture* t = texture_alloc(width, height, flags);
    if (!t) return NULL;
    const uint8_t* src = (const uint8_t*)pixels;
    size_t n = (size_t)width * height;
    for (size_t i = 0; i < n; i++) {
        uint32_t a, rr, g, b;
        if (channels == 1) {
            rr = g = b = 255;
            a = src[i];
        } else {
            rr = src[i * channels + 0];
            g = src[i * channels + 1];
            b = src[i * channels + 2];
            a = channels == 4 ? src[i * 4 + 3] : 255;
        }
        t->pixels[i] = (a << 24) | (rr << 16) | (g << 8) | b;
    }
    return texture_register(r, t);
}

NuiRhiTexture* nui_rhi_create_texture_from_image(NuiRhiDevice* r, const NuiImage* img, unsigned flags) {
    if (!r || !img) return NULL;
    const uint32_t* src = img->pixels;
    if (img->frames && img->current_frame >= 0 && img->current_frame < img->frame_count) {
        src = img->frames[img->current_frame];
    }
    if (!src) return NULL;
    NuiRhiTexture* t = texture_alloc(img->w, img->h, flags);
    if (!t) return NULL;
    memcpy(t->pixels, src, (size_t)img->w * img->h * sizeof(uint32_t));
    return texture_register(r, t);
}

NuiRhiTexture* nui_rhi_create_text_texture(NuiRhiDevice* r, NuiFont* font, const char* utf8, int* width, int* height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!r || !font || !utf8 || !*utf8) return NULL;
    // Rasterize with nui_gfx into a memory "window" (only the backbuffer and
    // size are used by the text code): white on black, so the red channel
    // is the glyph coverage.
    const int pad = NUI__RHI_TEXT_PAD;
    int tw = 0, th = 0, line_h = 0;
    nui_gfx_measure_text_utf8(font, utf8, &tw, &th);
    nui_gfx_get_font_metrics(font, NULL, NULL, &line_h);
    if (line_h > th) th = line_h;
    tw += 2 * pad;
    th += 1;
    if (tw <= 2 * pad || th <= 1) return NULL;
    NuiWindow mem;
    memset(&mem, 0, sizeof(mem));
    mem.width = tw;
    mem.height = th;
    mem.backbuffer = (uint32_t*)calloc((size_t)tw * th, sizeof(uint32_t));
    if (!mem.backbuffer) return NULL;
    nui_gfx_draw_text_utf8(&mem, font, pad, 0, utf8, 0xFFFFFFFFu);
    NuiRhiTexture* t = texture_alloc(tw, th, NUI_RHI_TEXTURE_NEAREST | NUI_RHI_TEXTURE_CLAMP);
    if (t) {
        for (size_t i = 0; i < (size_t)tw * th; i++) {
            uint32_t cov = (mem.backbuffer[i] >> 16) & 0xFF;
            t->pixels[i] = (cov << 24) | 0x00FFFFFFu;
        }
        t = texture_register(r, t);
    }
    free(mem.backbuffer);
    if (t) {
        if (width) *width = tw;
        if (height) *height = th;
    }
    return t;
}

int nui_rhi_update_texture(NuiRhiDevice* r, NuiRhiTexture* tex, int x, int y, int width, int height,
                           const uint32_t* pixels, int stride) {
    if (!r || !tex || !pixels || width <= 0 || height <= 0) return 0;
    if (x < 0 || y < 0 || x > tex->width - width || y > tex->height - height) return 0;
    if (stride == 0) stride = width;
    if (stride < width) return 0;
    for (int j = 0; j < height; j++) {
        memcpy(tex->pixels + (size_t)(y + j) * tex->width + x, pixels + (size_t)j * stride,
               (size_t)width * sizeof(uint32_t));
    }
    if (r->ops->texture_updated) return r->ops->texture_updated(r, tex, x, y, width, height);
    return 1;
}

void nui_rhi_get_texture_size(NuiRhiTexture* tex, int* width, int* height) {
    if (width) *width = tex ? tex->width : 0;
    if (height) *height = tex ? tex->height : 0;
}

void nui_rhi_destroy_texture(NuiRhiDevice* r, NuiRhiTexture* tex) {
    if (!tex) return;
    if (r && r->ops->texture_destroyed) r->ops->texture_destroyed(r, tex);
    free(tex->pixels);
    free(tex);
}

// ---------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------

NuiRhiPipeline* nui_rhi_create_pipeline(NuiRhiDevice* r, const NuiRhiPipelineDesc* desc) {
    if (!r || !desc) return NULL;
    if ((unsigned)desc->layout > (unsigned)NUI_RHI_VERTEX_LAYOUT_POS_UV_COLOR) return NULL;
    NuiRhiPipeline* p = (NuiRhiPipeline*)calloc(1, sizeof(NuiRhiPipeline));
    if (!p) return NULL;
    p->desc = *desc;
    // The shader sources are not used by the fixed-function backends; do
    // not keep pointers the caller may free.
    p->desc.vertex_shader = NULL;
    p->desc.fragment_shader = NULL;
    return p;
}

void nui_rhi_destroy_pipeline(NuiRhiDevice* r, NuiRhiPipeline* pipeline) {
    (void)r;
    free(pipeline);
}

// ---------------------------------------------------------------------------
// Command buffers: one recorder for every backend; the backends interpret
// the command list at Submit.
// ---------------------------------------------------------------------------

NuiRhiCmdBuffer* nui_rhi_create_cmd_buffer(NuiRhiDevice* r) {
    if (!r) return NULL;
    NuiRhiCmdBuffer* c = (NuiRhiCmdBuffer*)calloc(1, sizeof(NuiRhiCmdBuffer));
    if (c) c->owner = r;
    return c;
}

void nui_rhi_destroy_cmd_buffer(NuiRhiDevice* r, NuiRhiCmdBuffer* cmd) {
    (void)r;
    if (!cmd) return;
    free(cmd->cmds);
    free(cmd);
}

void nui_rhi_submit(NuiRhiDevice* r, NuiRhiCmdBuffer* cmd) {
    if (!r || !cmd || cmd->owner != r || cmd->count == 0) return;
    r->ops->submit(r, cmd);
}

static NuiRhiCmd* push_cmd(NuiRhiCmdBuffer* c, NuiRhiCmdType type) {
    if (!c) return NULL;
    if (c->count == c->capacity) {
        int cap = c->capacity ? c->capacity * 2 : 64;
        NuiRhiCmd* p = (NuiRhiCmd*)realloc(c->cmds, (size_t)cap * sizeof(NuiRhiCmd));
        if (!p) return NULL; // out of memory: the command is dropped
        c->cmds = p;
        c->capacity = cap;
    }
    NuiRhiCmd* cmd = &c->cmds[c->count++];
    memset(cmd, 0, sizeof(*cmd));
    cmd->type = type;
    return cmd;
}

void nui_rhi_cmd_begin_recording(NuiRhiCmdBuffer* cmd) {
    if (cmd) cmd->count = 0;
}

void nui_rhi_cmd_end_recording(NuiRhiCmdBuffer* cmd) {
    (void)cmd;
}

void nui_rhi_cmd_begin_render_pass(NuiRhiCmdBuffer* cmd, unsigned clear_flags, NuiRhiColor clear_color) {
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_BEGIN_PASS);
    if (c) {
        c->u.clear.flags = clear_flags;
        c->u.clear.color = clear_color;
    }
}

void nui_rhi_cmd_end_render_pass(NuiRhiCmdBuffer* cmd) {
    push_cmd(cmd, NUI__RHI_CMD_END_PASS);
}

void nui_rhi_cmd_clear(NuiRhiCmdBuffer* cmd, unsigned clear_flags, NuiRhiColor clear_color) {
    if (!clear_flags) return;
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_CLEAR);
    if (c) {
        c->u.clear.flags = clear_flags;
        c->u.clear.color = clear_color;
    }
}

void nui_rhi_cmd_bind_pipeline(NuiRhiCmdBuffer* cmd, NuiRhiPipeline* pipeline) {
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_BIND_PIPELINE);
    if (c) c->u.pipeline = pipeline;
}

void nui_rhi_cmd_bind_vertex_buffer(NuiRhiCmdBuffer* cmd, NuiRhiBuffer* buffer) {
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_BIND_VERTEX_BUFFER);
    if (c) c->u.buffer = buffer;
}

void nui_rhi_cmd_bind_index_buffer(NuiRhiCmdBuffer* cmd, NuiRhiBuffer* buffer) {
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_BIND_INDEX_BUFFER);
    if (c) c->u.buffer = buffer;
}

void nui_rhi_cmd_bind_texture(NuiRhiCmdBuffer* cmd, NuiRhiTexture* texture, uint32_t slot) {
    if (slot != 0) return;
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_BIND_TEXTURE);
    if (c) c->u.texture = texture;
}

void nui_rhi_cmd_push_constants(NuiRhiCmdBuffer* cmd, const void* data, size_t size) {
    if (!data || size == 0) return;
    if (size > sizeof(NuiRhiPushConstants)) size = sizeof(NuiRhiPushConstants);
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_PUSH_CONSTANTS);
    if (c) {
        c->u.push.size = (uint32_t)size;
        memcpy(c->u.push.data, data, size);
    }
}

void nui_rhi_cmd_set_scissor(NuiRhiCmdBuffer* cmd, int x, int y, int w, int h) {
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_SET_SCISSOR);
    if (c) {
        c->u.scissor.x = x;
        c->u.scissor.y = y;
        c->u.scissor.w = w < 0 ? 0 : w;
        c->u.scissor.h = h < 0 ? 0 : h;
    }
}

void nui_rhi_cmd_reset_scissor(NuiRhiCmdBuffer* cmd) {
    push_cmd(cmd, NUI__RHI_CMD_RESET_SCISSOR);
}

void nui_rhi_cmd_draw(NuiRhiCmdBuffer* cmd, uint32_t vertex_count, uint32_t first_vertex) {
    if (vertex_count < 3) return;
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_DRAW);
    if (c) {
        c->u.draw.count = vertex_count;
        c->u.draw.first = first_vertex;
    }
}

void nui_rhi_cmd_draw_indexed(NuiRhiCmdBuffer* cmd, uint32_t index_count, uint32_t first_index) {
    if (index_count < 3) return;
    NuiRhiCmd* c = push_cmd(cmd, NUI__RHI_CMD_DRAW_INDEXED);
    if (c) {
        c->u.draw.count = index_count;
        c->u.draw.first = first_index;
    }
}
