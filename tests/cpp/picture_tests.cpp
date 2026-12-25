// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file picture_tests.cpp
 * @brief Draws small scenes without a window, and looks at single pixels of the pictures.
 *
 * Needs a Vulkan driver, for which one that runs on the CPU is enough. Skipped if there is none.
 */

#include <auxid/macros.hpp>

import auxid;
import auxid.test;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

namespace
{
  constexpr u32 WIDTH = 320;
  constexpr u32 HEIGHT = 240;
  constexpr int SKIPPED = 77; // SKIP_RETURN_CODE in CMakeLists.txt

  auto make_context() -> Result<iavis::Context>
  {
    return iavis::create_context({.debug_mode = false,
                                  .surface_width = WIDTH,
                                  .surface_height = HEIGHT,
                                  .surface_creation_callback = nullptr,
                                  .surface_creation_callback_user_data = nullptr});
  }

  auto camera(f32 near_plane) -> mat4
  {
    return perspective(Angle::from_degrees(45.0f), static_cast<f32>(WIDTH) / static_cast<f32>(HEIGHT), near_plane,
                       100.0f, DepthRange::ZeroToOne)
        .value_or(mat4{});
  }

  struct Picture
  {
    Vec<u8> pixels;

    /// How much red is in the picture at a point of the world, or -1 if the camera does not see the point. Both colors
    /// of the default texture have all the red.
    [[nodiscard]] auto red_at(const mat4 &projection, const mat4 &view, const vec3 &point) const -> i32
    {
      const Option<vec3> on_screen = project_point(projection * view, point);
      if (on_screen.is_none())
      {
        return -1;
      }
      const f32 x = (on_screen->x + 1.0f) / 2.0f * static_cast<f32>(WIDTH);
      const f32 y = (1.0f - on_screen->y) / 2.0f * static_cast<f32>(HEIGHT);
      if (!(x >= 0.0f && x < static_cast<f32>(WIDTH) && y >= 0.0f && y < static_cast<f32>(HEIGHT)))
      {
        return -1;
      }
      const usize at = (static_cast<usize>(y) * WIDTH + static_cast<usize>(x)) * 4;
      return pixels[at];
    }
  };

  auto draw(iavis::Context &context, iavis::Scene &scene) -> Result<Picture>
  {
    iavis::render_scene(scene);
    Picture picture;
    picture.pixels.resize(static_cast<usize>(WIDTH) * HEIGHT * 4);
    AU_TRY(iavis::copy_backbuffer_to_cpu(context, picture.pixels));
    return picture;
  }

  /// A flat box just behind the near plane. With the depth range of OpenGL, everything up to twice the near plane is
  /// cut off.
  auto draw_close_box() -> Result<i32>
  {
    AU_TRY_VAR(context, make_context());
    AU_TRY_VAR(scene, iavis::create_scene(context));
    const mat4 projection = camera(1.0f);
    const mat4 view = look_at(vec3(0.0f, 0.0f, 1.5f), vec3(), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{});
    iavis::set_background_color(context, {0.0f, 0.0f, 0.0f});
    iavis::set_projection_matrix(context, projection);
    iavis::set_view_matrix(context, view);
    iavis::set_light_count(context, 0);

    const auto cube = iavis::get_cube_geometry(scene);
    AU_TRY_VAR(box, iavis::add_entity(scene, cube, iavis::get_default_material(scene)));
    iavis::set_entity_transform(scene, box, scaling(vec3(1.0f, 1.0f, 0.1f)));

    AU_TRY_VAR(picture, draw(context, scene));
    return picture.red_at(projection, view, vec3());
  }

  struct Shadow
  {
    i32 under_the_box;
    i32 next_to_it;
  };

  /// A box over a floor, with the light above it.
  auto draw_shadow(const vec3 &light) -> Result<Shadow>
  {
    AU_TRY_VAR(context, make_context());
    AU_TRY_VAR(scene, iavis::create_scene(context));
    const mat4 projection = camera(0.1f);
    const mat4 view = look_at(vec3(0.0f, 1.0f, 6.0f), vec3(), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{});
    iavis::set_projection_matrix(context, projection);
    iavis::set_view_matrix(context, view);
    iavis::set_shadow_mapping_enabled(context, true);
    iavis::set_light_count(context, 1);
    iavis::set_light(context, 0, light, vec3(), filled(0.1f), filled(0.8f), vec3());

    const auto cube = iavis::get_cube_geometry(scene);
    const auto material = iavis::get_default_material(scene);
    AU_TRY_VAR(floor, iavis::add_entity(scene, cube, material));
    iavis::set_entity_transform(scene, floor, compose(vec3(0.0f, -0.05f, 0.0f), quat(), vec3(10.0f, 0.1f, 10.0f)));
    AU_TRY_VAR(box, iavis::add_entity(scene, cube, material));
    iavis::set_entity_transform(scene, box, translation(vec3(0.0f, 2.0f, 0.0f)));

    AU_TRY_VAR(picture, draw(context, scene));
    return Shadow{.under_the_box = picture.red_at(projection, view, vec3(0.0f, 0.0f, 0.3f)),
                  .next_to_it = picture.red_at(projection, view, vec3(2.0f, 0.0f, 0.3f))};
  }

  /// Two contexts at the same time, and a third one after both are gone.
  auto draw_in_several_contexts() -> Result<void>
  {
    {
      AU_TRY_VAR(first, make_context());
      AU_TRY_VAR(second, make_context());
      AU_TRY_VAR(first_scene, iavis::create_scene(first));
      AU_TRY_VAR(second_scene, iavis::create_scene(second));
      AU_TRY_DISCARD(draw(first, first_scene));
      AU_TRY_DISCARD(draw(second, second_scene));
    }
    AU_TRY_VAR(third, make_context());
    AU_TRY_VAR(third_scene, iavis::create_scene(third));
    AU_TRY_DISCARD(draw(third, third_scene));
    return {};
  }

  struct PictureTests final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis pictures";
    }

    auto declare_tests() -> void override
    {
      add_test("a program can have several contexts", [this] { return several_contexts(); });
      add_test("what is close to the camera is drawn", [this] { return close_box(); });
      add_test("a light from the side casts a shadow", [this] { return shadow_of(vec3(0.5f, 5.0f, 0.5f)); });
      add_test("a light straight above casts a shadow", [this] { return shadow_of(vec3(0.0f, 5.0f, 0.0f)); });
    }

    auto several_contexts() -> bool
    {
      return check(draw_in_several_contexts().is_ok(), "all are drawn");
    }

    auto close_box() -> bool
    {
      const Result<i32> red = draw_close_box();
      return check(red.is_ok(), "drawn") && check(red.unwrap() > 100, "the box is in the picture");
    }

    auto shadow_of(const vec3 &light) -> bool
    {
      const Result<Shadow> shadow = draw_shadow(light);
      if (!check(shadow.is_ok(), "drawn"))
      {
        return false;
      }
      const auto [dark, bright] = shadow.unwrap();
      return check(dark >= 0 && bright > 100, "the floor is in the picture") &&
             check(dark * 2 < bright, "it is much darker under the box");
    }
  };

  const test::AutoRegister<PictureTests> _registered;
} // namespace

auto main() -> int
{
  auxid::MainThreadGuard guard;
  if (const auto context = make_context(); context.is_err())
  {
    auxid::get_thread_logger().warn("skipped, there is no Vulkan driver: {}", context.unwrap_err().describe());
    return SKIPPED;
  }
  return test::TestRegistry::run_all();
}
