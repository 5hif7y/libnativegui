# Comparativa técnica: LowPoly (mapeo afín) vs TrueZ (mapeo con corrección de perspectiva)

Este documento explica las diferencias entre los dos ejecutables, `3D_03_textures_lowpoly` y `3D_03_textures_truez`, y cómo las resuelve el **rasterizador por software**.

> **Actualizado al portarlo a libnativegui.**
> - Los dos ejecutables salen de un único `3D_03_textures.c`, que se compila dos veces: `LOGL_AFFINE=1` para lowpoly y sin definir para truez. Sólo cambia el modo inicial: con **P** se alterna en vivo.
> - El flag del pipeline ahora es `NuiRhiPipelineDesc.affine`. Antes era `perspective_correct`, con el significado invertido.
> - El código está en `src/rhi/nui_rhi_software.c` (antes `src/renderer/renderer_software.c`).
> - OpenGL siempre corrige la perspectiva, así que allí `affine` no tiene efecto.

---

## 1. El problema: la perspectiva en una pantalla 2D

Al dibujar objetos 3D en una pantalla 2D, los vértices se proyectan a coordenadas planas (X, Y). Pero el triángulo proyectado no es una imagen lineal del triángulo 3D: con la perspectiva, lo que está más lejos de la cámara se ve más chico.

El problema aparece al rellenar los píxeles del triángulo. Si suponemos que la mitad del triángulo en pantalla corresponde a la mitad de la textura (interpolación lineal en pantalla), ignoramos la profundidad y la textura se deforma.

---

## 2. Enfoque "LowPoly" (mapeo afín)

El mapeo afín (*affine texture mapping*) es la solución barata y rápida de consolas como la PlayStation 1 o la Sega Saturn, que no tenían potencia para hacer cálculos por píxel.

### Cómo funciona en nuestro motor

En `3D_03_textures_lowpoly`, el pipeline se crea con `affine = 1`.

1. El motor asocia las coordenadas UV a los 3 vértices del triángulo ya proyectado en pantalla.
2. Con los pesos baricéntricos (`l0, l1, l2`), hace un promedio ponderado plano para obtener la UV de cada píxel:
   ```c
   u = l0 * u0 + l1 * u1 + l2 * u2;
   v = l0 * v0 + l1 * v1 + l2 * v2;
   ```
3. Con esa UV muestrea la textura y pinta el píxel.

Lo mismo vale para los colores de vértice.

### Ventajas y desventajas

- ✅ **Muy rápido:** cuesta muy pocos ciclos de procesador.
- ✅ **Estética retro:** da el "efecto PS1", en el que las texturas bailan y se doblan.
- ❌ **Deformación en la diagonal:** cada cara del cubo son dos triángulos separados por una diagonal. El mapeo afín rompe la ilusión de profundidad y dobla las líneas rectas de la textura justo sobre esa diagonal.

  La textura procedural tiene una franja diagonal y un tablero para que el quiebre se note.

---

## 3. Enfoque "TrueZ" (mapeo con corrección de perspectiva)

El mapeo con corrección de perspectiva (*perspective-correct texture mapping*) es el estándar de los gráficos modernos. En PC lo trae el hardware de OpenGL y DirectX desde fines de los 90.

### Cómo funciona en nuestro motor

En `3D_03_textures_truez`, el pipeline se crea con `affine = 0`, que es el valor por defecto de una `NuiRhiPipelineDesc` inicializada en cero. Para que la interpolación en pantalla respete la profundidad, el motor hace esto en cada píxel:

1. **En cada vértice:** divide cada atributo por la `W` del vértice y guarda también `1/W`.
   ```c
   a_sobre_w = a * (1.0f / w);
   inv_w     = 1.0f / w;
   ```
2. **Interpolación en pantalla:** interpola esos valores con los mismos pesos baricéntricos:
   ```c
   interp_a_w = l0 * a_w0 + l1 * a_w1 + l2 * a_w2;
   interp_1_w = l0 * inv_w0 + l1 * inv_w1 + l2 * inv_w2;
   ```
3. **Reconstrucción:** deshace la división para recuperar el atributo real:
   ```c
   a = interp_a_w / interp_1_w;
   ```

La profundidad (z en NDC) no necesita esta corrección: ya es lineal en pantalla.

### Ventajas y desventajas

- ✅ **Fidelidad visual:** la textura queda pegada a la geometría en cualquier ángulo y rotación.
- ❌ **Costo:** agrega **una división de punto flotante por píxel** (`1 / interp_1_w`). Pesa en procesadores sin una FPU potente.

---

## 4. Cómo se verifica

`examples/renderer/gw_renderer_test.c` dibuja un quad texturizado que se aleja de la cámara, con la textura mitad negra y mitad blanca:

- la línea `u = 0.5` proyecta en NDC x = 0.25;
- el punto medio del quad en pantalla está en NDC x = 0.

Un píxel entre los dos tiene que salir negro con corrección de perspectiva y blanco con mapeo afín. El test lo comprueba en las dos variantes.

---

## Conclusión

`nui_rhi` (antes `IRenderer`) expone esta decisión a propósito, como un campo del pipeline. Así se puede pasar de un homenaje retro de alto rendimiento (LowPoly/afín) a un enfoque visualmente maduro (TrueZ/perspectiva correcta) sin tocar el motor.
