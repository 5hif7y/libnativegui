// Private interface between nui_gfx_draw.c and the optional FreeType text
// backend (nui_gfx_text_ft.c). Only used when the library is built with
// NATIVEGUI_FREETYPE (NUI_GFX_USE_FREETYPE); the default build never includes
// FreeType or HarfBuzz headers.
#ifndef NUI_GFX_TEXT_FT_H
#define NUI_GFX_TEXT_FT_H

// The switch of the original native-terminal patch: USE_FREETYPE meant
// FreeType + HarfBuzz. Honoured so builds that globbed src/*.c with
// -DUSE_FREETYPE keep working.
#if defined(USE_FREETYPE) && !defined(NUI_GFX_USE_FREETYPE)
#define NUI_GFX_USE_FREETYPE 1
#ifndef NUI_GFX_USE_HARFBUZZ
#define NUI_GFX_USE_HARFBUZZ 1
#endif
#endif

#ifdef NUI_GFX_USE_FREETYPE
#include <stddef.h>
#include <stdint.h>
#include "nui.h"

typedef struct nui__gfx_ft_font nui__gfx_ft_font;

// Opens a face on data (not copied: it must outlive the font) with the
// same size meaning as stb_truetype's ScaleForPixelHeight: ascent - descent
// = px_size pixels. NULL if FreeType cannot use the data.
nui__gfx_ft_font* nui__gfx_ft_load(const unsigned char* data, size_t len, float px_size);
void nui__gfx_ft_free(nui__gfx_ft_font* f);
// 1 if the font's text goes through HarfBuzz (built with it, scalable font).
int nui__gfx_ft_shaped(nui__gfx_ft_font* f);
// cps: n Unicode codepoints. Same placement as the stb_truetype path: (x, y)
// is the top-left of the line box, baseline at y + ascent; tab = 4 spaces.
void nui__gfx_ft_draw(NuiWindow* win, nui__gfx_ft_font* f, int x, int y, const uint32_t* cps, int n, uint32_t color);
void nui__gfx_ft_measure(nui__gfx_ft_font* f, const uint32_t* cps, int n, int* width, int* height);
void nui__gfx_ft_metrics(nui__gfx_ft_font* f, int* ascent, int* descent, int* line_height);
#endif

#endif // NUI_GFX_TEXT_FT_H
