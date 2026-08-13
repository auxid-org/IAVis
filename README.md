<div align="center">
  <img src="logo.png" alt="IAVis Logo" width="190" style="border-radius: 1.15rem;"/>
  <br/>
  <br/>

  <img src="https://img.shields.io/badge/standard-C%2B%2B20-darkred.svg" alt="C++ Standard"/>
  <img src="https://img.shields.io/badge/compiler-MSVC | Clang | GCC-darkgreen.svg" alt="Compiler"/>

  <p style="padding-top: 0.2rem;">
    <b>IAVis: IA Real-Time Visualization Library</b>
  </p>
</div>

> [!WARNING]
> This repository is now archived. IASoft no longer publishes updates to this library publicly.
>
> If you're a current license holder, you should have received an email from IASoft detailing the changes and steps to access the latest source code via IASoft Partner Dashboard alongside a rationale for this decision.
> (NOTE: IASoft Partner Dashboard was previously called IASoft Client Dashboard).
>
> If you'd like to access the latest sources for IASoft libraries, you may contact IASoft for details on enrolling in the IASoft Partner Program.

> [!NOTE]
> IAVis has been migrated to a module-only API.
>
> If you're a current license holder, you should have received an email from IASoft detailing the changes, alongside a full migration guide, a repository link for header-only API security updates and a rationale for this decision.
>
> If you have (or previously held) a license to this library but didn't recieve the email, please raise a support ticket through IASoft Client Dashboard!

IAVis is a Vulkan-based real-time visualization library for scientific applications.

### Core features

- **Vulkan-Based Rendering:** High-performance real-time rendering backend.
- **Simple C++ API:** Intuitive interface for creating contexts, scenes, and entities.
- **Instanced Rendering:** Render thousands of identical objects with minimal CPU overhead.
- **Built-in Primitives:** Ready-to-use geometry including cubes, spheres, cylinders, and quads.
- **Material & Texture System:** Support for custom textures and materials.
- **Lighting & Shadows:** Support for dynamic point lights with Blinn-Phong shading and real-time shadow mapping.
- **Windowing-Agnostic:** Easily integrates with windowing libraries like SDL3 or GLFW via surface creation callbacks.

## Examples

The repository includes several examples demonstrating different features of the library:

- **`unlit-cube`**: A simple example showing how to render an unlit rotating cube.
- **`lights`**: Demonstrates the Blinn-Phong lighting system with dynamic point lights.
- **`shadows`**: Demonstrates the shadow mapping system with dynamic lights casting shadows on objects.
- **`off-screen`**: Shows how to render a scene off-screen and save the output to an image file.

You can find the source code for these examples in the `examples/` directory.

## Quick start (CMake)

You can easily integrate IAVis into your project using CMake's `FetchContent`:

```cmake
include(FetchContent)

FetchContent_Declare(
    iavis
    GIT_REPOSITORY https://github.com/I-A-S/IAVis.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(iavis)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE IAVis)
```

### Example

Here is a minimal example using SDL3 to create a window and render a rotating cube:

```cpp
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <glm/gtc/matrix_transform.hpp>

import iavis;

int main(int argc, char *argv[]) {
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window *window = SDL_CreateWindow("IAVis Example", 800, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    iavis::ContextCreateInfo init_info{
        .debug_mode = true,
        .surface_width = 800,
        .surface_height = 600,
        .surface_creation_callback = [](void *instance, void *user_data) -> void * {
            VkSurfaceKHR surface;
            SDL_Vulkan_CreateSurface(static_cast<SDL_Window *>(user_data), static_cast<VkInstance>(instance), nullptr, &surface);
            return surface;
        },
        .surface_creation_callback_user_data = window,
    };

    auto context = iavis::create_context(init_info).unwrap();
    auto scene = iavis::create_scene(context).unwrap();

    iavis::set_background_color(context, {0.1f, 0.2f, 0.3f});
    iavis::set_projection_matrix(context, glm::perspective(glm::radians(45.0f), 800.0f / 600.0f, 0.1f, 100.0f));
    iavis::set_view_matrix(context, glm::lookAt(glm::vec3(0.0f, 0.0f, 3.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));

    auto material = iavis::get_default_material(scene);
    auto cube = iavis::get_cube_geometry(scene);
    auto entity = iavis::add_entity(scene, cube, material).unwrap();

    SDL_ShowWindow(window);

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) running = false;
        }

        float time = static_cast<float>(SDL_GetTicks()) / 1000.0f;
        iavis::set_entity_transform(scene, entity, glm::rotate(glm::mat4(1.0f), time, glm::vec3(0.0f, 1.0f, 0.0f)));

        iavis::render_scene(scene);
    }

    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
```

## Documentation

Find the documentation at [https://docs.iasoft.dev/iavis](https://docs.iasoft.dev/iavis)

## License

Copyright © 2026 IASoft (PVT) LTD. Licensed under the [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0).
