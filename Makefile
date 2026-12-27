# MSVC NMake Makefile for libnativegui (core + libgraph)
# Sources in src\, headers in include\; objects and the library go to the
# repo root (as before). nui_gw_compat.obj exports the old GW_* / GWUI_*
# symbols (CMake: NATIVEGUI_GW_COMPAT); drop it to build without them.

CC = cl
CFLAGS = /nologo /O2 /Iinclude /D_CRT_SECURE_NO_WARNINGS /D_USE_MATH_DEFINES /D_WIN32 /EHsc
LIB_TOOL = lib

OBJS = \
    nui_wsi_win32.obj \
    nui_wsi_win32_ext.obj \
    nui_gfx_draw.obj \
    nui_evt_backend.obj \
    nui_gfx_shapes.obj \
    nui_ui.obj \
    nui_gapbuf.obj \
    nui_wsi_url_policy.obj \
    nui_gw_compat.obj \
    antialiasing.obj \
    analyse.obj \
    color.obj \
    contour.obj \
    cobject3d.obj \
    draw2dgraph.obj \
    draw3dcontour.obj \
    draw3dgraph.obj \
    fftn.obj \
    freedraw.obj \
    graph.obj \
    koord.obj \
    koord2d.obj \
    koord3d.obj \
    menu.obj \
    mydraw.obj \
    mydraw_2d.obj \
    mygraph.obj \
    myrand.obj \
    neuzeichnen.obj \
    objects3d.obj \
    tfield.obj \
    ufield.obj \
    vector.obj \
    view3d.obj

all: libnativegui.lib

libnativegui.lib: $(OBJS)
    $(LIB_TOOL) /nologo /out:libnativegui.lib $(OBJS)

{src}.c.obj:
    $(CC) $(CFLAGS) /c $<

clean:
    del /Q /F *.obj libnativegui.lib
