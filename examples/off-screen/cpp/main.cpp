// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>
#include <fstream>

import auxid;
import iamath;
import iavis;

namespace iavis
{
  using namespace au;
  using namespace iamath;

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

    iavis::set_projection_matrix(
        instance,
        perspective(Angle::from_degrees(45.0f), 800.0f / 600.0f, 0.1f, 100.0f, DepthRange::ZeroToOne).value_or(mat4{}));
    iavis::set_view_matrix(
        instance, look_at(vec3(2.0f, 2.0f, 3.0f), vec3(0.0f, 0.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{}));

    const auto cube = iavis::get_cube_geometry(scene);
    AU_TRY_VAR(entity, iavis::add_entity(scene, cube, material));

    iavis::set_light_count(instance, 1);
    iavis::set_light(instance, 0, vec3(2.0f, 3.0f, 2.0f), vec3(0.0f, 0.0f, 0.0f), filled(0.1f), filled(1.0f),
                     filled(1.0f));

    logger.info("successfully initialized the engine for offscreen rendering");

    iavis::set_entity_transform(
        scene, entity, to_mat4(rotation_around(vec3(0.5f, 1.0f, 0.0f), Angle::from_degrees(45.0f)).value_or(quat{})));

    iavis::render_scene(scene);

    u32 width = 800, height = 600;
    Vec<u8> pixels;
    pixels.resize(width * height * 4);
    AU_TRY_DISCARD(iavis::copy_backbuffer_to_cpu(instance, pixels));

    std::ofstream ppm("offscreen_output.ppm", std::ios::binary);
    ppm << "P6\n" << width << " " << height << "\n255\n";

    for (u32 y = 0; y < height; ++y)
    {
      for (u32 x = 0; x < width; ++x)
      {
        u32 idx = (y * width + x) * 4;
        u8 r = pixels[idx + 0];
        u8 g = pixels[idx + 1];
        u8 b = pixels[idx + 2];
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
  AU_UNUSED(argc);
  AU_UNUSED(argv);

  au::auxid::MainThreadGuard _thread_guard;

  if (const auto res = iavis::main(); res.is_err())
  {
    au::auxid::get_thread_logger().error("{}", res.unwrap_err().describe());
    return -1;
  }

  return 0;
}
