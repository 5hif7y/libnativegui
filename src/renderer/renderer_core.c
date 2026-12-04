// IRenderer core: backend selection, backend-independent resources
// (buffers, pipelines, command buffers) and the dispatch to the backend.

#include "renderer_internal.h"
#include "gw_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Renderer lifetime
// ---------------------------------------------------------------------------

static IRenderer* alloc_renderer(GW_RendererBackend backend, GW_Window* win) {
    IRenderer* r = (IRenderer*)calloc(1, sizeof(IRenderer));
    if (r) {
        r->backend = backend;
        r->window = win;
    }
    return r;
}

IRenderer* GW_CreateRenderer(GW_Window* win, GW_RendererBackend backend) {
    if (!win) return NULL;
    IRenderer* r = alloc_renderer(backend, win);
    if (!r) return NULL;
    int ok = 0;
    switch (backend) {
        case GW_RENDERER_SOFTWARE:
            ok = ir_software_init_window(r, win);
            break;
        case GW_RENDERER_OPENGL1:
#ifdef NATIVEGUI_RENDERER_GL1
            ok = ir_gl1_init_window(r, win);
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

IRenderer* GW_CreateOffscreenRenderer(GW_RendererBackend backend, int width, int height) {
    if (backend != GW_RENDERER_SOFTWARE || width <= 0 || height <= 0) return NULL;
    IRenderer* r = alloc_renderer(backend, NULL);
    if (!r) return NULL;
    if (!ir_software_init_offscreen(r, width, height)) {
        free(r);
        return NULL;
    }
    return r;
}

void GW_DestroyRenderer(IRenderer* r) {
    if (!r) return;
    ir_2d_destroy(r);
    if (r->ops && r->ops->destroy) r->ops->destroy(r);
    free(r);
}

GW_RendererBackend Renderer_GetBackend(IRenderer* r) {
    return r ? r->backend : GW_RENDERER_SOFTWARE;
}

const char* Renderer_GetBackendName(IRenderer* r) {
    return (r && r->ops) ? r->ops->name : "none";
}

void Renderer_GetSize(IRenderer* r, int* width, int* height) {
    int w = 0, h = 0;
    if (r && r->ops) r->ops->get_size(r, &w, &h);
    if (width) *width = w;
    if (height) *height = h;
}

int Renderer_Resize(IRenderer* r, int width, int height) {
    if (!r || width <= 0 || height <= 0) return 0;
    if (r->window || !r->ops->resize) return 1; // window targets follow the window
    return r->ops->resize(r, width, height);
}

void Renderer_SetVSync(IRenderer* r, int on) {
    if (r && r->ops->set_vsync) r->ops->set_vsync(r, on);
}

int Renderer_ReadPixels(IRenderer* r, uint32_t* dst) {
    if (!r || !dst) return 0;
    return r->ops->read_pixels(r, dst);
}

void Renderer_Present(IRenderer* r) {
    if (r) r->ops->present(r);
}

// ---------------------------------------------------------------------------
// Buffers
// ---------------------------------------------------------------------------

IRenderBuffer* Renderer_CreateBuffer(IRenderer* r, const void* data, size_t size, GW_BufferType type) {
    if (!r) return NULL;
    IRenderBuffer* b = (IRenderBuffer*)calloc(1, sizeof(IRenderBuffer));
    if (!b) return NULL;
    b->type = type;
    if (size) {
        b->data = (unsigned char*)malloc(size);
        if (!b->data) { free(b); return NULL; }
        if (data) memcpy(b->data, data, size);
        else memset(b->data, 0, size);
    }
    b->size = b->capacity = size;
    return b;
}

int Renderer_UpdateBuffer(IRenderer* r, IRenderBuffer* buf, const void* data, size_t size) {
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
    return 1;
}

void Renderer_DestroyBuffer(IRenderer* r, IRenderBuffer* buf) {
    (void)r;
    if (!buf) return;
    free(buf->data);
    free(buf);
}

int ir_draw_in_range(const IRenderBuffer* vb, const IRenderBuffer* ib, int floats_per_vertex,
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

static IRenderTexture* texture_alloc(int width, int height, unsigned flags) {
    if (width <= 0 || height <= 0) return NULL;
    IRenderTexture* t = (IRenderTexture*)calloc(1, sizeof(IRenderTexture));
    if (!t) return NULL;
    t->pixels = (uint32_t*)malloc((size_t)width * height * sizeof(uint32_t));
    if (!t->pixels) { free(t); return NULL; }
    t->width = width;
    t->height = height;
    t->flags = flags;
    t->backend_su = t->backend_sv = 1.0f;
    return t;
}

static IRenderTexture* texture_register(IRenderer* r, IRenderTexture* t) {
    if (r->ops->texture_created && !r->ops->texture_created(r, t)) {
        free(t->pixels);
        free(t);
        return NULL;
    }
    return t;
}

IRenderTexture* Renderer_CreateTexture(IRenderer* r, const void* pixels, int width, int height, int channels, unsigned flags) {
    if (!r || !pixels || (channels != 1 && channels != 3 && channels != 4)) return NULL;
    IRenderTexture* t = texture_alloc(width, height, flags);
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

IRenderTexture* Renderer_CreateTextureFromImage(IRenderer* r, const GW_Image* img, unsigned flags) {
    if (!r || !img) return NULL;
    const uint32_t* src = img->pixels;
    if (img->frames && img->current_frame >= 0 && img->current_frame < img->frame_count) {
        src = img->frames[img->current_frame];
    }
    if (!src) return NULL;
    IRenderTexture* t = texture_alloc(img->w, img->h, flags);
    if (!t) return NULL;
    memcpy(t->pixels, src, (size_t)img->w * img->h * sizeof(uint32_t));
    return texture_register(r, t);
}

IRenderTexture* Renderer_CreateTextTexture(IRenderer* r, GW_Font* font, const char* utf8, int* width, int* height) {
    if (width) *width = 0;
    if (height) *height = 0;
    if (!r || !font || !utf8 || !*utf8) return NULL;
    // Rasterize with LibGW into a memory "window" (only the backbuffer and
    // size are used by the text code): white on black, so the red channel
    // is the glyph coverage.
    const int pad = IR_TEXT_PAD;
    int tw = 0, th = 0, line_h = 0;
    GW_MeasureTextUTF8(font, utf8, &tw, &th);
    GW_GetFontMetrics(font, NULL, NULL, &line_h);
    if (line_h > th) th = line_h;
    tw += 2 * pad;
    th += 1;
    if (tw <= 2 * pad || th <= 1) return NULL;
    GW_Window mem;
    memset(&mem, 0, sizeof(mem));
    mem.width = tw;
    mem.height = th;
    mem.backbuffer = (uint32_t*)calloc((size_t)tw * th, sizeof(uint32_t));
    if (!mem.backbuffer) return NULL;
    GW_DrawTextUTF8(&mem, font, pad, 0, utf8, 0xFFFFFFFFu);
    IRenderTexture* t = texture_alloc(tw, th, GW_TEXTURE_NEAREST | GW_TEXTURE_CLAMP);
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

void Renderer_GetTextureSize(IRenderTexture* tex, int* width, int* height) {
    if (width) *width = tex ? tex->width : 0;
    if (height) *height = tex ? tex->height : 0;
}

void Renderer_DestroyTexture(IRenderer* r, IRenderTexture* tex) {
    if (!tex) return;
    if (r && r->ops->texture_destroyed) r->ops->texture_destroyed(r, tex);
    free(tex->pixels);
    free(tex);
}

// ---------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------

IRenderPipeline* Renderer_CreatePipeline(IRenderer* r, const IRenderPipelineDesc* desc) {
    if (!r || !desc) return NULL;
    if ((unsigned)desc->layout > (unsigned)GW_VERTEX_LAYOUT_POS_UV_COLOR) return NULL;
    IRenderPipeline* p = (IRenderPipeline*)calloc(1, sizeof(IRenderPipeline));
    if (!p) return NULL;
    p->desc = *desc;
    // The shader sources are not used by the fixed-function backends; do
    // not keep pointers the caller may free.
    p->desc.vertex_shader = NULL;
    p->desc.fragment_shader = NULL;
    return p;
}

void Renderer_DestroyPipeline(IRenderer* r, IRenderPipeline* pipeline) {
    (void)r;
    free(pipeline);
}

// ---------------------------------------------------------------------------
// Command buffers: one recorder for every backend; the backends interpret
// the command list at Submit.
// ---------------------------------------------------------------------------

IRenderCommandBuffer* Renderer_CreateCommandBuffer(IRenderer* r) {
    if (!r) return NULL;
    IRenderCommandBuffer* c = (IRenderCommandBuffer*)calloc(1, sizeof(IRenderCommandBuffer));
    if (c) c->owner = r;
    return c;
}

void Renderer_DestroyCommandBuffer(IRenderer* r, IRenderCommandBuffer* cmd) {
    (void)r;
    if (!cmd) return;
    free(cmd->cmds);
    free(cmd);
}

void Renderer_Submit(IRenderer* r, IRenderCommandBuffer* cmd) {
    if (!r || !cmd || cmd->owner != r || cmd->count == 0) return;
    r->ops->submit(r, cmd);
}

static IRCommand* push_cmd(IRenderCommandBuffer* c, IRCommandType type) {
    if (!c) return NULL;
    if (c->count == c->capacity) {
        int cap = c->capacity ? c->capacity * 2 : 64;
        IRCommand* p = (IRCommand*)realloc(c->cmds, (size_t)cap * sizeof(IRCommand));
        if (!p) return NULL; // out of memory: the command is dropped
        c->cmds = p;
        c->capacity = cap;
    }
    IRCommand* cmd = &c->cmds[c->count++];
    memset(cmd, 0, sizeof(*cmd));
    cmd->type = type;
    return cmd;
}

void Cmd_BeginRecording(IRenderCommandBuffer* cmd) {
    if (cmd) cmd->count = 0;
}

void Cmd_EndRecording(IRenderCommandBuffer* cmd) {
    (void)cmd;
}

void Cmd_BeginRenderPass(IRenderCommandBuffer* cmd, unsigned clear_flags, RColor clear_color) {
    IRCommand* c = push_cmd(cmd, IRCMD_BEGIN_PASS);
    if (c) {
        c->u.clear.flags = clear_flags;
        c->u.clear.color = clear_color;
    }
}

void Cmd_EndRenderPass(IRenderCommandBuffer* cmd) {
    push_cmd(cmd, IRCMD_END_PASS);
}

void Cmd_Clear(IRenderCommandBuffer* cmd, unsigned clear_flags, RColor clear_color) {
    if (!clear_flags) return;
    IRCommand* c = push_cmd(cmd, IRCMD_CLEAR);
    if (c) {
        c->u.clear.flags = clear_flags;
        c->u.clear.color = clear_color;
    }
}

void Cmd_BindPipeline(IRenderCommandBuffer* cmd, IRenderPipeline* pipeline) {
    IRCommand* c = push_cmd(cmd, IRCMD_BIND_PIPELINE);
    if (c) c->u.pipeline = pipeline;
}

void Cmd_BindVertexBuffer(IRenderCommandBuffer* cmd, IRenderBuffer* buffer) {
    IRCommand* c = push_cmd(cmd, IRCMD_BIND_VERTEX_BUFFER);
    if (c) c->u.buffer = buffer;
}

void Cmd_BindIndexBuffer(IRenderCommandBuffer* cmd, IRenderBuffer* buffer) {
    IRCommand* c = push_cmd(cmd, IRCMD_BIND_INDEX_BUFFER);
    if (c) c->u.buffer = buffer;
}

void Cmd_BindTexture(IRenderCommandBuffer* cmd, IRenderTexture* texture, uint32_t slot) {
    if (slot != 0) return;
    IRCommand* c = push_cmd(cmd, IRCMD_BIND_TEXTURE);
    if (c) c->u.texture = texture;
}

void Cmd_PushConstants(IRenderCommandBuffer* cmd, const void* data, size_t size) {
    if (!data || size == 0) return;
    if (size > sizeof(IRenderPushConstants)) size = sizeof(IRenderPushConstants);
    IRCommand* c = push_cmd(cmd, IRCMD_PUSH_CONSTANTS);
    if (c) {
        c->u.push.size = (uint32_t)size;
        memcpy(c->u.push.data, data, size);
    }
}

void Cmd_SetScissor(IRenderCommandBuffer* cmd, int x, int y, int w, int h) {
    IRCommand* c = push_cmd(cmd, IRCMD_SET_SCISSOR);
    if (c) {
        c->u.scissor.x = x;
        c->u.scissor.y = y;
        c->u.scissor.w = w < 0 ? 0 : w;
        c->u.scissor.h = h < 0 ? 0 : h;
    }
}

void Cmd_ResetScissor(IRenderCommandBuffer* cmd) {
    push_cmd(cmd, IRCMD_RESET_SCISSOR);
}

void Cmd_Draw(IRenderCommandBuffer* cmd, uint32_t vertex_count, uint32_t first_vertex) {
    if (vertex_count < 3) return;
    IRCommand* c = push_cmd(cmd, IRCMD_DRAW);
    if (c) {
        c->u.draw.count = vertex_count;
        c->u.draw.first = first_vertex;
    }
}

void Cmd_DrawIndexed(IRenderCommandBuffer* cmd, uint32_t index_count, uint32_t first_index) {
    if (index_count < 3) return;
    IRCommand* c = push_cmd(cmd, IRCMD_DRAW_INDEXED);
    if (c) {
        c->u.draw.count = index_count;
        c->u.draw.first = first_index;
    }
}
