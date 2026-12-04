# Recreación de "Learn OpenGL" usando `IRenderer.h`

Este documento describe el plan y la ejecución para recrear los primeros capítulos del libro de aprendizaje *LearnOpenGL*, utilizando la API 2D nativa de `libnativegui` (`nui.h` para el manejo de la ventana y `IRenderer.h` para el dibujado agnóstico por Software/Vulkan).

## Diferencia Arquitectónica Clave

El libro de *LearnOpenGL* enseña una API 3D de bajo nivel (buffers de memoria, shaders y pasadas de renderizado). Dado que nuestro objetivo es testear `IRenderer.h` (que es una API de mayor nivel parecida a un Canvas 2D interactivo), no replicaremos los VBOs y EBOs a bajo nivel, sino que **recrearemos el resultado visual** utilizando las primitivas de `IRenderer`.

## Mapeo de Capítulos a Implementaciones

Se crea un nuevo directorio `recreating-learnopengl-book` donde cada capítulo es un programa independiente:

1.  **Capítulo 1: Hello Window (`01_hello_window.c`)**
    *   *Concepto Original:* Inicializar GLFW y GLAD. Bucle de renderizado limpiando la pantalla con `glClearColor`.
    *   *Nuestra Versión:* Inicializar `NuiWindow` y `IRenderer`. Bucle de renderizado limpiando la pantalla con `Renderer_Clear`.
2.  **Capítulo 2: Hello Triangle (`02_hello_triangle.c`)**
    *   *Concepto Original:* Cargar vértices en un *Vertex Buffer Object* (VBO), crear un *Vertex Array Object* (VAO), compilar *Vertex y Fragment Shaders*, y dibujar con `glDrawArrays`.
    *   *Nuestra Versión:* Definir 3 coordenadas en memoria usando `RVec2`, pedir el lienzo a Vulkan/Software y llamar a `Renderer_FillPolygon`.
3.  **Capítulo 3: Hello Rectangle (`03_hello_rectangle.c`)**
    *   *Concepto Original:* Introducir el *Element Buffer Object* (EBO) para reciclar vértices al dibujar dos triángulos contiguos que forman un rectángulo.
    *   *Nuestra Versión:* Aprovechar que nuestra API ya resuelve polígonos complejos con `Renderer_FillRect`.

### Entorno de Trabajo y Compilación
Dado que el entorno MSVC se accede a través del comando `devmode` en `cmd.exe`, la prioridad de esta primera fase será la consistencia de la lógica y la solidez arquitectónica en C antes que la resolución de pequeñas advertencias de compilador.
