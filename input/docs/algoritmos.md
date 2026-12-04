# Análisis Algorítmico: nui_input (antes libnativeueis)

## 1. El Bucle de Eventos (Event Loop)
`nui_input` se basa en un paradigma de *polling* pasivo en lugar de *callbacks*. El algoritmo principal (`nui_input_wait_event`) encapsula llamadas a la API nativa de Windows `ReadConsoleInput` de manera eficiente.

El diseño se aprovecha de que `ReadConsoleInput` puede leer múltiples eventos en lote. En lugar de procesarlos todos inmediatamente, el sistema los drena y los traduce uno a uno a estructuras abstractas (`NuiInputEvent`).

## 2. Detección de Foco y Redimensionamiento
A diferencia de sistemas antiguos que dependían de redibujar ciegamente, `nui_input` intercepta eventos de tipo `WINDOW_BUFFER_SIZE_EVENT` y los emite como `NUI_INPUT_EVENT_WINDOW_RESIZED`. 
Esto permite que las aplicaciones construidas sobre esta capa sean totalmente reactivas:

```
[Usuario cambia tamaño ventana]
          |
    [Win32 API envía señal]
          |
    [nui_input_wait_event la captura] -> Emite evento NUI_INPUT_EVENT_WINDOW_RESIZED
          |
    [El loop principal lo procesa] -> Avisa al renderizador que limpie la pantalla
```

## 3. Traducción de Teclas
El algoritmo de parseo toma eventos `KEY_EVENT` y extrae tanto el código virtual (`wVirtualKeyCode`) como el valor Unicode (`UnicodeChar`), separando las teclas especiales (como flechas o F1-F12) de los inputs de texto crudo.
