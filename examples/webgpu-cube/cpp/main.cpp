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

#include <emscripten.h>
#include <webgpu/webgpu.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

import auxid;
import iavis;

using namespace au;

namespace
{
  struct App
  {
    iavis::Context context;
    iavis::Scene scene;
    iavis::Entity cube{};
    u32 width = 1280u;
    u32 height = 720u;
    f64 start_ms = 0.0;
    bool ready = false;
  };

  App *g_app = nullptr;

  auto create_canvas_surface(void *instance, void *user_data) -> void *
  {
    const auto *selector = static_cast<const char *>(user_data);
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector src = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    src.selector = WGPUStringView{selector, WGPU_STRLEN};
    WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
    desc.nextInChain = &src.chain;
    return wgpuInstanceCreateSurface(static_cast<WGPUInstance>(instance), &desc);
  }

  auto apply_projection() -> void
  {
    const f32 aspect = static_cast<f32>(g_app->width) / static_cast<f32>(g_app->height > 0u ? g_app->height : 1u);
    iavis::set_projection_matrix(g_app->context, glm::perspective(glm::radians(45.0f), aspect, 0.1f, 100.0f));
  }

  // 64x64 two-tone checkerboard with a darker grout line.
  auto make_checker() -> Vec<u8>
  {
    Vec<u8> px(64u * 64u * 4u);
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

  // Runs once create_context_async has a context.
  auto setup_scene() -> Result<void>
  {
    App &a = *g_app;
    AU_TRY_VAR(scene, iavis::create_scene(a.context));
    a.scene = std::move(scene);

    iavis::set_background_color(a.context, {0.06f, 0.08f, 0.12f});
    apply_projection();
    iavis::set_view_matrix(a.context, glm::lookAt(glm::vec3(0.0f, 3.0f, 7.0f), glm::vec3(0.0f, 0.2f, 0.0f),
                                                  glm::vec3(0.0f, 1.0f, 0.0f)));

    const Vec<u8> checker = make_checker();
    AU_TRY_VAR(texture, iavis::create_texture(a.scene, 64u, 64u, Span<const u8>(checker.data(), checker.size())));
    AU_TRY_VAR(cube_material, iavis::create_material(a.scene, texture, {1.0f, 1.0f, 1.0f}));
    AU_TRY_VAR(floor_texture, iavis::create_texture(a.scene, 64u, 64u, Span<const u8>(checker.data(), checker.size())));
    AU_TRY_VAR(floor_material, iavis::create_material(a.scene, floor_texture, {0.55f, 0.6f, 0.7f}));

    const auto cube_geometry = iavis::get_cube_geometry(a.scene);
    AU_TRY_VAR(floor, iavis::add_entity(a.scene, cube_geometry, floor_material));
    iavis::set_entity_transform(a.scene, floor,
                                glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.2f, 0.0f)) *
                                    glm::scale(glm::mat4(1.0f), glm::vec3(8.0f, 0.2f, 8.0f)));
    AU_TRY_VAR(cube, iavis::add_entity(a.scene, cube_geometry, cube_material));
    a.cube = cube;

    iavis::set_light_count(a.context, 1);
    iavis::set_shadow_mapping_enabled(a.context, true);
    iavis::set_light(a.context, 0, glm::vec3(3.0f, 6.0f, 3.0f), glm::vec3(0.0f), glm::vec3(0.18f),
                     glm::vec3(0.9f, 0.88f, 0.82f), glm::vec3(0.6f));
    return {};
  }

  auto frame() -> void
  {
    App &a = *g_app;
    if (!a.ready)
      return; // the device is still being created (or setup failed)
    const f32 t = static_cast<f32>((emscripten_get_now() - a.start_ms) * 0.001);
    iavis::set_entity_transform(a.scene, a.cube,
                                glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.4f + 0.25f * glm::sin(t * 1.3f), 0.0f)) *
                                    glm::rotate(glm::mat4(1.0f), t * glm::radians(45.0f), glm::vec3(0.5f, 1.0f, 0.0f)));
    iavis::render_scene(a.scene);
  }
} // namespace

extern "C"
{
  EMSCRIPTEN_KEEPALIVE auto cube_set_shadows(u32 enabled) -> void
  {
    if (g_app && g_app->context)
      iavis::set_shadow_mapping_enabled(g_app->context, enabled != 0u);
  }

  EMSCRIPTEN_KEEPALIVE auto cube_resize(u32 width, u32 height) -> void
  {
    if (!g_app || width == 0u || height == 0u)
      return;
    g_app->width = width;
    g_app->height = height;
    if (g_app->context)
    {
      (void) iavis::set_surface_size(g_app->context, width, height);
      apply_projection();
    }
  }
}

int main()
{
  auxid::initialize_main_thread();
  g_app = new App();
  g_app->start_ms = emscripten_get_now();

  const iavis::ContextCreateInfo info{
      .debug_mode = true,
      .surface_width = g_app->width,
      .surface_height = g_app->height,
      .surface_creation_callback = create_canvas_surface,
      .surface_creation_callback_user_data = const_cast<char *>("#canvas"),
  };
  iavis::create_context_async(info, [](Result<iavis::Context> context_res) {
    if (context_res.is_err())
    {
      const String err = context_res.unwrap_err().describe();
      auxid::get_thread_logger().error("IAVis WebGPU cube: {}", err);
      set_status((String("Failed: ") + err).c_str());
      return;
    }
    g_app->context = std::move(context_res.unwrap());
    // The page may have resized the canvas while the device was on its way.
    (void) iavis::set_surface_size(g_app->context, g_app->width, g_app->height);
    if (const auto res = setup_scene(); res.is_err())
    {
      const String err = res.unwrap_err().describe();
      auxid::get_thread_logger().error("IAVis WebGPU cube: {}", err);
      set_status((String("Failed: ") + err).c_str());
      return;
    }
    g_app->ready = true;
    set_status("");
  });

  emscripten_set_main_loop(frame, 0, 0);
  return 0;
}
