// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Draws a cube without a window and writes the picture to offscreen_output.ppm.

#include <auxid/macros.hpp>

import auxid;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

namespace
{
  // PPM is a line of text, and then red, green and blue of each point.
  auto save_as_ppm(StringView path, iavis::Size size, Span<const u8> pixels) -> Result<void>
  {
    String text = String::format("P6\n{} {}\n255\n", size.width, size.height);
    for (usize i = 0; i + 3 < pixels.size(); i += 4)
    {
      text.push_back(static_cast<char>(pixels[i]));
      text.push_back(static_cast<char>(pixels[i + 1]));
      text.push_back(static_cast<char>(pixels[i + 2]));
    }
    return filesystem::write_file(path, text);
  }

  auto run() -> Result<void>
  {
    auto context =
        AU_TRY(iavis::Context::create({.app_name = "Off-screen", .has_validation = true, .width = 800, .height = 600}));
    context.set_background_color({0.3f, 0.4f, 0.5f});
    context.set_projection(
        perspective(Angle::from_degrees(45.0f), 800.0f / 600.0f, 0.1f, 100.0f, DepthRange::ZeroToOne).value_or(mat4{}));
    context.set_view(
        look_at(vec3(2.0f, 2.0f, 3.0f), vec3(0.0f, 0.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{}));
    const iavis::Light lights[] = {{.position = vec3(2.0f, 3.0f, 2.0f), .ambient = filled(0.1f)}};
    AU_TRY_DISCARD(context.set_lights(lights));

    auto scene = AU_TRY(context.create_scene());
    const auto texture = AU_TRY(scene.load_texture("examples/res/Rock063_1K-JPG_Color.jpg"));
    const auto material = AU_TRY(scene.create_material({.texture = texture}));
    const quat rotation = rotation_around(vec3(0.5f, 1.0f, 0.0f), Angle::from_degrees(45.0f)).value_or(quat{});
    AU_TRY_DISCARD(scene.create_entity(scene.cube_geometry(), material, to_mat4(rotation)));
    AU_TRY_DISCARD(scene.draw());

    const iavis::Size size = context.screen_size();
    Vec<u8> pixels;
    pixels.resize(static_cast<usize>(size.width) * size.height * 4);
    AU_TRY_DISCARD(context.read_screen_into(pixels));
    AU_TRY_DISCARD(save_as_ppm("offscreen_output.ppm", size, pixels));
    auxid::get_thread_logger().info("saved offscreen_output.ppm");
    return {};
  }
} // namespace

auto main() -> int
{
  const auxid::MainThreadGuard guard;
  if (const auto result = run(); result.is_err())
  {
    auxid::get_thread_logger().error("{}", result.unwrap_err().describe());
    return 1;
  }
  return 0;
}
