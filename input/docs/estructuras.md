# Estructuras de Datos: nui_input (antes libnativeueis)

## `NuiInputEventType`
Enum principal que encapsula los estados posibles del sistema:
- `NUI_INPUT_EVENT_NONE`
- `NUI_INPUT_EVENT_QUIT`
- `NUI_INPUT_EVENT_WINDOW_RESIZED`
- `NUI_INPUT_EVENT_KEY_DOWN`
- `NUI_INPUT_EVENT_KEY_UP`
- `NUI_INPUT_EVENT_TEXT_INPUT`

## `NuiInputEvent`
La estructura omnipotente. Como C carece de herencia, utilizamos una estructura de tipo *tagged union* o *variant*:

```c
typedef struct {
    NuiInputEventType type;
    union {
        struct { int w, h; } window;
        struct { int keycode; bool shift, ctrl, alt; } key;
        char text[8];
    } data;
} NuiInputEvent;
```
Esta estructura está garantizada a ser ligera. Al usar `union`, todos los eventos comparten la misma huella en memoria, lo que permite pasar un simple puntero `&event` al bucle principal de manera ultrarrápida.
