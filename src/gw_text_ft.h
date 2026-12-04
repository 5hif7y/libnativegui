// Private interface between gw_draw.c and the optional FreeType text
// backend (gw_text_ft.c). Only used when the library is built with
// NATIVEGUI_FREETYPE (GW_USE_FREETYPE); the default build never includes
// FreeType or HarfBuzz headers.
#ifndef GW_TEXT_FT_H
#define GW_TEXT_FT_H

// The switch of the original native-terminal patch: USE_FREETYPE meant
// FreeType + HarfBuzz. Honoured so builds that globbed src/*.c with
// -DUSE_FREETYPE keep working.
#if defined(USE_FREETYPE) && !defined(GW_USE_FREETYPE)
#define GW_USE_FREETYPE 1
#ifndef GW_USE_HARFBUZZ
#define GW_USE_HARFBUZZ 1
#endif
#endif

#ifdef GW_USE_FREETYPE
#include <stddef.h>
#include <stdint.h>
#include "gw.h"

typedef struct gw_ft_font gw_ft_font;

// Opens a face on data (not copied: it must outlive the font) with the
// same size meaning as stb_truetype's ScaleForPixelHeight: ascent - descent
// = px_size pixels. NULL if FreeType cannot use the data.
gw_ft_font* gw_ft_load(const unsigned char* data, size_t len, float px_size);
void gw_ft_free(gw_ft_font* f);
// 1 if the font's text goes through HarfBuzz (built with it, scalable font).
int gw_ft_shaped(gw_ft_font* f);
// cps: n Unicode codepoints. Same placement as the stb_truetype path: (x, y)
// is the top-left of the line box, baseline at y + ascent; tab = 4 spaces.
void gw_ft_draw(GW_Window* win, gw_ft_font* f, int x, int y, const uint32_t* cps, int n, uint32_t color);
void gw_ft_measure(gw_ft_font* f, const uint32_t* cps, int n, int* width, int* height);
void gw_ft_metrics(gw_ft_font* f, int* ascent, int* descent, int* line_height);
#endif

#endif // GW_TEXT_FT_H
