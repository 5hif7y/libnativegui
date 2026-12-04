# luigi-inspired demos

Small programs modelled on the examples of [luigi](https://github.com/nakst/luigi), nakst's single-header GUI library for Win32 and X11. They are written on libnativegui's immediate-mode widgets (`nui_ui.h`, `GWUI_*`).

| Program | Based on | What it shows |
|---|---|---|
| `luigi_basic` | The widget panel of `luigi_example.c` | Buttons, a popup menu (`nui_wsi_show_popup_menu`), an HSV color picker, a gauge driven by a slider, and a label that echoes a text field. |
| `luigi_unit_converter` | `unit_converter_example.c` | Three one-column tables (category, from, to), a text field and the converted value. |
| `luigi_theme_demo` | The "Theme Editor" window of `luigi_example.c` | Edits every color of `NuiUiTheme` with the color picker; a preview of all the widgets follows live. |

Everything is drawn with `GWUI_*`, except two widgets that `nui_ui` lacks. Both are in `luigi_common.h` and built on `nui_ui_interact`:

- a horizontal slider;
- the HSV color picker: a hue/saturation wheel and a value bar.

## Building

```sh
cmake -S . -B build -DNATIVEGUI_BUILD_EXAMPLES=ON
cmake --build build
```

The programs work on Win32 and X11. They need a TrueType font:

- by default, Segoe UI on Windows and DejaVu, Noto or Liberation on Linux;
- otherwise, set `NUI_FONT` (or the old `GW_FONT`) to the path of a `.ttf` file.

## Credits and license

These demos follow nakst's luigi examples: the layouts, the widget set, and the unit table (ratio + bias) of `unit_converter_example.c`. luigi is © 2020 nakst and available under the MIT license or in the public domain (Unlicense). Its license text is in [`LICENSE.luigi`](LICENSE.luigi).

The code here is new, written on libnativegui, and is under the repository's MIT license.

An earlier port, in the archived session `LNUI-08-nakst-luigi-to-libnativegui/ports/`, hand-rolled a small IMGUI in every file. These versions replace it with `nui_ui`.
