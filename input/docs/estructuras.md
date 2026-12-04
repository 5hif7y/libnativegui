# Estructuras de Datos: libnativeueis

## `NG_EventType`
Enum principal que encapsula los estados posibles del sistema:
- `NG_EVENT_NONE`
- `NG_EVENT_QUIT`
- `NG_EVENT_WINDOW_RESIZED`
- `NG_EVENT_KEY_DOWN`
- `NG_EVENT_KEY_UP`
- `NG_EVENT_TEXT_INPUT`

## `NG_Event`
La estructura omnipotente. Como C carece de herencia, utilizamos una estructura de tipo *tagged union* o *variant*:

```c
typedef struct {
    NG_EventType type;
    union {
        struct { int w, h; } window;
        struct { int keycode; bool shift, ctrl, alt; } key;
        char text[8];
    } data;
} NG_Event;
```
Esta estructura está garantizada a ser ligera. Al usar `union`, todos los eventos comparten la misma huella en memoria, lo que permite pasar un simple puntero `&event` al bucle principal de manera ultrarrápida.
