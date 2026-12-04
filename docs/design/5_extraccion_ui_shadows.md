# Extracción de Primitivas Avanzadas (Bordes Redondeados y Sombras)

Durante el análisis del proyecto `native-excalidraw`, se descubrió que la renderización de **cajas con bordes redondeados y sombras difuminadas (drop shadows)** no estaba soportada de manera nativa por `libnativegui` ni por el motor `IRenderer.h`. 

En su lugar, fue implementada directamente en el archivo de la interfaz de usuario `src/ui/ui_toolbar.c` mediante la manipulación cruda de píxeles utilizando matemáticas de **Signed Distance Fields (SDF)**.

## Diagnóstico de la Implementación Actual

En `ui_toolbar.c` (líneas ~68 a ~173), existen tres funciones que conforman este motor de renderizado por software inyectado:

1.  `UI_BlendPixel`: Una función auxiliar para componer color RGBA usando *alpha blending* clásico sobre el *backbuffer*.
2.  `sdRoundRect`: Una función matemática SDF pura que, dada una posición `(px, py)` y las dimensiones del rectángulo junto con el radio de las esquinas, devuelve la distancia más corta (positiva si está afuera, negativa si está adentro) al borde del rectángulo redondeado.
3.  `UI_FillRoundRectWithShadow`: La función principal que pide el lienzo crudo a la librería (`nui_wsi_get_backbuffer`) e itera sobre un área rectangular. Evalúa el SDF para cada píxel y utiliza `smoothstep` para generar un *anti-aliasing* perfecto en los bordes y un gradiente difuminado para la sombra.

## Propuesta de Extracción a `libnativegui`

Esta funcionalidad es extremadamente útil para modernizar cualquier aplicación (es fundamental para crear diseños *premium* y modernos). No debe vivir aislada en `native-excalidraw`. 

Se propone extraer este código directamente al núcleo de `libnativegui`, creando un nuevo módulo o extendiendo `nui_gfx_draw.c`.

### Código a Exportar (`gw_draw_extended.c` propuesto)

```c
#include "nui.h"
#include <math.h>

// 1. Fusión de píxeles (Alpha Blending)
static void GW_BlendPixel(uint32_t* pixels, int ww, int wh, int x, int y, uint32_t color) {
    if (x < 0 || x >= ww || y < 0 || y >= wh) return;
    uint32_t src = pixels[y * ww + x];
    uint8_t sa = (color >> 24) & 0xFF;
    if (sa == 255) { pixels[y * ww + x] = color; return; }
    if (sa == 0) return;
    
    uint8_t sr = (color >> 16) & 0xFF;
    uint8_t sg = (color >> 8) & 0xFF;
    uint8_t sb = color & 0xFF;
    
    uint8_t dr = (src >> 16) & 0xFF;
    uint8_t dg = (src >> 8) & 0xFF;
    uint8_t db = src & 0xFF;
    
    uint8_t r = (sr * sa + dr * (255 - sa)) / 255;
    uint8_t g = (sg * sa + dg * (255 - sa)) / 255;
    uint8_t b = (sb * sa + db * (255 - sa)) / 255;
    
    pixels[y * ww + x] = (0xFF000000) | (r << 16) | (g << 8) | b;
}

// 2. Función Matemática Signed Distance Field
static float sdRoundRect(float px, float py, float halfW, float halfH, float r) {
    float qx = fabsf(px) - (halfW - r);
    float qy = fabsf(py) - (halfH - r);
    float max_qx = qx > 0.0f ? qx : 0.0f;
    float max_qy = qy > 0.0f ? qy : 0.0f;
    float len = sqrtf(max_qx * max_qx + max_qy * max_qy);
    float max_qxy = qx > qy ? qx : qy;
    float min_q = max_qxy < 0.0f ? max_qxy : 0.0f;
    return len + min_q - r;
}

// 3. Primitiva Pública a agregar en nui.h
void nui_gfx_fill_round_rect_with_shadow(NuiWindow* win, int x, int y, int w, int h, int radius, uint32_t bg_color, uint32_t border_color, int shadow_blur, int shadow_offset_y) {
    int ww, wh;
    uint32_t* pixels = nui_wsi_get_backbuffer(win, &ww, &wh);
    if (!pixels) return;
    
    bool shadow = (shadow_blur > 0);
    float halfW = w / 2.0f;
    float halfH = h / 2.0f;
    float centerX = x + halfW;
    float centerY = y + halfH;
    
    int minX = x - (shadow ? shadow_blur : 0) - 1;
    int minY = y - (shadow ? shadow_blur : 0) - 1;
    int maxX = x + w + (shadow ? shadow_blur : 0) + 1;
    int maxY = y + h + (shadow ? shadow_blur : 0) + shadow_offset_y + 1;
    
    for (int cy = minY; cy <= maxY; cy++) {
        for (int cx = minX; cx <= maxX; cx++) {
            float px = cx - centerX + 0.5f;
            float py = cy - centerY + 0.5f;
            
            // Renderizado de la Sombra
            if (shadow) {
                float sd = sdRoundRect(px, py - shadow_offset_y, halfW, halfH, (float)radius);
                if (sd > 0.0f && sd <= shadow_blur) {
                    float sh_alpha = 1.0f - (sd / shadow_blur);
                    sh_alpha = sh_alpha * sh_alpha * (3.0f - 2.0f * sh_alpha); // smoothstep
                    uint32_t sh_col = ((uint32_t)(40 * sh_alpha) << 24) | 0x000000;
                    GW_BlendPixel(pixels, ww, wh, cx, cy, sh_col);
                }
            }
            
            // Cuerpo y Borde (Anti-aliased)
            float d = sdRoundRect(px, py, halfW, halfH, (float)radius);
            
            if (d <= 0.5f) {
                float outer_a = 0.5f - d; 
                if (outer_a > 1.0f) outer_a = 1.0f;
                if (outer_a < 0.0f) outer_a = 0.0f;
                
                float border_inner_a = d - (-1.5f);
                if (border_inner_a > 1.0f) border_inner_a = 1.0f;
                if (border_inner_a < 0.0f) border_inner_a = 0.0f;
                
                uint32_t final_color = 0xFF000000 | bg_color;
                
                if (border_inner_a > 0.0f) {
                    uint8_t br = (border_color >> 16) & 0xFF;
                    uint8_t bg = (border_color >> 8) & 0xFF;
                    uint8_t bb = border_color & 0xFF;
                    
                    uint8_t gr = (final_color >> 16) & 0xFF;
                    uint8_t gg = (final_color >> 8) & 0xFF;
                    uint8_t gb = final_color & 0xFF;
                    
                    uint8_t r = (uint8_t)(br * border_inner_a + gr * (1.0f - border_inner_a));
                    uint8_t g = (uint8_t)(bg * border_inner_a + gg * (1.0f - border_inner_a));
                    uint8_t b = (uint8_t)(bb * border_inner_a + gb * (1.0f - border_inner_a));
                    
                    final_color = 0xFF000000 | (r << 16) | (g << 8) | b;
                }
                
                final_color = ((uint32_t)(255 * outer_a) << 24) | (final_color & 0xFFFFFF);
                GW_BlendPixel(pixels, ww, wh, cx, cy, final_color);
            }
        }
    }
}
```

Al exponer `nui_gfx_fill_round_rect_with_shadow` (y potencialmente `nui_gfx_draw_round_rect`) de forma oficial en `nui.h`, otros proyectos podrán conseguir interfaces con sombras complejas con una simple llamada de función.
