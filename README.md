<div align="center">
  <img src="logo.png" alt="IAVis Logo" width="190" style="border-radius: 1.15rem;"/>
  <br/>

  <img src="https://img.shields.io/badge/license-Apache_2.0-darkblue.svg" alt="License"/>
  <img src="https://img.shields.io/badge/standard-C%2B%2B20-darkred.svg" alt="C++ Standard"/>
  <img src="https://img.shields.io/badge/compiler-MSVC | Clang-darkgreen.svg" alt="Compiler"/>
  <img src="https://img.shields.io/badge/platforms-Linux | Windows | macOS | WASM-darkslateblue.svg" alt="Platforms"/>

  <p style="padding-top: 0.2rem;">
    <b>IAVis: IA Real-Time Visualization Library</b>
  </p>
</div>

IAVis is a C++20 library for real-time 3D visualization in scientific applications. You add meshes, materials and lights to a scene, and it draws them through [IAGHI](https://github.com/IASoft-PVT-LTD/IAGHI). Everything comes from `import iavis;`.

## Quick start

You need CMake 3.28 or newer, Clang or MSVC, the Vulkan headers, and a GPU with Vulkan 1.3.

```cmake
cmake_minimum_required(VERSION 3.28)
project(my_app CXX)

include(FetchContent)

FetchContent_Declare(
  IAVis
  GIT_REPOSITORY https://github.com/IASoft-PVT-LTD/IAVis.git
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
target_link_libraries(my_app PRIVATE IAVis glm::glm SDL3::SDL3)
```

`main.cpp`, a rotating cube in an SDL3 window:

```cpp
#include <auxid/macros.hpp>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <utility>

import auxid;
import iavis;

using namespace au;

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
  iavis::set_projection_matrix(context, glm::perspective(glm::radians(45.0f), 800.0f / 600.0f, 0.1f, 100.0f));
  iavis::set_view_matrix(context, glm::lookAt(glm::vec3(0, 0, 3), glm::vec3(0, 0, 0), glm::vec3(0, 1, 0)));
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
    iavis::set_entity_transform(scene, entity, glm::rotate(glm::mat4(1.0f), seconds, glm::vec3(0.5f, 1.0f, 0.0f)));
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

SDL3 isn't required. The callback only has to return a `VkSurfaceKHR`, so GLFW and others work too. Without a callback, IAVis renders off-screen and `copy_backbuffer_to_cpu` reads the image back.

IAVis and everything linked into it use Auxid's compile flags: no exceptions and no RTTI. They must also share one C++ standard. The default is C++20, so set `CMAKE_CXX_STANDARD` before `FetchContent_MakeAvailable` if you want a newer one. `auxid_setup_project()` turns CMake's module scanning off, which is why the target turns it back on.

## What's in it

- **Geometry.** Built-in quad, cube, sphere and cylinder, or your own vertices and indices.
- **Materials and textures.** A diffuse texture with a tint. Textures load from files or raw pixels, with mipmaps.
- **Lights.** Up to four lights with Blinn-Phong shading, and optional shadow mapping for the first one.
- **Instancing.** Entities are drawn instanced, up to 100,000 per frame unless you raise `max_instances`.

The API is declared in [iavis.cppm](src/modules/iavis.cppm) and [iavis-definitions.cppm](src/modules/iavis-definitions.cppm). `vis` is an alias for the `iavis` namespace. The API reference is at [docs.iasoft.dev/iavis](https://docs.iasoft.dev/iavis).

## Examples

| Example | Shows |
| --- | --- |
| [unlit-cube](examples/unlit-cube/cpp/main.cpp) | A textured cube without lighting |
| [lights](examples/lights/cpp/main.cpp) | Moving lights |
| [shadows](examples/shadows/cpp/main.cpp) | Shadow mapping |
| [off-screen](examples/off-screen/cpp/main.cpp) | Rendering to an image file without a window |

Run them from the repository root, so they find their texture in `examples/res`.

## Building

```bash
git clone --recursive https://github.com/IASoft-PVT-LTD/IAVis.git
cd IAVis
cmake --preset IAVis-x64-linux
cmake --build --preset IAVis-x64-linux --config Release
```

The examples use SDL3, which needs the [usual X11 and Wayland packages](https://wiki.libsdl.org/SDL3/README-linux#build-dependencies) on Linux. Wayland surfaces aren't supported yet, so on a Wayland desktop run them through XWayland with `SDL_VIDEODRIVER=x11`.

[CI](.github/workflows/ci.yaml) runs on every push and pull request to `main`. It builds the library and the examples with Clang on Linux x64 and MSVC on Windows x64, both at C++20 and C++23. It has no GPU, so it doesn't run them. [CMakePresets.json](CMakePresets.json) has presets for more targets that CI doesn't cover.

## Who wrote what

[AI-Human-Map.md](AI-Human-Map.md) records which parts of IAVis were written by people and which by AI, with the model named for each part. Run `python3 tools/authorship_map.py` when you change the code. CI checks it.

## License

Copyright © 2026 IASoft (PVT) LTD. Licensed under the [Apache License, Version 2.0](LICENSE).

IAVis downloads IAGHI and [GLM](https://github.com/g-truc/glm) at configure time, plus [SDL](https://github.com/libsdl-org/SDL) for the examples. Each has its own license. The rock texture in `examples/res` is [Rock063](https://ambientcg.com/view?id=Rock063) from ambientCG.
