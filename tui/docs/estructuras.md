# Estructuras de Datos: libnativetui

## `NT_Color`
Diseñamos un wrapper simple para encapsular RGB:
```c
typedef struct {
    uint8_t r, g, b;
} NT_Color;
```
Permitiendo paletas TrueColor (24-bit) de manera determinista.

## `NT_Cell`
La celda base de la grilla. Guarda el contenido como un array de 4 bytes para soportar glifos UTF-8 (multibyte), junto a su color y estilo.
```c
typedef struct {
    char char_data[4];
    NT_Color fg;
    NT_Color bg;
    uint8_t style;
} NT_Cell;
```

## `NT_VirtualScreen`
El lienzo maestro. Mantiene memoria del buffer actual (`cells`) y del buffer previo (`prev_cells`) para ejecutar el algoritmo de diffing.
```c
typedef struct {
    int width, height;
    NT_Cell* cells;
    NT_Cell* prev_cells;
} NT_VirtualScreen;
```
