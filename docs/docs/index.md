# IAVis

**IAVis** is a Vulkan-based real-time visualization library for scientific applications.

## Core features

- **Vulkan-based rendering** — high-performance real-time backend
- **Simple C++ API** — contexts, scenes, entities, materials, textures
- **Instanced rendering** — many identical objects with low CPU overhead
- **Built-in primitives** — quad, cube, sphere, cylinder
- **Materials and textures** — custom assets plus built-in defaults
- **Lighting and shadows** — Blinn-Phong point lights and shadow mapping
- **Windowing-agnostic** — SDL3, GLFW, or any library via surface creation callbacks

## Requirements

- Clang 21 or newer
- CMake 3.28+
- Vulkan-capable GPU and drivers
- **Documentation builds:** Python 3, [Doxygen](https://www.doxygen.nl/) 1.9.8+ (1.11+ recommended for C++ modules)

## Quick start (CMake)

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
target_link_libraries(my_app PRIVATE IAVis iamath SDL3::SDL3)
```

Minimal SDL3 example:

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

## Examples

| Example | Description |
|---------|-------------|
| `examples/unlit-cube/` | Simple unlit rotating cube |
| `examples/lights/` | Blinn-Phong dynamic point lights |
| `examples/shadows/` | Shadow mapping |
| `examples/off-screen/` | Off-screen render and image export |

## API reference

Generated from Doxygen comments in the source:

- [API overview](iavis/links.md)
- [Module `iavis`](iavis/iavis_8cppm.md)
- [Module `iavis.definitions`](iavis/iavis-definitions_8cppm.md)
- [Namespace `iavis`](iavis/namespaceiavis.md)
- [Namespace functions](iavis/namespace_member_functions.md)
- [Classes and structs](iavis/classes.md)

## License

Copyright © 2026 IASoft (PVT) LTD. Licensed under the [Apache License, Version 2.0](https://www.apache.org/licenses/LICENSE-2.0).
