# Arquitectura Agnóstica: Immediate Mode vs Retained Mode

Actualmente, `libnativegui` expone dos formas de trabajar que parecen estar en conflicto o incompletas:
1. **Un núcleo básico (en `nui.h`):** Que funciona más como una capa de abstracción del SO (manejo de ventanas y bucle de eventos) y sobre la cual los proyectos (como `FTIRdex` o `native-mail`) construyen algo parecido a un **Immediate Mode** pero rudimentario (dibujando y evaluando clicks de forma manual en bucles).
2. **Un sistema Retained (`menu.h`):** Que mantiene árboles de estado (`menudat`), jerarquías (`parentmenu`) y dibuja en función de datos preexistentes.

Para lograr una **arquitectura verdaderamente agnóstica**, `libnativegui` debe separar sus responsabilidades en capas claras:

## Capa 1: Core de Ventanas, Renderizado y Eventos (Capa Base)
Esta capa ya existe pero debe ser totalmente ajena a la interfaz de usuario. Su única función es:
*   Crear la ventana y abstraer OS (X11 / Win32).
*   Ofrecer primitivas gráficas aceleradas (`DrawLine`, `DrawRect`, `DrawText`).
*   Capturar los eventos crudos (`MouseClick`, `KeyPress`).

## Capa 2: Subsistemas de Interfaz Gráfica (Capa de Aplicación)
Sobre el Core, `libnativegui` debe exponer **dos módulos separados y opcionales** para construir interfaces:

### A. Módulo IMGUI (Immediate Mode GUI)
*   Se basa en el paradigma en el que la UI se define *cada frame* por código.
*   **Implementación:** Consistiría en funciones como `if (GW_IM_Button("Aceptar")) { ... }`.
*   **Ventajas:** Es ideal para herramientas dinámicas, vistas que cambian constantemente o editores como `native-excalidraw`. No requiere mantener sincronizado un estado interno con la UI.

### B. Módulo Retained Mode (Scene Graph)
*   Se basa en instanciar objetos en memoria (Widgets) y añadirlos a un árbol lógico.
*   **Implementación:** Se inicializa una vez: `btn = GW_CreateButton("Aceptar"); GW_WindowAdd(win, btn);`.
*   **Ventajas:** Es ideal para aplicaciones clásicas, con layouts complejos y estáticos. Optimiza el redibujado usando técnicas de invalidación (solo redibuja los componentes marcados como *dirty*).

## Conclusión Arquitectónica
Para ser agnóstico, `libnativegui` no debe imponer ninguno de los dos métodos, sino exponer su núcleo de dibujo, y luego proporcionar un espacio de nombres `GW_IM_*` para el modo inmediato y un sistema basado en objetos (refactorizando `menu.h`) para el modo retenido. Ambos pueden convivir e incluso usarse en distintas ventanas de una misma aplicación.
