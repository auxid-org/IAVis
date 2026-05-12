// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft PVT LTD (contact@iasoft.dev)
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <auxid/containers/vec.hpp>
#include <iavis/iavis.hpp>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace iavis
{
  auto main() -> Result<void>
  {
    auto &logger = auxid::get_thread_logger();

    iavis::ContextCreateInfo init_info{
        .debug_mode = true,
        .surface_width = 800,
        .surface_height = 600,
        .surface_creation_callback = [](void *instance_handle, void *user_data) -> void * {
          VkSurfaceKHR surface;
          const auto window = static_cast<SDL_Window *>(user_data);
          SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance_handle), nullptr, &surface);
          return surface;
        },
        .surface_creation_callback_user_data = nullptr,
    };

    SDL_Window *window{};

    if (!SDL_Init(SDL_INIT_VIDEO))
      return fail("failed to initialize SDL '%s'", SDL_GetError());

    window = SDL_CreateWindow("IAVis Shadows Example", init_info.surface_width, init_info.surface_height,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    if (!window)
      return fail("failed to create SDL window '%s'", SDL_GetError());

    init_info.surface_creation_callback_user_data = window;

    AU_TRY_VAR(instance, iavis::create_context(init_info));
    AU_TRY_VAR(scene, iavis::create_scene(instance));

    iavis::set_background_color(instance, {0.1f, 0.1f, 0.1f});

    SDL_ShowWindow(window);

    AU_TRY_VAR(texture, iavis::create_texture_from_file(scene, "examples/res/Rock063_1K-JPG_Color.jpg"));
    AU_TRY_VAR(material, iavis::create_material(scene, texture, {1.0f, 1.0f, 1.0f}));

    iavis::set_projection_matrix(instance, glm::perspective(glm::radians(45.0f), 800.0f / 600.0f, 0.1f, 100.0f));
    iavis::set_view_matrix(
        instance, glm::lookAt(glm::vec3(0.0f, 4.0f, 8.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));

    // Floor plane
    const auto cube_geom = iavis::get_cube_geometry(scene);
    AU_TRY_VAR(floor_entity, iavis::add_entity(scene, cube_geom, material));
    iavis::set_entity_transform(scene, floor_entity,
                                glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f)) *
                                    glm::scale(glm::mat4(1.0f), glm::vec3(10.0f, 0.2f, 10.0f)));

    // Floating cube
    AU_TRY_VAR(cube_entity, iavis::add_entity(scene, cube_geom, material));

    // We will use 1 dynamic light for shadows
    iavis::set_light_count(instance, 1);
    iavis::set_shadow_mapping_enabled(instance, true);

    logger.info("successfully initialized the engine for shadows example");

    bool running = true;
    f32 delta_time = 0.0f;
    f32 last_frame = 0.0f;
    while (running)
    {
      SDL_Event event;
      while (SDL_PollEvent(&event))
      {
        if ((event.type == SDL_EVENT_QUIT) ||
            ((event.type == SDL_EVENT_KEY_DOWN) && (event.key.scancode == SDL_SCANCODE_ESCAPE)))
          running = false;
      }

      const auto current_frame = static_cast<f32>(SDL_GetTicks()) / 1000.0f;
      delta_time = current_frame - last_frame;
      last_frame = current_frame;

      // Update Light 0 (White rotating, casting shadows)
      glm::vec3 light_pos = glm::vec3(sin(current_frame * 1.0f) * 5.0f, 4.0f, cos(current_frame * 1.0f) * 5.0f);
      iavis::set_light(instance, 0, light_pos, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.1f), glm::vec3(1.0f), glm::vec3(1.0f));

      // Rotate the floating cube
      iavis::set_entity_transform(
          scene, cube_entity,
          glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)) *
              glm::rotate(glm::mat4(1.0f), current_frame * glm::radians(45.0f), glm::vec3(0.5f, 1.0f, 0.2f)));

      iavis::render_scene(scene);
    }

    logger.info("cleanly exited the engine");

    SDL_DestroyWindow(window);
    SDL_Quit();

    return {};
  }
} // namespace iavis

int main(int argc, char *argv[])
{
  au::auxid::MainThreadGuard _thread_guard;

  if (const auto res = iavis::main(); !res)
  {
    au::auxid::get_thread_logger().error("%s", res.error().c_str());
    return -1;
  }

  return 0;
}