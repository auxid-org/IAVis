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

#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

import auxid;
import auxid.test;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

AU_PROFILE(trusted, "it registers tests before main, and they draw with a driver that they find or skip");

namespace
{
  constexpr u32 WIDTH = 320;
  constexpr u32 HEIGHT = 240;
  constexpr int SKIPPED = 77; // SKIP_RETURN_CODE in CMakeLists.txt

  auto make_context() -> Result<iavis::Context>
  {
    return iavis::Context::create({.app_name = "iavis pictures", .has_validation = true, .width = WIDTH, .height = HEIGHT});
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

    /// How much of a channel is in the picture at a point of the world, or -1 if the camera does not see the point.
    [[nodiscard]] auto channel_at(usize channel, const mat4 &projection, const mat4 &view, const vec3 &point) const -> i32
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
      return pixels[at + channel];
    }

    /// Both colors of the default texture have all the red.
    [[nodiscard]] auto red_at(const mat4 &projection, const mat4 &view, const vec3 &point) const -> i32
    {
      return channel_at(0, projection, view, point);
    }
  };

  auto draw(iavis::Context &context, iavis::Scene &scene) -> Result<Picture>
  {
    if (!AU_TRY(scene.draw()))
      return fail("nothing was drawn");
    Picture picture;
    picture.pixels.resize(static_cast<usize>(WIDTH) * HEIGHT * 4);
    AU_TRY_DISCARD(context.read_screen_into(picture.pixels));
    return picture;
  }

  auto expect(bool is_right, StringView what) -> Result<void>
  {
    if (!is_right)
      return fail("{}", what);
    return {};
  }

  /// A context with a scene, seen from (0, 0, 4).
  struct View
  {
    iavis::Context context;
    iavis::Scene scene;
    mat4 projection;
    mat4 view;

    static auto create() -> Result<View>
    {
      auto context = AU_TRY(make_context());
      auto scene = AU_TRY(context.create_scene());
      View result{std::move(context), std::move(scene), camera(0.1f), {}};
      result.context.set_projection(result.projection);
      result.look_from(vec3(0.0f, 0.0f, 4.0f));
      return result;
    }

    auto look_from(const vec3 &position) -> void
    {
      view = look_at(position, vec3(), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{});
      context.set_view(view);
    }

    auto channel_at(usize channel, const vec3 &point) -> Result<i32>
    {
      const Picture picture = AU_TRY(draw(context, scene));
      return picture.channel_at(channel, projection, view, point);
    }

    /// Whether something is drawn at a point. The background is black.
    auto is_seen(const vec3 &point) -> Result<bool>
    {
      return AU_TRY(channel_at(0, point)) > 100;
    }
  };

  /// A flat box just behind the near plane. With the depth range of OpenGL, everything up to twice the near plane is
  /// cut off.
  auto test_close_box() -> Result<void>
  {
    auto view = AU_TRY(View::create());
    view.projection = camera(1.0f);
    view.context.set_projection(view.projection);
    view.look_from(vec3(0.0f, 0.0f, 1.5f));
    AU_TRY_DISCARD(view.scene.create_entity(view.scene.cube_geometry(), {}, scaling(vec3(1.0f, 1.0f, 0.1f))));
    return expect(AU_TRY(view.is_seen(vec3())), "the box is not in the picture");
  }

  /// A box over a floor, with the light above it.
  auto test_shadow(const vec3 &light, f32 box_height = 2.0f) -> Result<void>
  {
    auto view = AU_TRY(View::create());
    view.look_from(vec3(0.0f, 1.0f, 6.0f));
    view.context.set_has_shadows(true);
    const iavis::Light lights[] = {{.position = light, .ambient = filled(0.1f), .diffuse = filled(0.8f), .specular = {}}};
    AU_TRY_DISCARD(view.context.set_lights(lights));

    const auto cube = view.scene.cube_geometry();
    AU_TRY_DISCARD(
        view.scene.create_entity(cube, {}, compose(vec3(0.0f, -0.05f, 0.0f), quat(), vec3(10.0f, 0.1f, 10.0f))));
    AU_TRY_DISCARD(view.scene.create_entity(cube, {}, translation(vec3(0.0f, box_height, 0.0f))));

    // The second picture finds the map of the shadows as the first one left it.
    AU_TRY_DISCARD(view.scene.draw());
    const Picture picture = AU_TRY(draw(view.context, view.scene));
    const i32 dark = picture.red_at(view.projection, view.view, vec3(0.0f, 0.0f, 0.3f));
    const i32 bright = picture.red_at(view.projection, view.view, vec3(2.0f, 0.0f, 0.3f));
    AU_TRY_DISCARD(expect(dark >= 0 && bright > 100, "the floor is not in the picture"));
    AU_TRY_DISCARD(expect(dark * 2 < bright, "it is not much darker under the box"));

    // The floor casts none on itself.
    for (u32 step = 0; step < 100; ++step)
    {
      const f32 x = 1.5f + 0.01f * static_cast<f32>(step);
      const i32 red = picture.red_at(view.projection, view.view, vec3(x, 0.0f, 0.3f));
      AU_TRY_DISCARD(expect(red * 2 > bright, "the floor has spots"));
    }
    return {};
  }

  /// Two contexts at the same time, and a third one after both are gone.
  auto test_several_contexts() -> Result<void>
  {
    {
      auto first = AU_TRY(View::create());
      auto second = AU_TRY(View::create());
      AU_TRY_DISCARD(draw(first.context, first.scene));
      AU_TRY_DISCARD(draw(second.context, second.scene));
    }
    auto third = AU_TRY(View::create());
    AU_TRY_DISCARD(draw(third.context, third.scene));
    return {};
  }

  auto test_several_scenes() -> Result<void>
  {
    auto view = AU_TRY(View::create());
    AU_TRY_DISCARD(view.scene.create_entity(view.scene.cube_geometry()));
    auto empty = AU_TRY(view.context.create_scene());
    AU_TRY_DISCARD(expect(AU_TRY(view.is_seen(vec3())), "the first scene is not drawn"));
    const Picture picture = AU_TRY(draw(view.context, empty));
    return expect(picture.red_at(view.projection, view.view, vec3()) == 0, "the second scene has things of the first");
  }

  auto test_scene_without_its_context() -> Result<void>
  {
    Option<iavis::Scene> scene;
    {
      auto context = AU_TRY(make_context());
      scene = AU_TRY(context.create_scene());
    }
    AU_TRY_DISCARD(scene->create_entity(scene->cube_geometry()));
    return expect(AU_TRY(scene->draw()), "nothing was drawn");
  }

  /// Triangles are only seen from their front, which is where the normals point.
  auto test_shapes() -> Result<void>
  {
    auto view = AU_TRY(View::create());
    struct Case
    {
      iavis::Geometry geometry;
      vec3 from;
      vec3 seen_at;
      StringView name;
    };
    const Case cases[] = {
        {view.scene.quad_geometry(), vec3(0.0f, 0.0f, 4.0f), vec3(), "the quad is not seen from its front"},
        {view.scene.cube_geometry(), vec3(0.0f, 0.0f, 4.0f), vec3(0.2f, 0.1f, 0.5f), "the front of the cube"},
        {view.scene.cube_geometry(), vec3(0.0f, 0.0f, -4.0f), vec3(0.2f, 0.1f, -0.5f), "the back of the cube"},
        {view.scene.cube_geometry(), vec3(4.0f, 0.0f, 0.0f), vec3(0.5f, 0.1f, 0.2f), "the right of the cube"},
        {view.scene.cube_geometry(), vec3(-4.0f, 0.0f, 0.0f), vec3(-0.5f, 0.1f, 0.2f), "the left of the cube"},
        {view.scene.cube_geometry(), vec3(0.0f, 4.0f, 0.1f), vec3(0.2f, 0.5f, 0.1f), "the top of the cube"},
        {view.scene.cube_geometry(), vec3(0.0f, -4.0f, 0.1f), vec3(0.2f, -0.5f, 0.1f), "the bottom of the cube"},
        {view.scene.sphere_geometry(), vec3(0.0f, 0.0f, 4.0f), vec3(0.0f, 0.0f, 1.0f), "the front of the sphere"},
        {view.scene.sphere_geometry(), vec3(0.0f, 4.0f, 0.1f), vec3(0.0f, 1.0f, 0.0f), "the top of the sphere"},
        {view.scene.cylinder_geometry(), vec3(0.0f, 0.0f, 4.0f), vec3(0.0f, 0.0f, 1.0f), "the front of the cylinder"},
    };
    const iavis::Light lights[] = {{.position = {}, .ambient = {}, .diffuse = filled(1.0f), .specular = {}}};
    for (const Case &test : cases)
    {
      const auto entity = AU_TRY(view.scene.create_entity(test.geometry));
      view.look_from(test.from);
      // The light comes from the camera. It would not reach the back of something, or a normal that points away.
      iavis::Light light = lights[0];
      light.position = test.from;
      AU_TRY_DISCARD(view.context.set_lights(Span<const iavis::Light>(&light, 1)));
      AU_TRY_DISCARD(expect(AU_TRY(view.is_seen(test.seen_at)), test.name));
      AU_TRY_DISCARD(expect(view.scene.destroy_entity(entity), "the entity was gone"));
    }
    return {};
  }

  auto expect_gone(const Result<void> &result) -> Result<void>
  {
    return expect(result.is_err() && result.error().status() == Status::NotFound, "an old id still works");
  }

  template<typename T> auto expect_status(const Result<T> &result, Status status, StringView what) -> Result<void>
  {
    return expect(result.is_err() && result.error().status() == status, what);
  }

  auto test_ids() -> Result<void>
  {
    auto view = AU_TRY(View::create());
    iavis::Scene &scene = view.scene;
    const iavis::GeometryVertex vertices[] = {{{-1, -1, 0}, 0, {0, 0, 1}, 0}, {{1, -1, 0}, 1, {0, 0, 1}, 0}, {{0, 1, 0}, 1, {0, 0, 1}, 1}};
    const u32 indices[] = {0, 1, 2};

    // A new thing in the place of the old one is something else.
    const auto old_geometry = AU_TRY(scene.create_geometry(vertices, indices));
    AU_TRY_DISCARD(expect(scene.destroy_geometry(old_geometry), "the geometry was gone"));
    AU_TRY_DISCARD(expect(!scene.destroy_geometry(old_geometry), "the geometry can go twice"));
    const auto new_geometry = AU_TRY(scene.create_geometry(vertices, indices));
    AU_TRY_DISCARD(expect(old_geometry != new_geometry, "a new geometry has an old id"));
    AU_TRY_DISCARD(expect_status(scene.create_entity(old_geometry), Status::NotFound, "an old geometry still works"));

    const auto old_entity = AU_TRY(scene.create_entity(new_geometry));
    AU_TRY_DISCARD(expect(scene.destroy_entity(old_entity), "the entity was gone"));
    AU_TRY_DISCARD(scene.create_entity(new_geometry));
    AU_TRY_DISCARD(expect_gone(scene.set_entity_transform(old_entity, mat4{})));
    AU_TRY_DISCARD(expect_status(scene.set_entity_transform({}, mat4{}), Status::InvalidArgument, "none is an entity"));

    // What is drawn with something that is gone.
    AU_TRY_DISCARD(expect(AU_TRY(view.is_seen(vec3())), "the triangle is not drawn"));
    AU_TRY_DISCARD(expect(scene.destroy_geometry(new_geometry), "the geometry was gone"));
    AU_TRY_DISCARD(expect(!AU_TRY(view.is_seen(vec3())), "a geometry that is gone is drawn"));

    // What every scene has stays.
    return expect(!scene.destroy_geometry(scene.cube_geometry()) && !scene.destroy_texture(scene.default_texture()) &&
                      !scene.destroy_material(scene.black_material()),
                  "something built in is gone");
  }

  auto test_materials() -> Result<void>
  {
    auto view = AU_TRY(View::create());
    iavis::Scene &scene = view.scene;
    const u8 green[] = {0, 255, 0, 255};
    const auto texture = AU_TRY(scene.create_texture({.width = 1, .height = 1, .texels = green}));
    const auto material = AU_TRY(scene.create_material({.texture = texture}));
    AU_TRY_DISCARD(scene.create_entity(scene.cube_geometry(), material));
    const vec3 front(0.2f, 0.1f, 0.5f);
    AU_TRY_DISCARD(expect(AU_TRY(view.channel_at(0, front)) == 0, "the texture is not used"));
    AU_TRY_DISCARD(expect(AU_TRY(view.channel_at(1, front)) > 200, "the texture is not used"));

    // The checkerboard has red everywhere.
    AU_TRY_DISCARD(expect(scene.destroy_texture(texture), "the texture was gone"));
    AU_TRY_DISCARD(expect(AU_TRY(view.is_seen(front)), "no texture came in the place of the old one"));
    AU_TRY_DISCARD(expect_status(scene.create_material({.texture = texture}), Status::NotFound, "an old texture works"));

    // One that comes into the same place does not show up in the old material.
    AU_TRY_DISCARD(scene.create_texture({.width = 1, .height = 1, .texels = green}));
    AU_TRY_DISCARD(expect(AU_TRY(view.is_seen(front)), "an old material has a new texture"));

    AU_TRY_DISCARD(expect(scene.destroy_material(material), "the material was gone"));
    AU_TRY_DISCARD(scene.create_material({.texture = scene.black_texture()}));
    return expect(AU_TRY(view.is_seen(front)), "an old entity has a new material");
  }

  auto test_mistakes() -> Result<void>
  {
    auto context = AU_TRY(iavis::Context::create(
        {.width = WIDTH, .height = HEIGHT, .max_texture_count = 1, .max_material_count = 1, .max_entity_count = 2}));
    auto scene = AU_TRY(context.create_scene());
    const u8 white[] = {255, 255, 255, 255};
    const iavis::TextureOptions one{.width = 1, .height = 1, .texels = white};
    AU_TRY_DISCARD(scene.create_texture(one));
    AU_TRY_DISCARD(expect_status(scene.create_texture(one), Status::LimitExceeded, "there are too many textures"));
    AU_TRY_DISCARD(scene.create_material());
    AU_TRY_DISCARD(expect_status(scene.create_material(), Status::LimitExceeded, "there are too many materials"));
    AU_TRY_DISCARD(expect(scene.create_texture({.width = 2, .height = 2, .texels = white}).is_err(), "too few texels"));
    AU_TRY_DISCARD(expect(scene.load_texture("there/is/no/such/file.png").is_err(), "a file that is not there"));
    for (u32 i = 0; i < 4; ++i)
      AU_TRY_DISCARD(scene.create_entity(scene.cube_geometry()));
    AU_TRY_DISCARD(expect(AU_TRY(scene.draw()), "too many entities are not drawn"));

    const iavis::GeometryVertex vertices[3]{};
    const u32 outside[] = {0, 1, 3};
    const u32 two[] = {0, 1};
    AU_TRY_DISCARD(expect_status(scene.create_geometry(vertices, outside), Status::InvalidArgument, "an index outside"));
    AU_TRY_DISCARD(expect_status(scene.create_geometry(vertices, two), Status::InvalidArgument, "half a triangle"));
    AU_TRY_DISCARD(expect_status(scene.create_geometry({}, {}), Status::InvalidArgument, "an empty geometry"));
    const iavis::Light lights[5]{};
    return expect_status(context.set_lights(lights), Status::LimitExceeded, "five lights");
  }

  struct PictureTests final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis pictures";
    }

    auto declare_tests() -> void override
    {
      add("a program can have several contexts", test_several_contexts);
      add("a context can have several scenes", test_several_scenes);
      add("a scene can outlive its context", test_scene_without_its_context);
      add("what is close to the camera is drawn", test_close_box);
      add("a light from the side casts a shadow", [] { return test_shadow(vec3(0.5f, 5.0f, 0.5f)); });
      add("a light straight above casts a shadow", [] { return test_shadow(vec3(0.0f, 5.0f, 0.0f)); });
      add("a box just above the floor casts a shadow", [] { return test_shadow(vec3(0.0f, 20.0f, 0.0f), 0.9f); });
      add("the shapes are seen from outside", test_shapes);
      add("an old id means nothing", test_ids);
      add("materials and textures can go", test_materials);
      add("mistakes are errors", test_mistakes);
    }

    template<typename F> auto add(const char *name, F run) -> void
    {
      add_test(name, [this, run] {
        const Result<void> result = run();
        if (result.is_err())
          auxid::get_thread_logger().error("{}", result.error().describe());
        return check(result.is_ok(), "it works");
      });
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
