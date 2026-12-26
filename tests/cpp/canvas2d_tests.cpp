// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/// Draws 2D scenes off-screen and looks at the pixels.

#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

import auxid;
import auxid.test;
import iavis.canvas2d;

using namespace au;
using namespace iavis;

AU_PROFILE(trusted, "it registers tests before main, and they draw with a driver that they find or skip");

namespace
{
  constexpr u32 WIDTH = 320;
  constexpr u32 HEIGHT = 240;
  constexpr u32 RED = pack_rgba8(255, 0, 0);
  constexpr u32 GREEN = pack_rgba8(0, 255, 0);

  struct Pixel
  {
    i32 r{0};
    i32 g{0};
    i32 b{0};

    [[nodiscard]] auto is_red() const -> bool
    {
      return r > 150 && g < 80 && b < 80;
    }

    [[nodiscard]] auto is_green() const -> bool
    {
      return g > 150 && r < 80 && b < 80;
    }

    [[nodiscard]] auto is_dark() const -> bool
    {
      return r < 30 && g < 30 && b < 30;
    }
  };

  auto expect(bool is_right, StringView what) -> Result<void>
  {
    if (!is_right)
      return fail("{}", what);
    return {};
  }

  // A canvas where one unit is one pixel, without a grid and with a black background.
  struct Easel
  {
    Canvas2D canvas;
    DirtyPatches2D dirty{};
    Canvas2DFrameParams params{};
    Vec<u8> pixels{};

    static auto create() -> Result<Easel>
    {
      Easel easel{.canvas = AU_TRY(Canvas2D::create({.has_validation = true, .width = WIDTH, .height = HEIGHT}))};
      easel.params.camera.set_viewport(WIDTH, HEIGHT, 1.0f);
      easel.params.has_grid = false;
      for (f32 &channel : easel.params.background)
        channel = 0.0f;
      return easel;
    }

    auto draw(const Canvas2DSceneData &scene) -> Result<void>
    {
      return draw(scene, dirty);
    }

    auto draw(const Canvas2DSceneData &scene, DirtyPatches2D &changed) -> Result<void>
    {
      AU_TRY_DISCARD(expect(AU_TRY(canvas.draw(scene, changed, params)), "nothing was drawn"));
      AU_TRY_DISCARD(expect(!changed.has_any(), "the changes are still there"));
      pixels.resize(static_cast<usize>(WIDTH) * HEIGHT * 4);
      return canvas.read_screen_into(pixels);
    }

    [[nodiscard]] auto at(u32 x, u32 y) const -> Pixel
    {
      const usize start = (static_cast<usize>(y) * WIDTH + x) * 4;
      const bool is_bgr = canvas.screen_format() == iaghi::Format::B8G8R8A8Srgb ||
                          canvas.screen_format() == iaghi::Format::B8G8R8A8Unorm;
      return {pixels[start + (is_bgr ? 2 : 0)], pixels[start + 1], pixels[start + (is_bgr ? 0 : 2)]};
    }
  };

  auto box(f32 x, f32 y, f32 w, f32 h, u32 rgba) -> Primitive2D
  {
    return {.x = x,
            .y = y,
            .w = w,
            .h = h,
            .fill_rgba = rgba,
            .border_rgba = rgba,
            .params = pack_primitive_params(ShapeKind2D::RoundedRect),
            .z_order = 1};
  }

  auto test_nothing() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    AU_TRY_DISCARD(easel.draw({}));
    AU_TRY_DISCARD(expect(easel.at(100, 100).is_dark(), "there is something on an empty canvas"));
    // The color of the background is one for the screen, and not a linear one.
    for (f32 &channel : easel.params.background)
      channel = 0.5f;
    AU_TRY_DISCARD(easel.draw({}));
    const i32 gray = easel.at(100, 100).r;
    return expect(gray >= 126 && gray <= 129, "the background has another color");
  }

  auto test_primitives() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    const Primitive2D primitives[] = {box(20, 20, 60, 40, RED), box(200, 100, 60, 40, GREEN)};
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    AU_TRY_DISCARD(expect(easel.at(50, 40).is_red(), "the red box is missing"));
    AU_TRY_DISCARD(expect(easel.at(230, 120).is_green(), "the green box is missing"));
    AU_TRY_DISCARD(expect(easel.at(150, 80).is_dark(), "there is something between the boxes"));

    // The camera moves over the scene.
    easel.params.camera.pan_screen_delta(-180.0f, -80.0f);
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    return expect(easel.at(50, 40).is_green(), "the camera did not move");
  }

  auto test_patches() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    Vec<Primitive2D> primitives;
    primitives.push_back(box(20, 20, 60, 40, RED));
    primitives.push_back(box(200, 100, 60, 40, RED));
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));

    // What is not said to have changed stays as it was.
    primitives[0].fill_rgba = GREEN;
    primitives[0].border_rgba = GREEN;
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    AU_TRY_DISCARD(expect(easel.at(50, 40).is_red(), "it was sent without being asked for"));

    // More often than there are frames, with an index twice and one that is not there.
    for (u32 i = 0; i < 5; ++i)
    {
      const bool is_green = i % 2 == 0;
      primitives[0] = box(20, 20, 60, 40, is_green ? GREEN : RED);
      primitives[1] = box(200, 100, 60, 40, is_green ? RED : GREEN);
      easel.dirty.primitives.push_back(0);
      easel.dirty.primitives.push_back(1);
      easel.dirty.primitives.push_back(0);
      easel.dirty.primitives.push_back(77);
      AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
      const Pixel first = easel.at(50, 40);
      const Pixel second = easel.at(230, 120);
      AU_TRY_DISCARD(expect(is_green ? first.is_green() && second.is_red() : first.is_red() && second.is_green(),
                            "a change did not arrive"));
    }

    // Another scene with the same number of things.
    primitives[0] = box(20, 20, 60, 40, RED);
    AU_TRY_DISCARD(easel.draw({.primitives = primitives, .generation = 1}));
    return expect(easel.at(50, 40).is_red(), "the new scene did not arrive");
  }

  // More than there was room for, and more changes than the patches take.
  auto test_growing() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    Vec<Primitive2D> primitives;
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    for (u32 i = 0; i < 3000; ++i)
      primitives.push_back(box(20, 20, 60, 40, RED));
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    AU_TRY_DISCARD(expect(easel.at(50, 40).is_red(), "the new boxes are missing"));

    for (u32 i = 0; i < primitives.size(); ++i)
    {
      primitives[i] = box(200, 100, 60, 40, GREEN);
      easel.dirty.primitives.push_back(i);
    }
    AU_TRY_DISCARD(easel.draw({.primitives = primitives}));
    AU_TRY_DISCARD(expect(easel.at(50, 40).is_dark(), "some of the old boxes are still there"));
    AU_TRY_DISCARD(expect(easel.at(230, 120).is_green(), "the changed boxes are missing"));

    // The lists for one picture grow too.
    Vec<GlyphQuad> glyphs;
    for (u32 i = 0; i < 20'000; ++i)
      append_text("WWWW", 20.0f, 200.0f, {.font_size = 30.0f, .rgba = RED}, glyphs);
    for (Primitive2D &primitive : primitives)
      primitive.z_order = INVALID_INDEX;
    easel.params.glyphs = glyphs;
    easel.params.overlay_primitives = primitives;
    AU_TRY_DISCARD(easel.draw({}));
    AU_TRY_DISCARD(expect(easel.at(230, 120).is_green(), "the overlays are missing"));
    u32 red_count = 0;
    for (u32 x = 20; x < 140; ++x)
      red_count += easel.at(x, 200).is_red() ? 1 : 0;
    return expect(red_count > 10, "the text is missing");
  }

  auto test_scene() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    Scene2D scene;
    const u32 from = scene.add_marker({.world_x = 90, .world_y = 60, .rgba = GREEN, .marker_flags = pack_marker_flags(0, true, false)});
    const u32 to = scene.add_marker({.world_x = 210, .world_y = 60, .rgba = GREEN, .marker_flags = pack_marker_flags(1, false, false)});
    scene.add_card({.x = 20, .y = 20, .w = 80, .h = 80, .header_rgba = RED, .marker_start = from, .marker_count = 1});
    scene.add_card({.x = 200, .y = 20, .w = 80, .h = 80, .header_rgba = RED, .marker_start = to, .marker_count = 1});
    scene.add_connector(from, to, GREEN);
    scene.finalize();
    const auto data = [&]() -> Canvas2DSceneData {
      return {.cards = scene.cards, .markers = scene.markers, .beziers = scene.beziers};
    };

    AU_TRY_DISCARD(easel.draw(data(), scene.dirty));
    AU_TRY_DISCARD(expect(!easel.at(60, 60).is_dark(), "the first card is missing"));
    AU_TRY_DISCARD(expect(easel.at(150, 60).g > 60, "the connector is missing"));

    // It goes with the card.
    scene.move_card(1, 200, 120);
    AU_TRY_DISCARD(easel.draw(data(), scene.dirty));
    AU_TRY_DISCARD(expect(easel.at(250, 60).is_dark(), "the card is where it was"));
    AU_TRY_DISCARD(expect(!easel.at(250, 160).is_dark(), "the card did not move"));

    const auto hidden = scene.hide_card(1);
    AU_TRY_DISCARD(expect(hidden.has_value() && hidden->size() == 1, "the connector is not hidden"));
    AU_TRY_DISCARD(easel.draw(data(), scene.dirty));
    AU_TRY_DISCARD(expect(easel.at(250, 160).is_dark(), "a hidden card is drawn"));

    easel.params.lod = LodLevel::Simple;
    AU_TRY_DISCARD(easel.draw(data(), scene.dirty));
    AU_TRY_DISCARD(expect(!easel.at(60, 60).is_dark(), "the simple card is missing"));

    Vec<Cluster2D> clusters;
    scene.index.clusters_into(easel.params.camera.visible_bounds(), 1.0f, 18.0f, 100, iavis::card_items(scene.cards), clusters);
    easel.params.lod = LodLevel::Clusters;
    easel.params.clusters = clusters;
    AU_TRY_DISCARD(easel.draw(data(), scene.dirty));
    return expect(!easel.at(60, 60).is_dark(), "the cluster is missing");
  }

  auto test_overlay_wire() -> Result<void>
  {
    auto easel = AU_TRY(Easel::create());
    AU_TRY_DISCARD(easel.draw({}));
    AU_TRY_DISCARD(expect(easel.at(150, 100).is_dark(), "there is a wire already"));
    easel.params.overlay_wire = OverlayWire2D{.x0 = 50, .y0 = 100, .x1 = 250, .y1 = 100, .rgba = GREEN};
    AU_TRY_DISCARD(easel.draw({}));
    return expect(easel.at(150, 100).g > 60, "the wire is missing");
  }

  auto test_resize() -> Result<void>
  {
    auto canvas = AU_TRY(Canvas2D::create({.width = 64, .height = 64}));
    AU_TRY_DISCARD(canvas.resize(100, 50));
    AU_TRY_DISCARD(expect(canvas.screen_size() == iaghi::Size{100, 50}, "it has another size"));
    DirtyPatches2D dirty;
    AU_TRY_DISCARD(expect(AU_TRY(canvas.draw({}, dirty, {})), "nothing was drawn"));

    // A canvas can move, and the old one can go.
    Canvas2D moved = std::move(canvas);
    return expect(AU_TRY(moved.draw({}, dirty, {})), "nothing was drawn after the move");
  }

  struct Canvas2DTests final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis::canvas2d";
    }

    auto declare_tests() -> void override
    {
      add("the background", test_nothing);
      add("primitives and the camera", test_primitives);
      add("only what changed is sent", test_patches);
      add("lists grow", test_growing);
      add("cards, connectors and clusters", test_scene);
      add("a wire on top", test_overlay_wire);
      add("another size", test_resize);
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

  const test::AutoRegister<Canvas2DTests> _registered;
} // namespace

auto main() -> int
{
  auxid::MainThreadGuard guard;
  if (const auto canvas = Canvas2D::create({.width = 16, .height = 16}); canvas.is_err())
  {
    auxid::get_thread_logger().warn("skipped, there is no Vulkan driver: {}", canvas.unwrap_err().describe());
    return 77;
  }
  return test::TestRegistry::run_all();
}
