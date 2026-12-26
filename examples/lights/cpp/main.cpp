// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// A sphere between a red light and a blue one, which go around it.

#include "../../common/window.hpp"

#include <auxid/macros.hpp>

#include <cmath>

import auxid;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

namespace
{
  auto set_projection(iavis::Context &context) -> void
  {
    const iavis::Size size = context.screen_size();
    const f32 aspect = static_cast<f32>(size.width) / static_cast<f32>(size.height);
    context.set_projection(
        perspective(Angle::from_degrees(45.0f), aspect, 0.1f, 100.0f, DepthRange::ZeroToOne).value_or(mat4{}));
  }

  auto run() -> Result<void>
  {
    Window window("IAVis: Lights");
    if (window.handle() == nullptr)
      return fail("no window: {}", Window::last_error());

    // SAFETY: the window was made before the context, so it is gone after it.
    AU_UNSAFE const iavis::SurfaceOptions surface{.create = Window::create_surface, .user_data = window.handle()};
    auto context = AU_TRY(iavis::Context::create({
        .app_name = "Lights",
        .has_validation = true,
        .width = Window::WIDTH,
        .height = Window::HEIGHT,
        .surface = surface,
    }));
    set_projection(context);
    context.set_view(look_at(vec3(0.0f, 1.0f, 3.0f), vec3(0.0f, 0.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{}));

    auto scene = AU_TRY(context.create_scene());
    const auto texture = AU_TRY(scene.load_texture("examples/res/Rock063_1K-JPG_Color.jpg"));
    const auto material = AU_TRY(scene.create_material({.texture = texture}));
    const auto sphere = AU_TRY(scene.create_entity(scene.sphere_geometry(), material));
    context.set_background_color({0.1f, 0.1f, 0.1f});

    while (window.handle_events())
    {
      if (int width = 0, height = 0; window.take_new_size(width, height))
      {
        AU_TRY_DISCARD(context.resize(static_cast<u32>(width), static_cast<u32>(height)));
        set_projection(context);
      }

      const f32 seconds = Window::seconds();
      const f32 red_angle = seconds * 1.5f;
      const f32 blue_angle = seconds * 2.0f;
      const iavis::Light lights[] = {
          {
              .position = vec3(std::sin(red_angle) * 2.0f, 1.0f, std::cos(red_angle) * 2.0f),
              .ambient = filled(0.05f),
              .diffuse = vec3(0.8f, 0.2f, 0.2f),
          },
          {
              .position = vec3(std::cos(blue_angle) * 2.5f, -1.0f, std::sin(blue_angle) * 2.5f),
              .ambient = filled(0.05f),
              .diffuse = vec3(0.2f, 0.2f, 0.8f),
          },
      };
      AU_TRY_DISCARD(context.set_lights(lights));

      const quat rotation =
          rotation_around(vec3(0.0f, 1.0f, 0.0f), Angle::from_degrees(seconds * 30.0f)).value_or(quat{});
      AU_TRY_DISCARD(scene.set_entity_transform(sphere, to_mat4(rotation)));
      AU_TRY_DISCARD(scene.draw());
    }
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
