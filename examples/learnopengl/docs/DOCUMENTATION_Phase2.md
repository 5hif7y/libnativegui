# Documentación de arquitectura y nuevas implementaciones (fase 2)

Este documento detalla las decisiones de arquitectura, de normalización y de renderizado que se tomaron desde la creación de `IRenderer_Explicit.h` hasta las texturas.

> **Actualizado al portarlo a libnativegui** (ramas `feature/irenderer` y `feature/examples-learnopengl`). `IRenderer_Explicit.h` y el `IRenderer.h` 2D de native-excalidraw se unificaron en un módulo, `nui_rhi` (primero se llamó `IRenderer`): `include/nui_rhi.h` es la API explícita y `include/nui_rhi2d.h` la capa 2D. Los backends están en `src/rhi/` y los ejemplos en `examples/learnopengl/`. Las notas marcadas **Hoy** describen el estado actual cuando difiere del original.

## 1. Normalización del motor de renderizado

Uno de los principales problemas de mantener varios backends (software y OpenGL 1.0; Vulkan quedó fuera) es que interpretan de forma distinta los sistemas de coordenadas y el estado gráfico.

### Colores (software frente a hardware)

En la primera versión, los colores de las caras del cubo se inventaban dentro del backend de software, iterando sobre índices estáticos. OpenGL 1.0 copiaba la misma tabla con `glColor3f` para que la CPU y la GPU se vieran igual.

**Hoy:** los backends no inventan colores. El color sale de los datos:
- de los vértices, con el layout `NUI_RHI_VERTEX_LAYOUT_POS_COLOR`;
- de la textura;
- del `tint` de las push constants.

El sombreado fijo es igual en los dos backends: `tint × color de vértice × textura`. El cubo de los ejemplos lo genera `logl_make_cube` con un color por cara, así que la paridad visual sale gratis.

### Orientación de ejes (Y hacia abajo o hacia arriba) y culling

La ventana (GDI/X11) tiene el eje Y hacia abajo y OpenGL lo tiene hacia arriba. Con las mismas matemáticas de `cglm`, eso hacía que las caras se vieran invertidas o desaparecieran por el face culling.

- **Solución:** se expuso `NuiRhiFrontFace` en la creación del pipeline. El motor decide explícitamente qué orden de vértices (horario o antihorario) es el frente.
- **Hoy:** el frente se evalúa siempre en NDC con Y hacia arriba, como OpenGL. El rasterizador por software invierte el signo del área por su cuenta, así que el mismo `front_face` da el mismo resultado en los dos backends.

  El cubo generado es antihorario visto desde afuera, así que los ejemplos activan el culling (`cull_back_faces = 1`). El cubo original no tenía un orden de vértices consistente y lo tenía apagado.

  Los parámetros del pipeline ahora van en una estructura, `NuiRhiPipelineDesc`, en vez de nueve argumentos.

## 2. Control de tiempos y rendimiento (framerate)

### Delta time (dt)

- **Original:** `QueryPerformanceCounter`, que sólo existe en Windows.
- **Hoy:** `nui_wsi_get_ticks()` de libnativegui, que funciona en Win32 y X11 (`logl_clock_tick` en `common/logl_common.h`).

El tiempo entre fotogramas escala las animaciones (la rotación del cubo, la pelota del Breakout), independientemente de si la PC corre a 15 FPS o a 300.

### Limitador de FPS

Se activa por consola con `-fps N` (por defecto 60, y 0 lo desactiva).

- **Original:** `Sleep(ms)`.
- **Hoy:** `nui_evt_wait_timeout`. Espera el resto del fotograma pero sigue atendiendo eventos, así que el teclado no se siente "muerto" mientras tanto. Igual que antes, cede CPU al sistema operativo, algo importante en equipos de gama baja y portátiles.

### Sincronización vertical (V-Sync)

`nui_rhi_set_vsync(r, on)`:
- En OpenGL 1.0 usa `wglSwapIntervalEXT`.
- En software no hace nada: el ritmo lo marca el limitador.

## 3. Layout de vértices (texturas)

Al principio, el renderizador suponía que todos los buffers eran tríos de `float` (X, Y, Z).

- Se agregó `NuiRhiVertexLayout`. **Hoy** tiene cuatro layouts:
  - `POS` (3 floats);
  - `POS_UV` (5);
  - `POS_COLOR` (7);
  - `POS_UV_COLOR` (9; es el que usa la capa 2D).
- El layout forma parte del estado del pipeline. Al ejecutar `nui_rhi_cmd_draw`, el backend ajusta el stride y lee posición, UV y color de donde corresponde.

### Carga de recursos

- **Original:** se integró `stb_image.h` para leer `container.jpg`. Si fallaba, se generaba un tablero de ajedrez.
- **Hoy:** la textura es siempre procedural (`logl_make_texture`: un tablero con marco y una franja diagonal). No se trae ninguna imagen del libro, porque sus assets son CC BY-NC.
- Para imágenes propias existe `nui_rhi_create_texture_from_image`, que toma un `NuiImage` de `nui_gfx_load_image`.

## 4. Mapeo de texturas en los backends

### Backend OpenGL 1.0 (hardware)

- `nui_rhi_create_texture` usa `glGenTextures` y `glTexImage2D`. El filtrado lo eligen los flags: `NUI_RHI_TEXTURE_NEAREST` o `NUI_RHI_TEXTURE_LINEAR`, y `NUI_RHI_TEXTURE_CLAMP` o `NUI_RHI_TEXTURE_REPEAT`.
- En drivers anteriores a la 2.0, las texturas que no miden una potencia de dos se rellenan y se reescalan con la matriz de textura.
- **Hoy** dibuja con vertex arrays de OpenGL 1.1 (`glDrawArrays` y `glDrawElements`), no con `glBegin`/`glEnd` por triángulo. Las coordenadas de textura y los colores salen del mismo buffer.

### Backend de rasterizador por software (CPU)

- **Interpolación baricéntrica:** las funciones de arista, en punto fijo 24.8 con regla top-left, dan los pesos para interpolar profundidad, UV y color en cada píxel.
- **Mapeo afín o con corrección de perspectiva:** lo decide el pipeline (`affine`). Ver `DIFFERENCES_LowPoly_vs_TrueZ.md`.
- **Hoy:**
  - los triángulos se recortan contra los planos near y far, en vez de descartarse enteros si un vértice queda detrás de la cámara;
  - hay filtrado bilineal opcional.
- El "wireframe overlay" y el sombreado por profundidad del prototipo se quitaron del backend. Eran efectos de la demo, no del motor. Si se quieren, van en los datos (colores de vértice) o en una futura etapa programable.

---

**Estado actual:** la API es explícita (layouts fijos, buffers, push constants y comandos grabados). El backend de software es la referencia y tiene tests (`examples/renderer/nui_rhi_test.c`). OpenGL 1.0 y Vulkan (`-DNATIVEGUI_RENDERER_VULKAN=ON`) interpretan los mismos command buffers; los "backends" Vulkan archivados eran stubs y no se portaron, el actual es nuevo.
