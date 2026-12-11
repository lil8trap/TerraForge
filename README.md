# TerraForge V2

A C++17 voxel engine built directly on the original TerraForge prototype. Explore a deterministic streamed voxel world with four biomes, mountains, underground caves, trees, lakes, block editing and a live performance HUD. OpenGL 3.3 core, GLFW and GLM; no additional dependencies or external textures.

## Run on macOS (Apple Silicon or Intel)

Open the **TerraForgeV2** folder in VS Code, not the original TerraForge folder. Keep V1 as a baseline. If necessary, install Xcode Command Line Tools (`xcode-select --install`) and Homebrew. In the VS Code terminal:

```sh
brew install cmake glfw glm
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix)"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/terraforge
```

Optional viewer smoke test: `./build/terraforge --smoke` creates a hidden OpenGL window, loads 81 chunks, renders frames and checks for GL errors. It needs a graphical desktop even though the window is hidden. macOS OpenGL is deprecated; the code targets the same core profile as V1 and avoids compute shaders or OpenGL 4.x-only features. V2 has not yet been built or launched on macOS.

## Controls

| Input | Action |
|---|---|
| W A S D | Fly forward/left/back/right |
| Mouse | Look around |
| Q / E | Descend / ascend |
| Left Shift | Faster flight |
| Left click | Remove targeted solid block within 10 units |
| Right click | Place selected material in preceding voxel |
| 1 / 2 / 3 / 4 / 5 / 6 | Grass / dirt / stone / sand / wood / leaves |
| G | Toggle greedy versus exposed-face meshing |
| C | Toggle frustum culling |
| J | Toggle directional shadow mapping |
| F | Toggle wireframe |
| H | Toggle developer dashboard |
| V | Toggle VSync |
| Esc | Exit |

A green crosshair means a solid block is within reach. Fly closer to the terrain before editing. To explore caves, remove blocks or descend through the terrain in fly mode. Block edits survive chunk unloading/reloading during a session. They are not saved to disk. Water is an opaque animated material with Fresnel-style shading, not a translucent fluid simulation.

## What changed

- **World generation:** 16×80×16 chunks; continuous height noise, a separate relief field for mountains, plains/forest/desert/mountain classification, snow at high elevations, deterministic lakes below the water level, interpolated cave noise, and grid-seeded trees. All features are generated in world coordinates, including padded chunk borders.
- **Procedural materials:** pixel-scale world-space shader patterns for grass, dirt, stone, sand, wood, leaves and snow. Grass sides have a distinct dirt base. Textures tile across merged greedy quads. Water has animated shading. No texture assets are required.
- **Editing:** 3D DDA ray traversal with negative coordinates and a finite reach. Edits are stored as sparse world-cell overrides and applied to all affected padded chunks. Resident chunks are remeshed immediately. Asynchronous jobs use a copy of edits and a revision number to discard stale batches.
- **Lighting:** directional sunlight, hemisphere ambient light, distance fog and a 2048×2048 depth shadow map with a 3×3 PCF filter. The shadow map is rebuilt after resident geometry or chunk center changes. If the framebuffer is unsupported, the viewer falls back to unshadowed lighting.
- **Dashboard:** custom dependency-free OpenGL bitmap HUD, frame-time history, FPS, average frame time, drawn/resident chunks, submitted triangles, vertex buffer payload, last CPU batch duration, edit count, biome and optimization states. VBO payload is not total GPU or system memory. VSync is on by default; use V to remove refresh-rate cap when comparing configurations.
- **Preserved:** padded chunk seams, greedy meshing, exposed-face reference mode, parallel CPU generation/meshing, asynchronous chunk streaming, frustum culling, and the original terrain tests. Vertex layout gained one float for material ID.

## Benchmarks and tests

```sh
ctest --test-dir build --output-on-failure
./build/terra_bench 4 > benchmark-v2-m4.csv
./build/terra_bench 4 --classic > benchmark-classic-v2-m4.csv
```

The default workload uses the new terrain. `--classic` restores the V1 terrain generation algorithm for comparable geometry counts, but uses the V2 vertex format, larger padded chunk allocation and meshing implementation; timings and memory cannot be directly equated to V1. Radius 4 means 81 chunks, seed 42. Five runs per configuration, median wall time, up to eight hardware threads. CPU generation and meshing only; excludes GPU uploads, shadows and actual rendering.

### Recorded V2 Linux benchmark (81 chunks)

| Mode | Workers | Median ms | Triangles | Vertex bytes |
|---|---:|---:|---:|---:|
| Face-only | 1 | 106.87 | 261510 | 31381200 |
| Face-only | 5 | 31.31 | 261510 | 31381200 |
| Greedy | 1 | 90.78 | 87838 | 10540560 |
| Greedy | 5 | 28.41 | 87838 | 10540560 |

Greedy meshing reduced triangles and vertex payload by 66.41% for this more detailed workload. The five-worker greedy run was 3.20× faster than the serial greedy run in this environment. See `benchmark-v2-linux.csv` and `benchmark-classic-v2-linux.csv`. Results vary by hardware, world seed, load and compiler.

The historical `benchmark-v1-linux.csv` is from the original prototype. `benchmark-v1-m4.csv` is transcribed from the user's M4 MacBook Air V1 terminal screenshot (81 chunks): 109,568 → 26,792 triangles, 33.65 → 3.94 ms for greedy generation/meshing (one versus eight workers). Those are **V1 results**, not V2 results.

### Headless build

```sh
cmake -S . -B build-headless -DTERRAFORGE_VIEWER=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build-headless --parallel
ctest --test-dir build-headless --output-on-failure
./build-headless/terra_bench 4
```

### Validation status

- Linux release C++ core build and all original/expanded assertions: passed.
- Linux debug AddressSanitizer and UndefinedBehaviorSanitizer terrain tests: passed.
- World, depth and HUD GLSL shader pairs compiled and linked in a Mesa OpenGL 4.5 core context using GLSL 330 source: passed.
- Full GLFW viewer compilation and runtime: not verified in authoring environment because OpenGL, GLFW and GLM development headers are missing. Must be tested locally, including shadow framebuffer, HUD, mouse editing, and visual appearance.
- V1 classic geometry counts reproduced (109568 and 26792 triangles).

## Code map and interview topics

| File | Purpose |
|---|---|
| `src/terrain.hpp` | Data types, materials, chunk, edit and ray APIs |
| `src/terrain.cpp` | Noise generation, caves, trees, greedy masks, DDA traversal, batch workers |
| `src/viewer.cpp` | GLFW camera/input, streamed GPU buffers, shaders, shadow map, HUD |
| `src/benchmark.cpp` | Repeatable CPU benchmarks |
| `tests/tests.cpp` | Original geometry tests plus seam, biome, water, edit and ray tests |

Study why same-material face rectangles can be merged, why each chunk has a padded border, how a DDA ray advances to the next voxel boundary, how stale worker results are rejected using revisions, why GPU calls remain on the main thread, and how shadow depth comparison works. Understand the cost of the added geometry and how to compare CPU time and rendering separately.

## Limitations and next steps

Educational prototype, not a production game engine. Fixed 80-block vertical range, approximate biome transitions, underground caves may require digging to access, opaque water without flow or refraction, no walking collision/physics, no disk persistence, no full GPU memory/timing profiler, no persistent worker pool, and no fully optimized edit indexing. Shadow maps have finite coverage and may exhibit aliasing. DDA ties are resolved in fixed axis order. World size is limited by numeric precision; very distant coordinates are not supported. The graphics changes need local verification. This is AI-assisted starter code; understand and extend it yourself, record your own demo and results, and accurately describe your personal contributions in internship applications.
