# Hoja de ruta: demos faltantes y la bifurcación LowPoly / TrueZ

Siguiendo la estructura de *LearnOpenGL*, ya cubrimos lo básico: la ventana, las coordenadas, la cámara y las texturas. Ahora la arquitectura tiene dos líneas de renderizado:

- `_lowpoly`: estética PS1/retro (mapeo afín);
- `_truez`: fidelidad moderna (corrección de perspectiva).

Así es como implementaríamos y adaptaríamos los tutoriales siguientes.

> **Estado tras el port a libnativegui:** nada de esto está implementado todavía. Para la iluminación (secciones 4 a 6), `nui_rhi` necesita dos cosas que hoy no tiene:
>
> - un layout con normales, por ejemplo `NUI_RHI_VERTEX_LAYOUT_POS_NORMAL_UV`;
> - una etapa de iluminación: luces fijas en el pipeline (como `glLight` en OpenGL 1) o una etapa programable (shaders en GL4/Vulkan; en software, callbacks de vértice y fragmento).
>
> Las dos se pueden agregar sin romper la API: campos nuevos en `NuiRhiPipelineDesc` o en el bloque de push constants. Mientras tanto, el Gouraud de la línea LowPoly se puede calcular en la CPU y pasar como colores de vértice (`POS_UV_COLOR`). El sombreado se multiplica por la textura gracias a la etapa fija (`tint × color × textura`).

---

## 4. Basic Lighting (iluminación básica: ambiente, difusa y especular)

Este tutorial introduce el modelo de iluminación de Phong. Hay que agregar vectores normales a los vértices.

- **`3D_04_lighting_lowpoly.c`:** aplicaremos **sombreado Gouraud**, para mantener el rendimiento y la estética retro.
  - La luz (el producto punto entre la normal y la dirección de la luz) se calcula *sólo en los vértices*.
  - El color resultante se interpola de forma **afín** a lo largo del triángulo.
  - El brillo especular no será perfecto, pero captura la esencia de los juegos de 32 bits.
- **`3D_04_lighting_truez.c`:** aplicaremos **sombreado Phong** real, por píxel.
  - Las normales se interpolan con **corrección de perspectiva**.
  - La luz y el brillo especular se calculan en cada píxel, durante la rasterización.

---

## 5. Lighting Maps (mapas de material)

Este tutorial combina varias texturas en un objeto (un mapa difuso y uno especular) para decidir qué partes reflejan la luz.

- **`3D_05_lightingmaps_lowpoly.c`:** las dos texturas se muestrean con **UV afines**, sin dividir por la profundidad.
  - Por la deformación diagonal de la PS1, los brillos especulares bailan o se distorsionan al girar la cámara: un efecto nostálgico auténtico.
  - Requiere más de un slot de textura; hoy `nui_rhi_cmd_bind_texture` sólo tiene el slot 0.
- **`3D_05_lightingmaps_truez.c`:** muestreo de texturas sin distorsión geométrica.
  - La luz incide en cada material (por ejemplo, el marco de madera frente al centro de acero) respetando la profundidad del modelo.

---

## 6. Light Casters (tipos de luz: direccional, puntual y linterna)

Este tutorial manda estructuras de datos más complejas a la GPU (o, en nuestro caso, al rasterizador) para simular luces que se atenúan con la distancia.

- **`3D_06_lightcasters_lowpoly.c`:** la atenuación por distancia, con sus divisiones, pesa mucho en un procesador de gama baja.
  - Usaremos aproximaciones lineales precalculadas en una tabla, o una niebla por vértice (*vertex fog*), que es barata.
- **`3D_06_lightcasters_truez.c`:** aplicaremos la caída cuadrática (ley de la inversa del cuadrado) exacta en cada píxel, igual que los motores modernos, para linternas y luces puntuales.

---

## 7. Model Loading (carga de modelos .OBJ)

Pasamos de un cubo de 36 vértices a mallas de miles de triángulos cargadas desde un `.obj`. Con `nui_rhi_cmd_draw_indexed` ya se pueden dibujar mallas indexadas.

Los modelos de ejemplo del libro no se pueden traer, porque su licencia no lo permite: hay que usar modelos propios o generados.

- **`3D_07_modelloading_lowpoly.c`:** aquí es donde más luce la estética retro.
  - **Vertex jittering:** se redondean los vértices a píxeles enteros, en la CPU o redondeando la posición proyectada. Al girar un personaje complejo, sus vértices tiemblan (*vertex wobble*) y las texturas saltan.
  - Si apagamos el Z-buffer, ordenaremos los polígonos de atrás hacia adelante en la CPU (*depth sorting*). Así se simulan los clásicos errores de profundidad de la era de 32 bits.
- **`3D_07_modelloading_truez.c`:** el modelo se ve limpio y estable.
  - El Z-buffer de punto flotante del rasterizador por software ordena la profundidad por píxel.
  - El modelo queda sólido, sin temblores, con las texturas bien mapeadas por complejo que sea.
