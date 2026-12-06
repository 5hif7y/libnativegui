# Programs on Wagner's graph library

Examples for libgraph, Alexander Wagner's 2D/3D plotting and menu library, which lives in `src/` of this repository and is ported to libnativegui (formerly LibGW).

| Program | What it shows | Origin | License |
|---|---|---|---|
| `bouncing_box` | A ball with gravity bouncing in a box. It uses the `freedraw` graph type, plus a menu for gravity, time step, radius, elasticity, pause and reset. | Own code, written for the libnativegui port | Repository MIT |

```sh
cmake -S . -B build -DNATIVEGUI_BUILD_EXAMPLES=ON
cmake --build build
```

**Known issue:** on X11 the library draws no text unless a font loads. `src/mygraph.c` asks for `segoeui.ttf` / `arial.ttf` by Windows path, and then falls back to `nui_gfx_load_font`'s Debian paths.

## Pending: the lecture-note examples

The GUI-WIN32X11 work also ported 13 programs from Wagner's lecture notes, *Introduction to Computational Physics, 370* (NDSU, Spring 2016). They are typed in from the notes' listings, with small Win32 additions such as `sleep` → `Sleep`.

The notes do not state any license for these listings. The graph library they use carries GPL-2.0-or-later headers. So it is not clear that they may go into an MIT repository, and **they are not included**.

| File | Listing in the notes | Topic |
|---|---|---|
| `bunnyGUI.c` | 4.5 | Population growth (logistic map) |
| `bunnyGUI2.c` | 4.6 | Bifurcation diagram |
| `sequence.c` | 4.7 | Cobweb plot of iterated maps |
| `Mandelbrot.c` | 4.8 | Mandelbrot and Julia sets |
| `Newton1.c` | 5.1 | Falling ball, time-step error |
| `Newton3.c` | 5.2 | Harmonic oscillator |
| `Projectile.c` | 5.3 | Projectile with air resistance |
| `Projectile2.c` | 6.1 | Euler vs. second-order integrators |
| `freedraw_example.c` | 7.1 (`freedraw.c`) | The `freedraw` graph type |
| `planets.c` | 8.1 | Two-body orbits |
| `planetsAdapt2.c` | 8.2 | Orbits with an adaptive time step |
| `MD.c` | 8.3 | Gravitational N-body |
| `MD-ensemble.c` | 8.4 | Ensemble of perturbed orbits |

Any of these options would unblock them:

- permission from the author, for example to use the listings under MIT;
- a separate GPL repository for them;
- new programs written from the physics alone, without the listings.

Until then they stay in the archived workdir, `LNUI-05-GUI-WIN32X11/apuntes-de-wagner/graph/newgraph/`.

## Note on the library itself

The libgraph sources in `src/` keep Wagner's "GPL-2.0 or later" headers:

- `analyse.c`, `contour.c`, `graph.c`, `menu.c`, `mydraw.c`, `neuzeichnen.c`, `view3d.c`
- and others

The repository's `LICENSE` is MIT. That mismatch predates these examples and needs its own decision.
