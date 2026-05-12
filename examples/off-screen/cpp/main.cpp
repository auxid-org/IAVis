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
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>

namespace iavis
{
  auto main() -> Result<void>
  {
    auto &logger = auxid::get_thread_logger();

    iavis::ContextCreateInfo init_info{
        .debug_mode = true,
        .surface_width = 800,
        .surface_height = 600,
        .surface_creation_callback = nullptr,
        .surface_creation_callback_user_data = nullptr,
    };

    AU_TRY_VAR(instance, iavis::create_context(init_info));
    AU_TRY_VAR(scene, iavis::create_scene(instance));

    iavis::set_background_color(instance, {0.3f, 0.4f, 0.5f});

    AU_TRY_VAR(texture, iavis::create_texture_from_file(scene, "examples/res/Rock063_1K-JPG_Color.jpg"));
    AU_TRY_VAR(material, iavis::create_material(scene, texture, {1.0f, 1.0f, 1.0f}));

    iavis::set_projection_matrix(instance, glm::perspective(glm::radians(45.0f), 800.0f / 600.0f, 0.1f, 100.0f));
    iavis::set_view_matrix(
        instance, glm::lookAt(glm::vec3(2.0f, 2.0f, 3.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));

    const auto cube = iavis::get_cube_geometry(scene);
    AU_TRY_VAR(entity, iavis::add_entity(scene, cube, material));

    iavis::set_light_count(instance, 1);
    iavis::set_light(instance, 0, glm::vec3(2.0f, 3.0f, 2.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.1f),
                     glm::vec3(1.0f), glm::vec3(1.0f));

    logger.info("successfully initialized the engine for offscreen rendering");

    iavis::set_entity_transform(scene, entity,
                                glm::rotate(glm::mat4(1.0f), glm::radians(45.0f), glm::vec3(0.5f, 1.0f, 0.0f)));

    // Render a single frame
    iavis::render_scene(scene);

    u32 width = 800, height = 600;
    Vec<u8> pixels;
    pixels.resize(width * height * 4);
    AU_TRY_DISCARD(iavis::copy_backbuffer_to_cpu(instance, pixels));

    std::ofstream ppm("offscreen_output.ppm", std::ios::binary);
    ppm << "P6\n" << width << " " << height << "\n255\n";

    // Assuming BGRA format from Vulkan swapchain defaults
    for (u32 y = 0; y < height; ++y)
    {
      for (u32 x = 0; x < width; ++x)
      {
        u32 idx = (y * width + x) * 4;
        u8 b = pixels[idx + 0];
        u8 g = pixels[idx + 1];
        u8 r = pixels[idx + 2];
        ppm.write(reinterpret_cast<char *>(&r), 1);
        ppm.write(reinterpret_cast<char *>(&g), 1);
        ppm.write(reinterpret_cast<char *>(&b), 1);
      }
    }
    ppm.close();

    logger.info("Saved offscreen render to offscreen_output.ppm");

    logger.info("cleanly exited the engine");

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