// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// WebGPU 3D sample: a rotating textured cube over a floor, lit by one light with shadow mapping,
// through the same IAVis 3D API the desktop examples use. The texture is generated in code, so the
// page needs no file system. index.html forwards resizes to cube_resize().

#include <auxid/macros.hpp>

#include <cmath>
#include <utility>

#include <emscripten.h>
#include <webgpu/webgpu.h>

import auxid;
import iamath;
import iavis;

using namespace au;
using namespace iamath;

namespace
{
  struct App
  {
    // Both are made together, and the scene goes first.
    Option<iavis::Context> context{};
    Option<iavis::Scene> scene{};
    iavis::Entity cube{};
    // Of the canvas, which can change before the device is there.
    u32 width{1280};
    u32 height{720};
  };

  App g_app;

  auto create_canvas_surface(void *instance, void *user_data) -> void *
  {
    const auto *selector = static_cast<const char *>(user_data);
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector src = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    src.selector = WGPUStringView{selector, WGPU_STRLEN};
    WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
    desc.nextInChain = &src.chain;
    return wgpuInstanceCreateSurface(static_cast<WGPUInstance>(instance), &desc);
  }

  auto set_projection(iavis::Context &context) -> void
  {
    const iavis::Size size = context.screen_size();
    const f32 aspect = static_cast<f32>(size.width) / static_cast<f32>(size.height);
    context.set_projection(
        perspective(Angle::from_degrees(45.0f), aspect, 0.1f, 100.0f, DepthRange::ZeroToOne).value_or(mat4{}));
  }

  // 64x64 two-tone checkerboard with a darker grout line.
  auto make_checker() -> Vec<u8>
  {
    Vec<u8> px;
    px.resize(64u * 64u * 4u);
    for (u32 y = 0; y < 64u; ++y)
    {
      for (u32 x = 0; x < 64u; ++x)
      {
        const bool odd = (((x / 16u) + (y / 16u)) & 1u) != 0u;
        const bool grout = (x % 16u) == 0u || (y % 16u) == 0u;
        const u8 r = grout ? 40u : (odd ? 236u : 70u);
        const u8 g = grout ? 44u : (odd ? 172u : 132u);
        const u8 b = grout ? 52u : (odd ? 64u : 220u);
        u8 *p = &px[(y * 64u + x) * 4u];
        p[0] = r;
        p[1] = g;
        p[2] = b;
        p[3] = 255u;
      }
    }
    return px;
  }

  auto set_status(const char *text) -> void
  {
    EM_ASM({ document.getElementById('status').textContent = UTF8ToString($0); }, text);
  }

  auto report(const Error &error) -> void
  {
    const String text = String::format("Failed: {}", error.describe());
    auxid::get_thread_logger().error("{}", text);
    set_status(text.c_str());
  }

  auto set_up(iavis::Context context) -> Result<void>
  {
    AU_TRY_DISCARD(context.resize(g_app.width, g_app.height));
    set_projection(context);
    context.set_view(look_at(vec3(0.0f, 3.0f, 7.0f), vec3(0.0f, 0.2f, 0.0f), vec3(0.0f, 1.0f, 0.0f)).value_or(mat4{}));
    context.set_background_color({0.06f, 0.08f, 0.12f});
    context.set_has_shadows(true);
    const iavis::Light lights[] = {{
        .position = vec3(3.0f, 6.0f, 3.0f),
        .ambient = filled(0.18f),
        .diffuse = vec3(0.9f, 0.88f, 0.82f),
        .specular = filled(0.6f),
    }};
    AU_TRY_DISCARD(context.set_lights(lights));

    auto scene = AU_TRY(context.create_scene());
    const Vec<u8> checker = make_checker();
    const auto texture = AU_TRY(scene.create_texture({.width = 64, .height = 64, .texels = checker}));
    const auto cube_material = AU_TRY(scene.create_material({.texture = texture}));
    const auto floor_material = AU_TRY(scene.create_material({.texture = texture, .color = {0.55f, 0.6f, 0.7f}}));
    AU_TRY_DISCARD(scene.create_entity(scene.cube_geometry(), floor_material,
                                       compose(vec3(0.0f, -1.2f, 0.0f), quat(), vec3(8.0f, 0.2f, 8.0f))));
    g_app.cube = AU_TRY(scene.create_entity(scene.cube_geometry(), cube_material));

    g_app.context = std::move(context);
    g_app.scene = std::move(scene);
    return {};
  }

  auto draw_frame() -> Result<void>
  {
    const f32 seconds = static_cast<f32>(emscripten_get_now() * 0.001);
    const quat rotation =
        rotation_around(vec3(0.5f, 1.0f, 0.0f), Angle::from_degrees(seconds * 45.0f)).value_or(quat{});
    AU_TRY_DISCARD(g_app.scene->set_entity_transform(
        g_app.cube, compose(vec3(0.0f, 0.4f + 0.25f * std::sin(seconds * 1.3f), 0.0f), rotation, filled(1.0f))));
    AU_TRY_DISCARD(g_app.scene->draw());
    return {};
  }
} // namespace

extern "C"
{
  EMSCRIPTEN_KEEPALIVE auto cube_set_shadows(u32 enabled) -> void
  {
    if (g_app.context.has_value())
      g_app.context->set_has_shadows(enabled != 0);
  }

  EMSCRIPTEN_KEEPALIVE auto cube_resize(u32 width, u32 height) -> void
  {
    if (width == 0 || height == 0)
      return;
    g_app.width = width;
    g_app.height = height;
    if (!g_app.context.has_value())
      return;
    if (const auto resized = g_app.context->resize(width, height); resized.is_err())
      report(resized.unwrap_err());
    set_projection(*g_app.context);
  }
}

auto main() -> int
{
  auxid::initialize_main_thread();
  const iavis::ContextOptions options{
      .app_name = "WebGPU cube",
      .has_validation = true,
      .width = g_app.width,
      .height = g_app.height,
      .surface = {.create = create_canvas_surface, .user_data = const_cast<char *>("#canvas")},
  };
  iavis::Context::create_async(options, [](Result<iavis::Context> context) {
    if (context.is_err())
      return report(context.unwrap_err());
    if (const auto done = set_up(std::move(context.unwrap())); done.is_err())
      return report(done.unwrap_err());
    set_status("");
    const auto draw = [] {
      if (const auto drawn = draw_frame(); drawn.is_err())
      {
        report(drawn.unwrap_err());
        emscripten_cancel_main_loop();
      }
    };
    emscripten_set_main_loop(draw, 0, false);
  });
  return 0;
}
