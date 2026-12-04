# Diseño de API: `IRenderer` Explícito (Vulkan / OpenGL 4 / OpenGL 1)

Como solicitaste, este diseño separa completamente el motor gráfico (`IRenderer`) del concepto de interfaz de usuario (`libnativegui`). El único punto de contacto con el sistema operativo será el manejador de la ventana para presentar la imagen.

El desafío de diseñar una API que soporte **Vulkan** (explícito extremo), **OpenGL 4.0** (estado dinámico) y **OpenGL 1.0** (funciones fijas antiguas) requiere una abstracción cuidadosa. 

La solución es un modelo basado en **Command Buffers** (Listas de comandos). Para Vulkan, los comandos se compilan; para OpenGL 4/1, los comandos se ejecutan secuencialmente como un intérprete.

## Estructura Propuesta (Borrador C de Alto Nivel)

A continuación, presento cómo debería verse tu futuro `IRenderer.h` para que sea cómodo, normalizado y de máximo rendimiento.

```c
#ifndef IRENDERER_EXPLICIT_H
#define IRENDERER_EXPLICIT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// --------------------------------------------------------
// 1. Tipos de Datos Opacos (Handles Explícitos)
// --------------------------------------------------------
typedef struct IRenderer IRenderer;
typedef struct IRenderCommandBuffer IRenderCommandBuffer;
typedef struct IRenderBuffer IRenderBuffer;     // Vertex/Index Buffers en VRAM
typedef struct IRenderPipeline IRenderPipeline; // Estado (Shaders, Blending, Depth)
typedef struct IRenderTexture IRenderTexture;   // Imágenes en VRAM

// --------------------------------------------------------
// 2. VTable Principal: Ciclo de Vida y Gestión de Memoria
// --------------------------------------------------------
struct IRendererOps {
    // Contexto y Presentación
    bool (*Init)(IRenderer* self, void* window_handle, int width, int height);
    void (*Resize)(IRenderer* self, int width, int height);
    void (*Present)(IRenderer* self); // Equivalente a glfwSwapBuffers
    void (*Cleanup)(IRenderer* self);

    // Creación Explícita de Memoria y Estado (Upload a VRAM)
    IRenderBuffer*   (*CreateBuffer)(IRenderer* self, const void* data, size_t size, int is_index_buffer);
    void             (*DestroyBuffer)(IRenderer* self, IRenderBuffer* buffer);
    
    IRenderTexture*  (*CreateTexture)(IRenderer* self, const void* pixels, int w, int h, int channels);
    void             (*DestroyTexture)(IRenderer* self, IRenderTexture* tex);
    
    // El Pipeline encapsula Shaders (GL4/VK) o Configuración de Estado Fijo (GL1)
    IRenderPipeline* (*CreatePipeline)(IRenderer* self, const char* vert_shader, const char* frag_shader, bool enable_blending);
    void             (*DestroyPipeline)(IRenderer* self, IRenderPipeline* pipeline);

    // Creación de Command Buffers
    IRenderCommandBuffer* (*CreateCommandBuffer)(IRenderer* self);
    void                  (*DestroyCommandBuffer)(IRenderer* self, IRenderCommandBuffer* cmd);
    
    // Envío a la GPU
    void (*Submit)(IRenderer* self, IRenderCommandBuffer* cmd);
};

// --------------------------------------------------------
// 3. VTable de Comandos (Grabación de Tareas)
// --------------------------------------------------------
// Estas funciones NO dibujan inmediatamente. Graban instrucciones 
// en el IRenderCommandBuffer para ser enviadas en lote (Submit).
struct IRenderCommandBufferOps {
    void (*BeginRecording)(IRenderCommandBuffer* self);
    void (*EndRecording)(IRenderCommandBuffer* self);
    
    // Control de Render Pass
    void (*CmdBeginRenderPass)(IRenderCommandBuffer* self, uint8_t r, uint8_t g, uint8_t b, uint8_t a); // Incluye Clear
    void (*CmdEndRenderPass)(IRenderCommandBuffer* self);
    
    // Bindeo Explícito de Estados
    void (*CmdBindPipeline)(IRenderCommandBuffer* self, IRenderPipeline* pipeline);
    void (*CmdBindVertexBuffer)(IRenderCommandBuffer* self, IRenderBuffer* vertex_buffer);
    void (*CmdBindIndexBuffer)(IRenderCommandBuffer* self, IRenderBuffer* index_buffer);
    void (*CmdBindTexture)(IRenderCommandBuffer* self, IRenderTexture* texture, uint32_t slot);
    
    // Dibujado (Draw Calls)
    void (*CmdDraw)(IRenderCommandBuffer* self, uint32_t vertex_count, uint32_t first_vertex);
    void (*CmdDrawIndexed)(IRenderCommandBuffer* self, uint32_t index_count, uint32_t first_index);
    
    // Paso de datos rápidos (Uniforms / Push Constants)
    void (*CmdPushConstants)(IRenderCommandBuffer* self, const void* data, size_t size);
};

struct IRenderer {
    const struct IRendererOps* ops;
    void* backend_state; // Internos de GL, VK o Software
};

struct IRenderCommandBuffer {
    const struct IRenderCommandBufferOps* ops;
    void* cmd_state;
};

// ... macros estáticas omitidas por brevedad ...

#ifdef __cplusplus
}
#endif

#endif // IRENDERER_EXPLICIT_H
```

## Por qué esta arquitectura funciona para todos:

Al separar el **Manejador de Memoria (`IRendererOps`)** del **Grabador de Comandos (`IRenderCommandBufferOps`)**, logras un milagro arquitectónico que unifica eras tecnológicas muy distintas:

1.  **En Vulkan:**
    *   `CreateBuffer` crea un `VkBuffer` y asigna `VkDeviceMemory`.
    *   `CmdBindPipeline` graba el comando `vkCmdBindPipeline` en un hilo secundario sin tocar la GPU todavía.
    *   `Submit` envía todo a la `VkQueue` de un solo golpe, maximizando el rendimiento.
2.  **En OpenGL 4.0:**
    *   No tiene *Command Buffers* nativos verdaderos. Tu `IRenderCommandBuffer` puede ser un simple `struct` en C que actúe como un array dinámico de bytes (un intérprete).
    *   Cuando el usuario llama a `Submit`, el motor de OpenGL lee ese array de C y ejecuta inmediatamente `glUseProgram`, `glBindVertexArray`, `glDrawArrays` en orden en el hilo principal.
3.  **En OpenGL 1.0 (Fixed-Pipeline):**
    *   `CreatePipeline` no compila shaders (porque GL1 no los soporta). En su lugar, guarda configuraciones de estado (si el blending está activo, iluminación, etc.).
    *   Durante el `Submit`, el motor GL1 ignora los shaders y traduce el `CmdDraw` a bloques iterativos de `glBegin(GL_TRIANGLES)`, `glVertex3f`, `glEnd()`.

Esta normalización te permite programar la lógica del juego (la escena 3D o 2D) una única vez, orientada a comandos explícitos, y estar absolutamente seguro de que correrá de manera óptima tanto en hardware de hace 25 años como en arquitecturas RTX modernas.
