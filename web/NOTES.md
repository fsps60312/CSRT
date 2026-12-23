# CSRT WebGPU / WebGL 2 Port — Technical Notes

Reference notes for maintaining `web/index.html` without re-introducing desktop/mobile regressions.

## Architecture & Constraints

- **Single self-contained HTML file**: `web/index.html` must stay zero-dependency and standalone so it can be opened locally or embedded directly in a Blogspot HTML post.
- **Blogspot snippet markers**: Keep everything needed to run the widget strictly between `<!-- BLOGSPOT SNIPPET START ... -->` and `<!-- BLOGSPOT SNIPPET END -->`. Scope all CSS under `#csrt-root` / `#csrt-*` / `.csrt-*` so it does not leak into the host blog theme.
- **Embedded assets**: `Copper.png`, `Soil.png`, and `GasStation.obj` are inlined at the top of `<script>` (`ASSET_COPPER_PNG`, `ASSET_SOIL_PNG`, `ASSET_GAS_VERTS`, `ASSET_GAS_FACES`).
- **Dual GPU backends (WebGPU primary + automatic WebGL 2 fallback)**:
  - **WebGPU (`WebGPURenderer`, default when `navigator.gpu` is available)**: Real WGSL `@compute @workgroup_size(8, 8)` ray tracer reading 1D storage buffers with **64-byte conservative `fp16` SoA BVH4** (`unpack2x16float`), **36-byte packed `TriangleGeom`** (with deferred `v0` backface fetch), writing to an `rgba8unorm` storage texture and blitting via a 3-vertex fullscreen triangle.
  - **WebGL 2 (`WebGL2Renderer`, automatic fallback & A/B baseline)**: Fullscreen fragment shader (`FS_SRC`) reading 1024-wide `RGBA32F` data textures via `texelFetch`.
  - Users can switch live via the `GPU:` toolbar dropdown (which swaps a fresh `<canvas>` since HTML5 canvases cannot change context type) or via `?renderer=webgl2` / `?renderer=webgpu`.
- **Ported C++ architecture**:
  - Synchronized 4-phase adaptive physics loop (`ResetForces` → `ComputeForces` → `GetMaxSafeDt` → `UpdateVelocity` → `UpdatePosition`), followed by once-per-frame `PrepareRender`.
  - Persistent off-screen block state via `block_lookup`.
  - Binned SAH BVH with leaf size 4 (collapsed top-down into 64B `fp16` BVH4 in WebGPU mode), split hot geometry / cold attributes, back-facing shadow ray skip, and light attenuation cutoff (`< 0.01`).

## Mobile GPU / Shader Gotchas (Do Not Regress)

1. **Always declare `precision highp sampler2D;` in `FS_SRC`**:
   - In GLSL ES 3.00, `precision highp float;` and `precision highp int;` do **not** apply to `sampler2D` — samplers default to `lowp`.
   - Desktop drivers ignore this, but mobile GPUs (Adreno / Mali / Apple) truncate `texelFetch()` results from `RGBA32F` textures (`u_bvh`, `u_tri_geom`, `u_tri_attr`, `u_materials`) to `fp16`/`lowp`.
   - In `fp16`, integers lose unit precision above `2048` (odd numbers cannot be represented). Since the scene has ~2,200–3,000 triangles and rebuilds the BVH every frame, corrupted `left_first` indices and quantized vertices cause triangles to randomly vanish and flash on mobile.
2. **Keep ray self-intersection nudges at `1e-3` (not `1e-5`)**:
   - World coordinates reach ~50–100, where 1 ULP of `float32` is ~`6e-6`–`1.2e-5`. Smaller nudges cause FMA-dependent shadow/transparency flicker on mobile GPUs.
3. **Avoid exact `== FLT_MAX` (`3.402823466e+38`) checks and extreme reciprocals**:
   - Use `MISS_T = 1e30` with `< MISS_T_THRESH` / `>= MISS_T_THRESH` (`1e29`) instead of exact equality with `FLT_MAX`, and clamp `SafeInvDir` at `1e-8` / `1e8` (not `1e-12` / `1e12`) for mobile shader compiler safety.
4. **Do not collapse BVH traversal `if/else` branches into ternaries or split child node loads**:
   - Tested on Intel Iris Xe (native GLSL): collapsing `BVHIntersect`/`HitTest` `if/else` to ternary increased frame time (`50 ms → 60 ms` from register pressure), and interleaving `AABBIntersect(left_node)` before fetching `right_node` regressed further (`60 ms → 100 ms`).

## Mobile Touch & Embedding UX Gotchas

- **No tap highlight or text selection**: Keep `-webkit-tap-highlight-color: transparent`, `user-select: none`, `-webkit-user-select: none`, and `-webkit-touch-callout: none` on `#csrt-root *`, `#csrt-stage`, `#csrt-canvas`, `#csrt-touch`, and `.csrt-tbtn`.
- **No Android long-press vibration on touch buttons**: Touch buttons (`.csrt-tbtn`) must bind `touchstart` and `touchmove` with `{ passive: false }` and call `e.preventDefault()`, plus suppress `contextmenu`.
- **Preserve page scrolling when not fullscreen**: `#csrt-stage` and `#csrt-canvas` must keep `touch-action: pan-y` inline so mobile users can scroll past the embedded game (e.g., on Blogspot), switching to `touch-action: none` only inside `:fullscreen` / `:-webkit-full-screen`. Touch buttons themselves keep `touch-action: none`.

## Quick Verification

Verify JS syntax in `web/index.html` with Node.js after edits:

```bash
node -e '
const fs = require("fs");
const html = fs.readFileSync("web/index.html", "utf8");
const m = html.match(/<script>([\s\S]*?)<\/script>/);
new Function(m[1]);
console.log("JS syntax OK");
'
```
