// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// WebGPU Canvas2D sample: a grid of cards with ports and connectors, SDF labels up close,
// BVH clusters far out, BVH hover/hit-testing, click and Shift+click selection, card dragging
// through dirty patches, and mouse-wheel zoom / drag-to-pan. index.html forwards input to the
// c2d_* exports below.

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

  struct App
  {
    Canvas2D canvas;
    Camera2D camera;
    FlatBvh bvh;

    Vec<Card2D> cards;
    Vec<Marker2D> markers;
    Vec<Bezier2D> beziers;
    Vec<Vec<u32>> card_beziers; // connectors touching each card
    Vec<GlyphQuad> glyphs;
    Vec<Cluster2D> clusters;
    Vec<u32> visible;
    DirtyPatches2D dirty;

    u32 hovered = INVALID_INDEX;
    u32 primary = INVALID_INDEX; // last clicked: raised to the top
    u32 dragging = INVALID_INDEX;
    bool panning = false;
    f32 last_x = 0.0f;
    f32 last_y = 0.0f;
    u32 selected_count = 0;
    bool fitted = false;
    u64 generation = 1;
    f64 start_ms = 0.0;
  };

  App *g_app = nullptr;

  auto rgba(u32 r, u32 g, u32 b, u32 a = 255u) -> u32
  {
    return r | (g << 8u) | (b << 16u) | (a << 24u);
  }

  auto card_items() -> RectItems2D
  {
    return RectItems2D{
        .base = reinterpret_cast<const u8 *>(g_app->cards.data()),
        .stride = sizeof(Card2D),
        .count = static_cast<u32>(g_app->cards.size()),
        .rect_offset = 0u,
        .rgba_offset = 16u,
        .flags_offset = 20u,
    };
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

  auto build_scene() -> void
  {
    App &a = *g_app;
    const u32 header_colors[5] = {rgba(64, 132, 255), rgba(46, 204, 113), rgba(241, 196, 15), rgba(231, 76, 60),
                                  rgba(155, 89, 182)};
    const u32 count = COLS * ROWS;
    a.cards.reserve(count);
    a.markers.reserve(count * 2u);
    a.card_beziers.resize(count);

    for (u32 i = 0; i < count; ++i)
    {
      const f32 x = static_cast<f32>(i % COLS) * (CARD_W + GAP_X);
      const f32 y = static_cast<f32>(i / COLS) * (CARD_H + GAP_Y);
      const u32 m0 = static_cast<u32>(a.markers.size());
      a.markers.push_back(Marker2D{x + 14.0f, y + PORT_Y, rgba(210, 210, 210), pack_marker_flags(i, false, false)});
      a.markers.push_back(Marker2D{x + CARD_W - 14.0f, y + PORT_Y, rgba(255, 255, 255), pack_marker_flags(i, true, true)});
      const u32 flags = ((i % 7u) == 0u ? CARD_FLAG_ERROR : 0u) | ((i % 3u) == 0u ? CARD_FLAG_RECESSED_SLOT : 0u);
      a.cards.push_back(Card2D{x, y, CARD_W, CARD_H, header_colors[(i / COLS + i) % 5u], flags, m0, 2u});
    }

    // Wire each card to its right neighbour, plus every fifth card to the one below-right.
    auto connect = [&](u32 src, u32 dst) {
      const u32 b = static_cast<u32>(a.beziers.size());
      const Marker2D &out = a.markers[a.cards[src].marker_start + 1u];
      const Marker2D &in = a.markers[a.cards[dst].marker_start];
      a.beziers.push_back(Bezier2D{out.world_x, out.world_y, in.world_x, in.world_y,
                                   rgba(110, 170, 255), src, dst, 0u});
      a.card_beziers[src].push_back(b);
      a.card_beziers[dst].push_back(b);
      a.markers[a.cards[src].marker_start + 1u].marker_flags |= 4u;
      a.markers[a.cards[dst].marker_start].marker_flags |= 4u;
    };
    for (u32 i = 0; i < count; ++i)
    {
      const u32 col = i % COLS;
      const u32 row = i / COLS;
      if (col + 1u < COLS)
        connect(i, i + 1u);
      if ((i % 5u) == 0u && col + 1u < COLS && row + 1u < ROWS)
        connect(i, i + COLS + 1u);
    }

    a.bvh.build_items(card_items(), CARD_FLAG_HIDDEN);
  }

  auto set_selected(u32 idx, bool on) -> void
  {
    App &a = *g_app;
    Card2D &c = a.cards[idx];
    const bool was = (c.flags & CARD_FLAG_SELECTED) != 0u;
    if (was == on)
      return;
    c.flags = on ? (c.flags | CARD_FLAG_SELECTED) : (c.flags & ~CARD_FLAG_SELECTED);
    a.selected_count = on ? a.selected_count + 1u : a.selected_count - 1u;
    a.dirty.cards.push_back(idx);
    for (u32 b : a.card_beziers[idx])
    {
      Bezier2D &z = a.beziers[b];
      const bool lit = ((a.cards[z.src_card].flags | a.cards[z.dst_card].flags) & CARD_FLAG_SELECTED) != 0u;
      z.flags = lit ? (z.flags | BEZIER_FLAG_HIGHLIGHT) : (z.flags & ~BEZIER_FLAG_HIGHLIGHT);
      a.dirty.beziers.push_back(b);
    }
  }

  auto clear_selection() -> void
  {
    for (u32 i = 0; i < g_app->cards.size(); ++i)
    {
      if ((g_app->cards[i].flags & CARD_FLAG_SELECTED) != 0u)
        set_selected(i, false);
    }
    g_app->primary = INVALID_INDEX;
  }

  auto move_card(u32 idx, f32 dx, f32 dy) -> void
  {
    App &a = *g_app;
    Card2D &c = a.cards[idx];
    c.x += dx;
    c.y += dy;
    a.dirty.cards.push_back(idx);
    for (u32 k = 0; k < c.marker_count; ++k)
    {
      a.markers[c.marker_start + k].world_x += dx;
      a.markers[c.marker_start + k].world_y += dy;
      a.dirty.markers.push_back(c.marker_start + k);
    }
    for (u32 b : a.card_beziers[idx])
    {
      Bezier2D &z = a.beziers[b];
      const Marker2D &out = a.markers[a.cards[z.src_card].marker_start + 1u];
      const Marker2D &in = a.markers[a.cards[z.dst_card].marker_start];
      z.x0 = out.world_x;
      z.y0 = out.world_y;
      z.x1 = in.world_x;
      z.y1 = in.world_y;
      a.dirty.beziers.push_back(b);
    }
    a.bvh.refit_item(idx, card_items(), CARD_FLAG_HIDDEN);
  }

  auto hit_card(f32 sx, f32 sy) -> u32
  {
    const Camera2D &cam = g_app->camera;
    if (cam.compute_lod() == LodLevel::Lod2_Cluster)
      return INVALID_INDEX;
    return g_app->bvh.hit_test_items(cam.screen_to_world_x(sx), cam.screen_to_world_y(sy), card_items(),
                                     CARD_FLAG_HIDDEN);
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

    if (!a.fitted)
    {
      // Start close in on the top-left corner so the labels are readable; zoom out for LOD 1 / 2.
      a.camera.zoom = 0.8f;
      a.camera.origin_x = -60.0;
      a.camera.origin_y = -90.0;
      a.fitted = true;
    }

    const LodLevel lod = a.camera.compute_lod();
    const Aabb2D frustum = a.camera.visible_bounds(24.0f);
    a.glyphs.clear();
    a.clusters.clear();
    if (lod == LodLevel::Lod0_Full)
    {
      a.bvh.query_frustum(frustum, 2000u, a.visible);
      char label[32];
      for (u32 idx : a.visible)
      {
        const Card2D &c = a.cards[idx];
        std::snprintf(label, sizeof(label), "Card %u", idx);
        emit_text(StringView(label), c.x + 12.0f, c.y + 14.0f, 13.0f, c.w - 24.0f, rgba(255, 255, 255),
                  TextAlign::Left, idx, 65536u, a.glyphs);
        emit_text("in", c.x + 26.0f, c.y + PORT_Y, 10.5f, 60.0f, rgba(220, 220, 220), TextAlign::Left, idx, 65536u,
                  a.glyphs);
        emit_text("out", c.x + c.w - 26.0f, c.y + PORT_Y, 10.5f, 60.0f, rgba(220, 220, 220), TextAlign::Right, idx,
                  65536u, a.glyphs);
      }
    }
    else if (lod == LodLevel::Lod2_Cluster)
    {
      a.bvh.query_lod2_clusters(frustum, a.camera.zoom, 18.0f, Canvas2D::MAX_CLUSTERS, a.clusters);
    }

    const Canvas2DSceneData scene{
        .cards = a.cards, .markers = a.markers, .beziers = a.beziers, .primitives = {}, .generation = a.generation};

    Canvas2DFrameParams params{};
    params.camera = a.camera;
    params.lod = lod;
    params.time_sec = static_cast<f32>((emscripten_get_now() - a.start_ms) * 0.001);
    params.selected_card = a.primary;
    params.hovered_card = a.hovered;
    params.dragging_card = a.dragging;
    params.glyphs = a.glyphs;
    params.clusters = a.clusters;
    a.canvas.render_frame(scene, a.dirty, params);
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
    a.last_x = sx;
    a.last_y = sy;
    const u32 hit = hit_card(sx, sy);
    if (hit == INVALID_INDEX)
    {
      if (shift == 0u)
        clear_selection();
      a.panning = true;
      return;
    }
    if (shift != 0u)
    {
      const bool on = (a.cards[hit].flags & CARD_FLAG_SELECTED) == 0u;
      set_selected(hit, on);
      a.primary = on ? hit : INVALID_INDEX;
      return;
    }
    if ((a.cards[hit].flags & CARD_FLAG_SELECTED) == 0u)
    {
      clear_selection();
      set_selected(hit, true);
    }
    a.primary = hit;
    a.dragging = hit;
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_pointer_move(f32 sx, f32 sy) -> void
  {
    App &a = *g_app;
    const f32 dx = sx - a.last_x;
    const f32 dy = sy - a.last_y;
    a.last_x = sx;
    a.last_y = sy;
    if (a.dragging != INVALID_INDEX)
    {
      // Drag every selected card; only the touched records are re-uploaded.
      const f32 wdx = dx / a.camera.zoom;
      const f32 wdy = dy / a.camera.zoom;
      for (u32 i = 0; i < a.cards.size(); ++i)
      {
        if ((a.cards[i].flags & CARD_FLAG_SELECTED) != 0u)
          move_card(i, wdx, wdy);
      }
      return;
    }
    if (a.panning)
    {
      a.camera.pan_screen_delta(dx, dy);
      return;
    }
    a.hovered = hit_card(sx, sy);
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_pointer_up() -> void
  {
    g_app->dragging = INVALID_INDEX;
    g_app->panning = false;
  }

  EMSCRIPTEN_KEEPALIVE auto c2d_wheel(f32 sx, f32 sy, f32 factor) -> void
  {
    g_app->camera.zoom_at_screen(sx, sy, factor);
  }

  // [status, lod, zoom * 1000, visible cards, glyphs, clusters, selected]
  EMSCRIPTEN_KEEPALIVE auto c2d_stats(u32 *out) -> void
  {
    App &a = *g_app;
    out[0] = static_cast<u32>(a.canvas.status() + 1);
    out[1] = static_cast<u32>(a.camera.compute_lod());
    out[2] = static_cast<u32>(a.camera.zoom * 1000.0f);
    out[3] = static_cast<u32>(a.camera.compute_lod() == LodLevel::Lod0_Full ? a.visible.size() : 0u);
    out[4] = static_cast<u32>(a.glyphs.size());
    out[5] = static_cast<u32>(a.clusters.size());
    out[6] = a.selected_count;
  }
}

int main()
{
  auxid::initialize_main_thread();

  g_app = new App();
  g_app->start_ms = emscripten_get_now();
  g_app->camera.set_viewport(1280.0f, 720.0f, 1.0f);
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
