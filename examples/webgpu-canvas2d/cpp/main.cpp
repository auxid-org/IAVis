// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// WebGPU Canvas2D sample built on iavis::Scene2D.
//
// A grid of cards with ports and connectors. SDF labels up close (cached per card with
// TextRunCache), GPU culling in the middle, BVH clusters far out. Scene2D does the editing: hover
// and click hit-testing, click / Shift+click selection, dragging the selection (markers and
// connector ends follow, only touched records are re-uploaded), double-click to add a card
// (it waits in the live index until the BVH is rebuilt), and Delete to hide the selection.
// index.html forwards input to the c2d_* exports below.

#include <auxid/macros.hpp>

#include <utility>

#include <emscripten.h>
#include <webgpu/webgpu.h>

import auxid;
import iavis.canvas2d;

using namespace au;
using namespace iavis;

namespace
{
  constexpr u32 COLS = 60u;
  constexpr u32 ROWS = 50u;
  constexpr f32 CARD_W = 180.0f;
  constexpr f32 CARD_H = 96.0f;
  constexpr f32 GAP_X = 120.0f;
  constexpr f32 GAP_Y = 70.0f;
  constexpr f32 PORT_Y = 58.0f;
  constexpr u32 MAX_GLYPHS = 65536u;

  struct App
  {
    // Comes later, from Canvas2D::create_async().
    Option<Canvas2D> canvas{};
    bool has_failed = false;
    u32 framebuffer_width = 1280u;
    u32 framebuffer_height = 720u;
    Camera2D camera;
    Scene2D scene;
    TextRunCache text;

    Vec<GlyphQuad> glyphs;
    Vec<Cluster2D> clusters;
    Vec<u32> visible;

    u32 hovered = INVALID_INDEX;
    u32 last_clicked = INVALID_INDEX; // survives the selection clear of a double-click's first press
    bool dragging = false;
    bool panning = false;
    f32 last_x = 0.0f;
    f32 last_y = 0.0f;
    u64 generation = 1;
    f64 start_ms = 0.0;
  };

  App *g_app = nullptr;

  auto rgba(u8 r, u8 g, u8 b) -> u32
  {
    return pack_rgba8(r, g, b);
  }

  auto report(const Error &error) -> void
  {
    auxid::get_thread_logger().error("{}", error.describe());
    g_app->has_failed = true;
  }

  auto create_canvas_surface(void *instance, void *user_data) -> void *
  {
    const auto *selector = static_cast<const char *>(user_data);
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector src = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    src.selector = WGPUStringView{selector, WGPU_STRLEN};
    WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
    desc.nextInChain = &src.chain;
    return wgpuInstanceCreateSurface(static_cast<WGPUInstance>(instance), &desc);
  }

  // A card with an input marker on the left and an output chevron on the right.
  auto add_card(f32 x, f32 y, u32 header, u32 flags) -> u32
  {
    Scene2D &s = g_app->scene;
    const u32 id = s.card_count();
    const u32 m0 = s.add_marker(Marker2D{x + 14.0f, y + PORT_Y, rgba(210, 210, 210), pack_marker_flags(id, false, false)});
    s.add_marker(Marker2D{x + CARD_W - 14.0f, y + PORT_Y, rgba(255, 255, 255), pack_marker_flags(id, true, true)});
    return s.add_card(Card2D{x, y, CARD_W, CARD_H, header, flags, m0, 2u});
  }

  auto build_scene() -> void
  {
    Scene2D &s = g_app->scene;
    const u32 header_colors[5] = {rgba(64, 132, 255), rgba(46, 204, 113), rgba(241, 196, 15), rgba(231, 76, 60),
                                  rgba(155, 89, 182)};
    for (u32 i = 0; i < COLS * ROWS; ++i)
    {
      const u32 flags = ((i % 7u) == 0u ? CARD_FLAG_ERROR : 0u) | ((i % 3u) == 0u ? CARD_FLAG_RECESSED_SLOT : 0u);
      add_card(static_cast<f32>(i % COLS) * (CARD_W + GAP_X), static_cast<f32>(i / COLS) * (CARD_H + GAP_Y),
               header_colors[(i / COLS + i) % 5u], flags);
    }

    // Each card's output to its right neighbour's input, plus every fifth card to the one below-right.
    auto out_marker = [&](u32 card) { return s.cards[card].marker_start + 1u; };
    auto in_marker = [&](u32 card) { return s.cards[card].marker_start; };
    for (u32 i = 0; i < COLS * ROWS; ++i)
    {
      const u32 col = i % COLS;
      const u32 row = i / COLS;
      if (col + 1u < COLS)
        s.add_connector(out_marker(i), in_marker(i + 1u), rgba(110, 170, 255));
      if ((i % 5u) == 0u && col + 1u < COLS && row + 1u < ROWS)
        s.add_connector(out_marker(i), in_marker(i + COLS + 1u), rgba(110, 170, 255));
    }

    // Links markers (MARKER_FLAG_CONNECTED), builds card -> connector incidence and the BVH.
    s.finalize();
  }

  auto card_at(f32 sx, f32 sy) -> u32
  {
    const Camera2D &cam = g_app->camera;
    if (cam.lod_level() == LodLevel::Clusters)
      return INVALID_INDEX;
    return g_app->scene.pick_card(cam.screen_to_world_x(sx), cam.screen_to_world_y(sy));
  }

  auto emit_labels(u32 idx) -> void
  {
    App &a = *g_app;
    const Card2D &c = a.scene.cards[idx];
    // The label only depends on the index and the error flag, so that is the cache key.
    const u64 key = (static_cast<u64>(idx) << 1u) | ((c.flags & CARD_FLAG_ERROR) != 0u ? 1u : 0u);
    if (!a.text.has(idx, key))
    {
      const u32 gray = rgba(220, 220, 220);
      Vec<GlyphQuad> label;
      append_text(String::format("Card {}", idx), 12.0f, 14.0f,
                  {.font_size = 13.0f, .max_width = CARD_W - 24.0f, .owner_id = idx}, label);
      append_text("in", 26.0f, PORT_Y, {.font_size = 10.5f, .rgba = gray, .owner_id = idx}, label);
      append_text("out", CARD_W - 26.0f, PORT_Y,
                  {.font_size = 10.5f, .rgba = gray, .align = TextAlign::Right, .owner_id = idx}, label);
      a.text.keep(idx, key, label);
    }
    a.text.append(idx, c.x, c.y, MAX_GLYPHS, a.glyphs);
  }

  auto frame() -> void
  {
    App &a = *g_app;
    Scene2D &s = a.scene;
    // Fold added / hidden cards into a fresh BVH once edits settle (never mid-drag).
    s.index.rebuild_if_due(iavis::card_items(s.cards), s.card_count(), a.dragging, time::monotonic_ns());

    const LodLevel lod = a.camera.lod_level();
    const Aabb2D frustum = a.camera.visible_bounds(24.0f);
    a.glyphs.clear();
    a.clusters.clear();
    a.text.begin_frame(a.generation);
    if (lod == LodLevel::Full)
    {
      s.index.query_into(frustum, 2000u, iavis::card_items(s.cards), a.visible);
      for (u32 idx : a.visible)
        emit_labels(idx);
    }
    else if (lod == LodLevel::Clusters)
    {
      s.index.clusters_into(frustum, a.camera.zoom, 18.0f, Canvas2D::MAX_CLUSTER_COUNT, iavis::card_items(s.cards), a.clusters);
    }

    const Canvas2DSceneData scene{
        .cards = s.cards, .markers = s.markers, .beziers = s.beziers, .primitives = {}, .generation = a.generation};

    Canvas2DFrameParams params{};
    params.camera = a.camera;
    params.lod = lod;
    params.time_in_seconds = static_cast<f32>((emscripten_get_now() - a.start_ms) * 0.001);
    params.selected_card = s.primary;
    params.hovered_card = a.hovered;
    params.dragged_card = a.dragging ? s.primary : INVALID_INDEX;
    params.glyphs = a.glyphs;
    params.clusters = a.clusters;
    // Uploads only the records Scene2D queued in `dirty`, then clears it.
    if (const auto drawn = a.canvas->draw(scene, s.dirty, params); drawn.is_err())
    {
      report(drawn.unwrap_err());
      emscripten_cancel_main_loop();
    }
  }
} // namespace

extern "C"
{
  EMSCRIPTEN_KEEPALIVE auto c2d_resize(u32 fb_w, u32 fb_h, f32 dpr) -> void
  {
    if (!g_app)
      return;
    g_app->camera.set_viewport(static_cast<f32>(fb_w) / dpr, static_cast<f32>(fb_h) / dpr, dpr);
    g_app->framebuffer_width = fb_w;
    g_app->framebuffer_height = fb_h;
    if (!g_app->canvas.has_value())
      return;
    if (const auto resized = g_app->canvas->resize(fb_w, fb_h); resized.is_err())
      report(resized.unwrap_err());
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_pointer_down(f32 sx, f32 sy, u32 shift) -> void
  {
    App &a = *g_app;
    Scene2D &s = a.scene;
    a.last_x = sx;
    a.last_y = sy;
    const u32 hit = card_at(sx, sy);
    if (hit == INVALID_INDEX)
    {
      if (shift == 0u)
        s.clear_selection();
      a.panning = true;
      return;
    }
    a.last_clicked = hit;
    if (shift != 0u)
    {
      s.toggle_selected(hit);
      return;
    }
    if (!s.is_selected(hit))
      s.select_only(hit);
    s.primary = hit;
    a.dragging = true;
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_pointer_move(f32 sx, f32 sy) -> void
  {
    App &a = *g_app;
    Scene2D &s = a.scene;
    const f32 dx = sx - a.last_x;
    const f32 dy = sy - a.last_y;
    a.last_x = sx;
    a.last_y = sy;
    if (a.dragging)
    {
      const f32 wdx = dx / a.camera.zoom;
      const f32 wdy = dy / a.camera.zoom;
      for (u32 card : s.selection)
        s.move_card(card, s.cards[card].x + wdx, s.cards[card].y + wdy);
      return;
    }
    if (a.panning)
    {
      a.camera.pan_screen_delta(dx, dy);
      return;
    }
    a.hovered = card_at(sx, sy);
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_pointer_up() -> void
  {
    g_app->dragging = false;
    g_app->panning = false;
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_wheel(f32 sx, f32 sy, f32 factor) -> void
  {
    g_app->camera.zoom_at_screen(sx, sy, factor);
  }

  // Adds a card centred on the point, wired from the last clicked card if it's still there.
  EMSCRIPTEN_KEEPALIVE auto c2d_add_card(f32 sx, f32 sy) -> void
  {
    App &a = *g_app;
    Scene2D &s = a.scene;
    if (card_at(sx, sy) != INVALID_INDEX)
      return; // double-click on a card: nothing to add
    const u32 from = a.last_clicked;
    const f32 wx = a.camera.screen_to_world_x(sx) - CARD_W * 0.5f;
    const f32 wy = a.camera.screen_to_world_y(sy) - CARD_H * 0.5f;
    const u32 card = add_card(wx, wy, rgba(26, 188, 156), 0u);
    if (s.is_card_live(from))
      s.add_connector(s.cards[from].marker_start + 1u, s.cards[card].marker_start, rgba(255, 200, 90));
    s.select_only(card);
    a.last_clicked = card; // double-click again to grow a chain
  }

  // Hides every selected card with its connectors (Scene2D keeps them for restore_card).
  EMSCRIPTEN_KEEPALIVE auto c2d_delete_selected() -> void
  {
    Scene2D &s = g_app->scene;
    const Vec<u32> doomed = s.selection;
    for (u32 card : doomed)
      AU_UNUSED(s.hide_card(card));
    g_app->hovered = INVALID_INDEX;
  }

  // [status, lod, zoom * 1000, visible cards, glyphs, clusters, selected, cards, pending, text cache hits]
  EMSCRIPTEN_KEEPALIVE auto c2d_stats(u32 *out) -> void
  {
    App &a = *g_app;
    const bool lod0 = a.camera.lod_level() == LodLevel::Full;
    out[0] = a.has_failed ? 0u : a.canvas.has_value() ? 2u : 1u;
    out[1] = static_cast<u32>(a.camera.lod_level());
    out[2] = static_cast<u32>(a.camera.zoom * 1000.0f);
    out[3] = lod0 ? static_cast<u32>(a.visible.size()) : 0u;
    out[4] = static_cast<u32>(a.glyphs.size());
    out[5] = static_cast<u32>(a.clusters.size());
    out[6] = static_cast<u32>(a.scene.selection.size());
    out[7] = a.scene.card_count();
    out[8] = static_cast<u32>(a.scene.index.pending_items().size());
    out[9] = a.text.hit_count();
  }
}

auto main() -> int
{
  auxid::initialize_main_thread();

  g_app = new App();
  g_app->start_ms = emscripten_get_now();
  g_app->camera.set_viewport(1280.0f, 720.0f, 1.0f);
  // Start close in on the top-left corner so the labels are readable; zoom out for the simple and the clustered view.
  g_app->camera.zoom = 0.8f;
  g_app->camera.origin_x = -60.0;
  g_app->camera.origin_y = -90.0;
  build_scene();

  const Canvas2DOptions options{
      .app_name = "WebGPU canvas",
      .has_validation = true,
      .width = g_app->framebuffer_width,
      .height = g_app->framebuffer_height,
      .surface = {.create = create_canvas_surface, .user_data = const_cast<char *>("#canvas")},
  };
  Canvas2D::create_async(options, [](Result<Canvas2D> canvas) {
    if (canvas.is_err())
      return report(canvas.unwrap_err());
    g_app->canvas = std::move(canvas.unwrap());
    // The page may have resized it in the meantime.
    if (const auto resized = g_app->canvas->resize(g_app->framebuffer_width, g_app->framebuffer_height);
        resized.is_err())
      return report(resized.unwrap_err());
    emscripten_set_main_loop(frame, 0, false);
  });
  return 0;
}
