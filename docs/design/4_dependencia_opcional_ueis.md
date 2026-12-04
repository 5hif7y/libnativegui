# Desacoplamiento de Interacciones y Eventos (Uso opcional de `libnativeueis`)

Actualmente, `libnativegui` procesa sus eventos de usuario a través de funciones monolíticas definidas en `nui.h` como `nui_evt_wait(NuiEvent*)` y `nui_evt_poll(NuiEvent*)`. Si un proyecto utiliza `libnativeueis` para manejar la interacción de manera avanzada, se genera un solapamiento o una dependencia rígida si intentamos integrarlo a la fuerza.

Para hacer que `libnativeueis` sea una **dependencia completamente opcional**, debemos aplicar un patrón de diseño de **Inversión de Control (IoC)** o un **Adaptador basado en punteros a función (Callbacks)** en C.

## Solución: Interfaz de Sistema de Eventos (Pluggable Event System)

En lugar de codificar la captura de eventos OS directamente (o exigir el uso de una u otra librería), `libnativegui` debe definir una estructura de *backend* de eventos:

```c
// En libnativegui/include/nui_evt_backend.h

typedef struct {
    int (*WaitEvent)(NuiEvent* event);
    int (*PollEvent)(NuiEvent* event);
    void* user_data; // Contexto opcional
} NuiEventBackend;

// Función para reemplazar el motor de eventos interno
void nui_evt_set_backend(NuiEventBackend* backend);
```

### 1. Comportamiento por defecto (Standalone)
Internamente, `libnativegui` declarará su propio backend por defecto (el que usa directamente X11 o Win32). Al iniciarse la ventana, se asigna este backend por defecto para que la librería funcione por sí sola sin depender de nada extra.

### 2. Integración con `libnativeueis` (Dependencia Opcional)
Cuando el usuario quiera usar `libnativeueis`, en el `main.c` de su aplicación (ej. `FTIRdex` o `native-terminal`), simplemente configura el puente:

```c
// En main.c del proyecto cliente

#include "nui.h"
#include "libnativeueis.h" // Incluido SOLO en la app, NO en libnativegui

// Adaptadores para encajar la firma de funciones de UEIS a NuiEvent
int UEIS_WaitEvent_Adapter(NuiEvent* event) {
    UEIS_Event ue_event;
    int result = UEIS_WaitForNext(&ue_event);
    
    // Traducir UEIS_Event a NuiEvent...
    // event->type = ue_event.type ...
    
    return result;
}

int main() {
    NuiWindow* win = nui_wsi_create_window("My App", 800, 600);
    
    // 1. Inicializar el motor avanzado de eventos (UEIS)
    UEIS_Init();
    
    // 2. Crear la estructura adaptadora
    NuiEventBackend ue_backend;
    ue_backend.WaitEvent = UEIS_WaitEvent_Adapter;
    ue_backend.PollEvent = UEIS_PollEvent_Adapter; // similar
    
    // 3. Desacoplar: Inyectar el nuevo backend en libnativegui
    nui_evt_set_backend(&ue_backend);
    
    // 4. Bucle principal
    NuiEvent ev;
    while (nui_evt_wait(&ev)) {
        // ...
    }
}
```

### Ventajas de este enfoque
1. **Cero dependencias:** `libnativegui` ni siquiera necesita conocer la existencia del archivo de cabecera `#include "libnativeueis.h"`.
2. **Dinámico:** Se puede cambiar el motor de eventos en tiempo de ejecución.
3. **Escalable:** Permite en el futuro integrar otros motores de input (Gamepads, SDL, GLFW) sin tocar el código de renderizado de `libnativegui`.
