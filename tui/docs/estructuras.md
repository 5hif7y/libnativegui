# Estructuras de Datos: nui_tui (antes libnativetui)

## `NuiTuiColor`
Diseñamos un wrapper simple para encapsular RGB:
```c
typedef struct {
    uint8_t r, g, b;
} NuiTuiColor;
```
Permitiendo paletas TrueColor (24-bit) de manera determinista.

## `NuiTuiCell`
La celda base de la grilla. Guarda el contenido como un array de 4 bytes para soportar glifos UTF-8 (multibyte), junto a su color y estilo.
```c
typedef struct {
    char char_data[4];
    NuiTuiColor fg;
    NuiTuiColor bg;
    uint8_t style;
} NuiTuiCell;
```

## `NuiTuiScreen`
El lienzo maestro. Mantiene memoria del buffer actual (`cells`) y del buffer previo (`prev_cells`) para ejecutar el algoritmo de diffing.
```c
typedef struct {
    int width, height;
    NuiTuiCell* cells;
    NuiTuiCell* prev_cells;
} NuiTuiScreen;
```
