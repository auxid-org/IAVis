<div align="center">
  <img src="logo.png" alt="IAVis Logo" width="190" style="border-radius: 1.15rem;"/>
  <br/>

  <img src="https://img.shields.io/badge/license-Apache_2.0-darkblue.svg" alt="License"/>
  <img src="https://img.shields.io/badge/standard-C%2B%2B20-darkred.svg" alt="C++ Standard"/>
  <img src="https://img.shields.io/badge/compiler-Clang | Emscripten-darkgreen.svg" alt="Compiler"/>
  <img src="https://img.shields.io/badge/platforms-Linux | Windows | macOS | WASM-darkslateblue.svg" alt="Platforms"/>

  <p style="padding-top: 0.2rem;">
    <b>IAVis: IA Real-Time Visualization Library</b>
  </p>
</div>

IAVis is a modular C++20 library for real-time **3D** and **high-scale 2D** visualization built on [Auxid](https://github.com/auxid-org/libauxid) and [IAGHI](https://github.com/auxid-org/iaghi). It supports **Vulkan 1.3** on desktop (Linux / Windows) and **WebGPU** in the browser (via Emscripten), plus a zero-GPU CPU core library for spatial indexing and SDF text batching.

## Use of AI in IAVis

IAVis is built on [Auxid](https://github.com/auxid-org/libauxid), IASoft's effort to build a platform that lets AI agents write safer and more stable code. **Human engineers make the design and architectural decisions and direct the agents that write the actual code.** As our [AI-Human Map](AI-Human-Map.md) shows, **most of IAVis was written this way: by agents, led by IASoft engineers.**

We're watching with curiosity how AI is shaping our industry. It's already a core part of software engineering, and we seem to be heading towards a future where agents write most production code.

## Status

IAVis has no stable API yet, so pin a commit. On macOS, only the core library is built and tested. Wayland surfaces aren't supported yet.

## Quick start

### 3D with Vulkan

You need CMake 3.28 or newer, Clang 21 or newer, the Vulkan headers, and a GPU with Vulkan 1.3.

```cmake
cmake_minimum_required(VERSION 3.28)
project(my_app CXX)

include(FetchContent)

FetchContent_Declare(
  IAVis
  GIT_REPOSITORY https://github.com/auxid-org/iavis.git
  GIT_TAG        main  # pin a commit
)
FetchContent_Declare(
  SDL
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG        release-3.4.20
)
FetchContent_MakeAvailable(IAVis SDL)

auxid_setup_project()

add_executable(my_app main.cpp)
set_target_properties(my_app PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(my_app PRIVATE IAVis::IAVis iamath SDL3::SDL3)
```

`main.cpp`, a rotating cube in an SDL3 window:

```cpp
#include <auxid/macros.hpp>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <utility>

import auxid;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

auto run(SDL_Window *window) -> Result<void>
{
  const iavis::ContextCreateInfo info{
      .debug_mode = false,
      .surface_width = 800,
      .surface_height = 600,
      .surface_creation_callback = [](void *instance, void *user_data) -> void * {
        VkSurfaceKHR surface{};
        SDL_Vulkan_CreateSurface(static_cast<SDL_Window *>(user_data), static_cast<VkInstance>(instance), nullptr,
                                 &surface);
        return surface;
      },
      .surface_creation_callback_user_data = window,
  };

  AU_TRY_VAR(context, iavis::create_context(info));
  AU_TRY_VAR(scene, iavis::create_scene(context));

  iavis::set_background_color(context, {0.1f, 0.2f, 0.3f});
  iavis::set_projection_matrix(context, perspective(Angle::from_degrees(45.0f), 800.0f / 600.0f, 0.1f, 100.0f,
                                                      DepthRange::ZeroToOne).value_or(mat4{}));
  iavis::set_view_matrix(context, look_at(vec3(0, 0, 3), vec3(0, 0, 0), vec3(0, 1, 0)).value_or(mat4{}));
  iavis::set_light_count(context, 0);

  const auto cube = iavis::get_cube_geometry(scene);
  AU_TRY_VAR(entity, iavis::add_entity(scene, cube, iavis::get_default_material(scene)));

  for (bool running = true; running;)
  {
    SDL_Event event;
    while (SDL_PollEvent(&event))
      if (event.type == SDL_EVENT_QUIT)
        running = false;

    const f32 seconds = static_cast<f32>(SDL_GetTicks()) / 1000.0f;
    const auto turn = rotation_around(vec3(0.5f, 1.0f, 0.0f), Angle::from_radians(seconds));
    iavis::set_entity_transform(scene, entity, to_mat4(turn.value_or(quat{})));
    iavis::render_scene(scene);
  }
  return {};
}

auto main(int, char **) -> int
{
  auxid::MainThreadGuard guard;

  SDL_Init(SDL_INIT_VIDEO);
  SDL_Window *window = SDL_CreateWindow("IAVis", 800, 600, SDL_WINDOW_VULKAN);

  auto result = run(window);
  if (result.is_err())
    auxid::get_thread_logger().error("{}", result.unwrap_err().describe());

  SDL_DestroyWindow(window);
  SDL_Quit();
  return result.is_err() ? 1 : 0;
}
```

SDL3 isn't required. The callback only has to return a `VkSurfaceKHR`, so GLFW and others work too. Without a callback, IAVis renders off-screen and `copy_backbuffer_to_cpu` reads the image back. In the browser (WebGPU), return a `WGPUSurface` from the callback and call `iavis::create_context_async(info, callback)` instead of `create_context`, because device creation is asynchronous.

### 2D canvas, with Vulkan or WebGPU

On Emscripten, `IAVis_BUILD_3D` defaults to `OFF` when IAVis is a subproject. For a 2D-only desktop tool, disable the 3D target so `iamath` and `SDL` are not fetched:

```cmake
set(IAVis_BUILD_3D OFF CACHE BOOL "" FORCE)
set(IAVis_BUILD_CANVAS2D ON CACHE BOOL "" FORCE)
set(IAVis_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(IAVis_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(IAVis)

target_link_libraries(my_2d_app PRIVATE IAVis::Canvas2D)
```

```cpp
import auxid;
import iamath;
import iavis.canvas2d;

// 1. Initialize asynchronously (WebGPU) or synchronously (Vulkan)
iavis::Canvas2D canvas;
canvas.init_async({
    .app_name = "My2DCanvas",
    .framebuffer_width = 1280,
    .framebuffer_height = 720,
    .surface_callback = my_surface_cb,
    .surface_user_data = my_user_data,
});

// 2. Render retained cards, markers, cubic Beziers, generic SDF primitives,
//    instanced SDF text glyphs, and immediate overlays each frame:
iavis::Canvas2DSceneData scene{
    .cards = my_cards,
    .markers = my_markers,
    .beziers = my_beziers,
    .primitives = my_primitives,
    .generation = scene_gen,
};

iavis::Canvas2DFrameParams frame{};
frame.camera = camera;
frame.lod = camera.compute_lod();
frame.glyphs = visible_glyphs;
frame.clusters = visible_clusters;
frame.overlay_primitives = overlay_shapes;

canvas.render_frame(scene, dirty_patches, frame);
```

If you already fetch `libauxid` or `IAGHI` in a parent project, IAVis automatically detects and reuses those targets.

IAVis and everything linked into it use Auxid's compile flags: no exceptions and no RTTI. They must also share one C++ standard. The default is C++20, so set `CMAKE_CXX_STANDARD` before `FetchContent_MakeAvailable` if you want a newer one. `auxid_setup_project()` turns CMake's module scanning off, which is why the target turns it back on.

## What's in it

### Targets and modules

IAVis is split into three CMake targets so you only pull the dependencies your platform and application need:

| CMake Target (Alias) | C++20 Modules | Dependencies | Platforms | What it provides |
| --- | --- | --- | --- | --- |
| `IAVisCore` (`IAVis::Core`) | `iavis.spatial`, `iavis.text` | `libauxid` | Linux, Windows, macOS, WASM | Precision `f64` `Camera2D`, `Aabb2D`, cubic Bézier geometry, Morton-ordered `FlatBvh` (`O(N)` radix build, `O(log N)` refit & frustum/hit-test queries, LOD 2 cluster emission), embedded `R8` SDF font atlas, `measure_text`, `emit_text` |
| `IAVisCanvas2D` (`IAVis::Canvas2D`) | `iavis.canvas2d` | `IAVisCore`, `IAGHI` | Linux/Windows (Vulkan GLSL 450), WebAssembly (WebGPU WGSL) | GPU-driven million-element 2D canvas with compute frustum culling, 16 KB incremental buffer patching, `D32Sfloat` Z-ordering, generic SDF `Primitive2D` shapes, optimized `Card2D` / `Marker2D` / `Bezier2D` / `Cluster2D` / `GlyphQuad` / `OverlayWire2D` pipelines, `CardShape2D` card outlines, and a multi-scale dot grid |
| `IAVis` (`IAVis::IAVis`) | `iavis`, `iavis.definitions` | `IAVisCore`, `IAVisCanvas2D`, `IAGHI`, `iamath` | Linux, Windows (Vulkan 1.3), WebAssembly (WebGPU WGSL) | Real-time 3D scene renderer with meshes, textures, Blinn-Phong lighting, shadow mapping, instancing, and off-screen readback |

### 3D Renderer (`import iavis;`)
- **Backends and async setup.** Runs on Vulkan 1.3 (GLSL 450) and WebGPU on Emscripten (WGSL). Use `iavis::create_context_async(info, callback)` in the browser, where WebGPU device creation is asynchronous.
- **WebGPU limits.** Core WebGPU has no bindless texture arrays or combined image samplers. Each diffuse texture uses its own bind group (draws batch by geometry, then texture), and the shadow map is read as a depth texture with `textureLoad` (requiring IAGHI with `BindingLayoutEntry::depth_texture`).
- **Geometry.** Built-in quad, cube, sphere and cylinder, or your own vertices and indices.
- **Materials and textures.** A diffuse texture with a tint. Textures load from files or raw pixels, with mipmaps.
- **Lights.** Up to four lights with Blinn-Phong shading, and optional shadow mapping for the first one.
- **Instancing.** Entities are drawn instanced, up to 100,000 per frame unless you raise `max_instances`.

### 2D Spatial, Text & Canvas (`import iavis.spatial;`, `import iavis.text;`, `import iavis.canvas2d;`)
- **Spatial indexing & camera.** Precision `f64` `Camera2D` with cursor-anchored zoom, `Aabb2D`, cubic Bézier bounds/distance helpers, and a Morton-ordered `FlatBvh` (`O(N)` radix build, `O(log N)` incremental refit, tombstone filtering, frustum queries, and bounded LOD 2 cluster aggregation).
- **SDF text.** Embedded 512×192 `R8` SDF ASCII font atlas (plus `tools/gen_sdf_atlas.cpp`), `measure_text`, and `emit_text` with `Left` / `Right` / `Center` alignment and hardware Z-order `owner_id`.
- **GPU-driven 2D canvas.** Dual WGSL (WebGPU) and GLSL 450 (Vulkan) pipelines supporting 1M+ elements via GPU compute frustum culling, `drawIndirect`, 16 KB partial buffer patching, `D32Sfloat` Z-ordering (including depth-ordered Bézier wires, drawn as a double rail with `BEZIER_FLAG_RAIL`), generic layered SDF `Primitive2D` shapes (`RoundedRect`, `Circle`, `Ring`, `ChevronRight`, `ChevronLeft`, `Line`), optimized `Card2D` (nine `CardShape2D` outlines: Panel, Soft, Chamfer, Tag, Subroutine, RoundLeft, RoundRight, Folder, Note) / `Marker2D` / `Bezier2D` / `Cluster2D` / `GlyphQuad` / `OverlayWire2D` passes, and a multi-scale dot grid.

The API is declared in [iavis.cppm](src/modules/iavis.cppm), [iavis-definitions.cppm](src/modules/iavis-definitions.cppm), [iavis-spatial.cppm](src/modules/iavis-spatial.cppm), [iavis-text.cppm](src/modules/iavis-text.cppm), and [iavis-canvas2d.cppm](src/modules/iavis-canvas2d.cppm). `vis` is an alias for the `iavis` namespace. The API reference is at [docs.iasoft.dev/iavis](https://docs.iasoft.dev/iavis).

## Examples

| Example | Shows |
| --- | --- |
| [unlit-cube](examples/unlit-cube/cpp/main.cpp) | A textured cube without lighting |
| [lights](examples/lights/cpp/main.cpp) | Moving lights |
| [shadows](examples/shadows/cpp/main.cpp) | Shadow mapping |
| [off-screen](examples/off-screen/cpp/main.cpp) | Rendering to an image file without a window |

Run them from the repository root, so they find their texture in `examples/res`.

The WebGPU samples build with the `IAVis-wasm32-emscripten` preset:

| Example | Shows |
| --- | --- |
| [webgpu-canvas2d](examples/webgpu-canvas2d/cpp/main.cpp) | 3,000 cards with ports and connectors on `Canvas2D` and `Scene2D`. SDF labels (cached with `TextRunCache`) at LOD 0, GPU culling at LOD 1, BVH clusters at LOD 2. Hit-testing, Shift+click multi-select, dragging through dirty patches, double-click to add a card, Delete to hide the selection. The page uses [@iavis/canvas](web/iavis-canvas/README.md) |
| [webgpu-cube](examples/webgpu-cube/cpp/main.cpp) | Rotating checker cube over a floor, one light with shadow mapping (`S` toggles shadows) |

A threaded WASM build (the default) needs a cross-origin isolated page, so serve the output with [serve.py](examples/serve.py), which adds the COOP/COEP headers:

```bash
python3 examples/serve.py out/build/IAVis-wasm32-emscripten/bin/Release
```

Then open `http://localhost:8000/iavis-webgpu-canvas2d.html` or `http://localhost:8000/iavis-webgpu-cube.html` in a browser with WebGPU.

## Building and testing

### CMake options

| Option | Default (Desktop) | Default (Emscripten) | Description |
| --- | --- | --- | --- |
| `IAVis_BUILD_CORE` | `ON` | `ON` | Build `IAVisCore` (`iavis.spatial`, `iavis.text`) |
| `IAVis_BUILD_CANVAS2D` | `ON` | `ON` | Build `IAVisCanvas2D` (`iavis.canvas2d`) |
| `IAVis_BUILD_3D` | `ON` | `ON` (standalone), `OFF` (subproject) | Build 3D `IAVis` target (Vulkan / WebGPU) |
| `IAVis_BUILD_TESTS` | `ON` (top-level) | `OFF` | Build `IAVisTestSuite` (`iavis.spatial` & `iavis.text` tests) |
| `IAVis_BUILD_EXAMPLES` | `ON` (top-level) | `ON` (top-level) | Build the examples: 3D SDL3 ones on desktop, WebGPU ones on Emscripten |

### Desktop (Linux / Windows)

```bash
git clone --recursive https://github.com/auxid-org/iavis.git
cd iavis
cmake --preset IAVis-x64-linux
cmake --build --preset IAVis-x64-linux --config Release
ctest --preset IAVis-x64-linux
```

### macOS ARM64 (`IAVisCore` and unit tests)

```bash
cmake --preset IAVis-arm64-darwin
cmake --build --preset IAVis-arm64-darwin --config Release
ctest --preset IAVis-arm64-darwin
```

### WebAssembly / WebGPU (Emscripten)

```bash
emcmake cmake --preset IAVis-wasm32-emscripten
cmake --build --preset IAVis-wasm32-emscripten --config Release
```

The 3D examples use SDL3, which needs the [usual X11 and Wayland packages](https://wiki.libsdl.org/SDL3/README-linux#build-dependencies) on Linux. Wayland surfaces aren't supported yet, so on a Wayland desktop run them through XWayland with `SDL_VIDEODRIVER=x11`.

[CI](.github/workflows/ci.yaml) runs on every push and pull request to `main`. It builds all targets, tests, and examples with Clang 21 and 23 on Linux x64, the newest Clang on Windows x64, and Emscripten WebAssembly. On Linux it also draws small scenes with a Vulkan driver that runs on the CPU, and checks the pictures. [CMakePresets.json](CMakePresets.json) has presets for additional targets including macOS ARM64 and Emscripten WebAssembly.

After changing code, commit it and run `python3 tools/authorship_map.py` to update the [AI-Human Map](AI-Human-Map.md). CI checks that it is up to date.

## Dependencies

IAVis downloads IAGHI and [iamath](https://github.com/auxid-org/iamath) (for 3D) at configure time, plus [SDL](https://github.com/libsdl-org/SDL) for the 3D examples. Each has its own license. The rock texture in `examples/res` is [Rock063](https://ambientcg.com/view?id=Rock063) from ambientCG.

The embedded SDF font atlas (`src/hpp/iavis_font_atlas.hpp`) is generated from [Source Sans Pro](https://github.com/adobe-fonts/source-sans) Regular by Adobe, under the SIL Open Font License 1.1. The licence is in [src/hpp/iavis_font_atlas.LICENSE.txt](src/hpp/iavis_font_atlas.LICENSE.txt). To regenerate the atlas, run `tools/gen_sdf_atlas.cpp` (macOS) on a font file whose licence allows redistribution; never on a font that ships with the operating system.

## License

Copyright © 2026 IASoft (PVT) LTD. Licensed under the [Apache License, Version 2.0](LICENSE).
