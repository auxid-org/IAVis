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

#include <cstdio>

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
    Canvas2D canvas;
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

  auto rgba(u32 r, u32 g, u32 b, u32 a = 255u) -> u32
  {
    return r | (g << 8u) | (b << 16u) | (a << 24u);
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
    if (cam.compute_lod() == LodLevel::Lod2_Cluster)
      return INVALID_INDEX;
    return g_app->scene.pick_card(cam.screen_to_world_x(sx), cam.screen_to_world_y(sy));
  }

  auto emit_labels(u32 idx) -> void
  {
    App &a = *g_app;
    const Card2D &c = a.scene.cards[idx];
    // The label only depends on the index and the error flag, so that is the cache key.
    const u64 key = (static_cast<u64>(idx) << 1u) | ((c.flags & CARD_FLAG_ERROR) != 0u ? 1u : 0u);
    a.text.emit(idx, key, c.x, c.y, MAX_GLYPHS, a.glyphs, [&](f32 ox, f32 oy, Vec<GlyphQuad> &out) {
      char label[32];
      std::snprintf(label, sizeof(label), "Card %u", idx);
      emit_text(StringView(label), ox + 12.0f, oy + 14.0f, 13.0f, CARD_W - 24.0f, rgba(255, 255, 255),
                TextAlign::Left, idx, MAX_GLYPHS, out);
      emit_text("in", ox + 26.0f, oy + PORT_Y, 10.5f, 60.0f, rgba(220, 220, 220), TextAlign::Left, idx, MAX_GLYPHS,
                out);
      emit_text("out", ox + CARD_W - 26.0f, oy + PORT_Y, 10.5f, 60.0f, rgba(220, 220, 220), TextAlign::Right, idx,
                MAX_GLYPHS, out);
    });
  }

  auto frame() -> void
  {
    App &a = *g_app;
    if (a.canvas.status() == -1)
    {
      std::printf("Canvas2D failed: %s\n", a.canvas.last_error());
      emscripten_cancel_main_loop();
      return;
    }
    if (a.canvas.status() != 1)
      return; // still initializing (init_async)

    Scene2D &s = a.scene;
    // Fold added / hidden cards into a fresh BVH once edits settle (never mid-drag).
    s.index.rebuild_if_due(s.card_items(), s.card_count(), a.dragging, au::time::monotonic_ns());

    const LodLevel lod = a.camera.compute_lod();
    const Aabb2D frustum = a.camera.visible_bounds(24.0f);
    a.glyphs.clear();
    a.clusters.clear();
    a.text.begin_frame(a.generation);
    if (lod == LodLevel::Lod0_Full)
    {
      s.index.query_frustum(frustum, 2000u, s.card_items(), a.visible);
      for (u32 idx : a.visible)
        emit_labels(idx);
    }
    else if (lod == LodLevel::Lod2_Cluster)
    {
      s.index.query_lod2_clusters(frustum, a.camera.zoom, 18.0f, Canvas2D::MAX_CLUSTERS, s.card_items(), a.clusters);
    }

    const Canvas2DSceneData scene{
        .cards = s.cards, .markers = s.markers, .beziers = s.beziers, .primitives = {}, .generation = a.generation};

    Canvas2DFrameParams params{};
    params.camera = a.camera;
    params.lod = lod;
    params.time_sec = static_cast<f32>((emscripten_get_now() - a.start_ms) * 0.001);
    params.selected_card = s.primary;
    params.hovered_card = a.hovered;
    params.dragging_card = a.dragging ? s.primary : INVALID_INDEX;
    params.glyphs = a.glyphs;
    params.clusters = a.clusters;
    // Uploads only the records Scene2D queued in `dirty`, then clears it.
    a.canvas.render_frame(scene, s.dirty, params);
  }
} // namespace

extern "C"
{
  EMSCRIPTEN_KEEPALIVE auto c2d_resize(u32 fb_w, u32 fb_h, f32 dpr) -> void
  {
    if (!g_app)
      return;
    g_app->camera.set_viewport(static_cast<f32>(fb_w) / dpr, static_cast<f32>(fb_h) / dpr, dpr);
    g_app->canvas.resize(fb_w, fb_h);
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
      s.hide_card(card);
    g_app->hovered = INVALID_INDEX;
  }

  // [status, lod, zoom * 1000, visible cards, glyphs, clusters, selected, cards, pending, text cache hits]
  EMSCRIPTEN_KEEPALIVE auto c2d_stats(u32 *out) -> void
  {
    App &a = *g_app;
    const bool lod0 = a.camera.compute_lod() == LodLevel::Lod0_Full;
    out[0] = static_cast<u32>(a.canvas.status() + 1);
    out[1] = static_cast<u32>(a.camera.compute_lod());
    out[2] = static_cast<u32>(a.camera.zoom * 1000.0f);
    out[3] = lod0 ? static_cast<u32>(a.visible.size()) : 0u;
    out[4] = static_cast<u32>(a.glyphs.size());
    out[5] = static_cast<u32>(a.clusters.size());
    out[6] = static_cast<u32>(a.scene.selection.size());
    out[7] = a.scene.card_count();
    out[8] = static_cast<u32>(a.scene.index.pending_items().size());
    out[9] = a.text.last_hits;
  }
}

int main()
{
  auxid::initialize_main_thread();

  g_app = new App();
  g_app->start_ms = emscripten_get_now();
  g_app->camera.set_viewport(1280.0f, 720.0f, 1.0f);
  // Start close in on the top-left corner so the labels are readable; zoom out for LOD 1 / 2.
  g_app->camera.zoom = 0.8f;
  g_app->camera.origin_x = -60.0;
  g_app->camera.origin_y = -90.0;
  build_scene();

  const Canvas2DInitInfo info{
      .app_name = "iavis-webgpu-canvas2d",
      .framebuffer_width = 1280u,
      .framebuffer_height = 720u,
      .validation_enabled = true,
      .surface_callback = create_canvas_surface,
      .surface_user_data = const_cast<char *>("#canvas"),
  };
  g_app->canvas.init_async(info);

  emscripten_set_main_loop(frame, 0, 0);
  return 0;
}
