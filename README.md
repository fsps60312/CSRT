# CSRT — Compute Shader Ray Tracing

A real-time ray-traced 2.5D mining-pod game prototype built with C++ / OpenGL 4.3 compute shaders and a standalone WebGL 2 web port.

## Live Preview

Play directly in your browser (desktop & mobile):  
**https://fsps60312.github.io/CSRT/web/**

## Controls

- **`W`** — Fly (propeller thrust)
- **`A` / `D`** — Drive, tilt, and dig left/right
- **`S`** — Brake / dig down
- **`T` / `G` / `F` / `H` / `R` / `Y`** — Camera controls
- On mobile, use the on-screen touch controls (toggleable via the **Touch** button).

## Versions

- **Web (`web/index.html`)**: Single self-contained HTML file powered by WebGL 2 fragment-shader ray tracing with embedded textures and models. Open locally or host anywhere as a static file.
- **Native (`CMakeLists.txt`)**: C++17 / OpenGL 4.3 compute shader ray tracer using GLFW, GLEW, and GLM with Binned SAH BVH acceleration and a 4-phase adaptive physics loop.

### Building Native (CMake)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Run `playground` with `playground/` as the working directory so shaders and assets load cleanly.
