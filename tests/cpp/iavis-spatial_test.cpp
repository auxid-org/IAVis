// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>

#include <cmath>

import auxid;
import auxid.test;
import iavis.spatial;

using namespace au;
using namespace iavis;

namespace
{
  struct IAVisSpatialTestBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis::spatial";
    }

    auto declare_tests() -> void override
    {
      add_test("color_packing_and_hex_parsing", [this] { return test_colors(); });
      add_test("camera2d_transforms_and_lod", [this] { return test_camera(); });
      add_test("bezier_geometry_and_distance", [this] { return test_bezier(); });
      add_test("flat_bvh_build_query_refit_clusters", [this] { return test_flat_bvh(); });
      add_test("flat_bvh_strided_items_match_columns", [this] { return test_flat_bvh_items(); });
    }

    auto test_colors() -> bool
    {
      if (!check_eq(pack_rgba8(0x12, 0x34, 0x56, 0x78), 0x78563412u, "pack_rgba8 ABGR"))
        return false;
      if (!check_eq(parse_hex_color("#3b82f6"), pack_rgba8(0x3B, 0x82, 0xF6, 0xFF), "parse 6-digit hex"))
        return false;
      if (!check_eq(parse_hex_color("#0f8"), pack_rgba8(0x00, 0xFF, 0x88, 0xFF), "parse 3-digit hex"))
        return false;
      if (!check_eq(parse_hex_color("#11223380"), pack_rgba8(0x11, 0x22, 0x33, 0x80), "parse 8-digit hex"))
        return false;
      if (!check_eq(parse_hex_color("invalid"), pack_rgba8(0x55, 0x55, 0x55, 0xFF), "invalid hex fallback"))
        return false;
      return true;
    }

    auto test_camera() -> bool
    {
      Camera2D cam{};
      cam.set_viewport(1280.0f, 720.0f, 2.0f);
      cam.origin_x = 100.0;
      cam.origin_y = -50.0;
      cam.zoom = 2.0f;

      const f32 wx = cam.screen_to_world_x(400.0f);
      const f32 wy = cam.screen_to_world_y(200.0f);
      if (!check_approx(wx, 300.0f, "screen_to_world_x", 1e-3f))
        return false;
      if (!check_approx(wy, 50.0f, "screen_to_world_y", 1e-3f))
        return false;
      if (!check_approx(cam.world_to_screen_x(wx), 400.0f, "world_to_screen_x", 1e-3f))
        return false;
      if (!check_approx(cam.world_to_screen_y(wy), 200.0f, "world_to_screen_y", 1e-3f))
        return false;

      // Zooming at a screen point keeps that world point anchored
      cam.zoom_at_screen(400.0f, 200.0f, 0.5f);
      if (!check_approx(cam.screen_to_world_x(400.0f), wx, "zoom anchor x", 1e-3f))
        return false;
      if (!check_approx(cam.screen_to_world_y(200.0f), wy, "zoom anchor y", 1e-3f))
        return false;

      cam.zoom = 0.5f;
      if (!check_eq(static_cast<u32>(cam.compute_lod()), static_cast<u32>(LodLevel::Lod0_Full), "LOD 0"))
        return false;
      cam.zoom = 0.2f;
      if (!check_eq(static_cast<u32>(cam.compute_lod()), static_cast<u32>(LodLevel::Lod1_Mid), "LOD 1"))
        return false;
      cam.zoom = 0.02f;
      if (!check_eq(static_cast<u32>(cam.compute_lod()), static_cast<u32>(LodLevel::Lod2_Cluster), "LOD 2"))
        return false;
      return true;
    }

    auto test_bezier() -> bool
    {
      const Aabb2D box = compute_bezier_aabb(0.0f, 0.0f, 200.0f, 100.0f);
      if (!check(box.is_valid(), "bezier aabb valid"))
        return false;
      if (!check(box.contains(0.0f, 0.0f) && box.contains(200.0f, 100.0f), "bezier aabb contains endpoints"))
        return false;

      const f32 d_mid = distance_to_bezier(100.0f, 50.0f, 0.0f, 0.0f, 200.0f, 100.0f);
      if (!check(d_mid < 1.5f, "bezier midpoint distance near zero"))
        return false;

      const f32 d_far = distance_to_bezier(100.0f, 300.0f, 0.0f, 0.0f, 200.0f, 100.0f);
      if (!check(d_far > 200.0f, "bezier far point distance > 200"))
        return false;
      return true;
    }

    auto test_flat_bvh() -> bool
    {
      constexpr u32 N = 4096u;
      Vec<f32> xs(N), ys(N), ws(N), hs(N);
      Vec<u32> rgba(N), flags(N, 0u);

      for (u32 i = 0; i < N; ++i)
      {
        const u32 col = i % 64u;
        const u32 row = i / 64u;
        xs[i] = static_cast<f32>(col) * 200.0f;
        ys[i] = static_cast<f32>(row) * 120.0f;
        ws[i] = 160.0f;
        hs[i] = 80.0f;
        rgba[i] = pack_rgba8(80, 140, 220, 255);
      }

      constexpr u32 DELETED_MASK = 16u;
      flags[5] = DELETED_MASK;

      FlatBvh bvh;
      bvh.build_rects_filtered(Span<const f32>(xs), Span<const f32>(ys), Span<const f32>(ws), Span<const f32>(hs),
                               Span<const u32>(rgba), Span<const u32>(flags), DELETED_MASK);
      if (!check_not(bvh.empty(), "bvh non-empty"))
        return false;

      if (!check_eq(bvh.hit_test_rect(xs[5] + 40.0f, ys[5] + 40.0f, Span<const f32>(xs), Span<const f32>(ys),
                                      Span<const f32>(ws), Span<const f32>(hs), Span<const u32>(flags), DELETED_MASK),
                    INVALID_INDEX, "deleted item skipped"))
        return false;

      if (!check_eq(bvh.hit_test_rect(xs[100] + 40.0f, ys[100] + 40.0f, Span<const f32>(xs), Span<const f32>(ys),
                                      Span<const f32>(ws), Span<const f32>(hs), Span<const u32>(flags), DELETED_MASK),
                    100u, "live item hit"))
        return false;

      // Move item 100 and incrementally refit
      xs[100] = -5000.0f;
      ys[100] = -5000.0f;
      if (!check(bvh.refit_rect_item(100u, Span<const f32>(xs), Span<const f32>(ys), Span<const f32>(ws),
                                     Span<const f32>(hs), Span<const u32>(flags), DELETED_MASK),
                 "incremental refit succeeded"))
        return false;
      if (!check_eq(bvh.hit_test_rect(-4950.0f, -4950.0f, Span<const f32>(xs), Span<const f32>(ys),
                                      Span<const f32>(ws), Span<const f32>(hs), Span<const u32>(flags), DELETED_MASK),
                    100u, "moved item hit at new location"))
        return false;

      Vec<u32> vis;
      Aabb2D frustum{-10.0f, -10.0f, 500.0f, 300.0f};
      bvh.query_frustum(frustum, 1024u, vis);
      if (!check(vis.size() > 0u && vis.size() < 32u, "frustum query bounded"))
        return false;

      Vec<Cluster2D> clusters;
      Aabb2D world_frustum{-6000.0f, -6000.0f, 20000.0f, 12000.0f};
      bvh.query_lod2_clusters(world_frustum, 0.01f, 8.0f, 256u, clusters);
      if (!check(!clusters.empty() && clusters.size() <= 256u, "lod2 cluster emission bounded"))
        return false;
      return true;
    }

    // Records shaped like Card2D: rect first, then color and flags.
    struct Record
    {
      f32 x, y, w, h;
      u32 rgba;
      u32 flags;
      u32 extra[2];
    };

    auto test_flat_bvh_items() -> bool
    {
      constexpr u32 N = 3000u;
      constexpr u32 DELETED_MASK = 16u;
      Vec<Record> recs(N);
      Vec<f32> xs(N), ys(N), ws(N), hs(N);
      Vec<u32> rgba(N), flags(N);
      for (u32 i = 0; i < N; ++i)
      {
        recs[i] = Record{static_cast<f32>((i * 37u) % 1000u) * 3.0f, static_cast<f32>((i * 91u) % 700u) * 2.0f,
                         120.0f, 60.0f, pack_rgba8(static_cast<u8>(i), 90, 200, 255),
                         (i % 7u == 0u) ? DELETED_MASK : 0u, {0u, 0u}};
        xs[i] = recs[i].x;
        ys[i] = recs[i].y;
        ws[i] = recs[i].w;
        hs[i] = recs[i].h;
        rgba[i] = recs[i].rgba;
        flags[i] = recs[i].flags;
      }

      const RectItems2D items{
          .base = reinterpret_cast<const u8 *>(recs.data()),
          .stride = sizeof(Record),
          .count = N,
          .rect_offset = 0u,
          .rgba_offset = 16u,
          .flags_offset = 20u,
      };

      FlatBvh a;
      FlatBvh b;
      a.build_rects_filtered(Span<const f32>(xs), Span<const f32>(ys), Span<const f32>(ws), Span<const f32>(hs),
                             Span<const u32>(rgba), Span<const u32>(flags), DELETED_MASK);
      b.build_items(items, DELETED_MASK);
      if (!check_eq(a.bvh_node_count(), b.bvh_node_count(), "same tree size"))
        return false;
      for (u32 i = 0; i < a.indices.size(); ++i)
      {
        if (a.indices[i] != b.indices[i])
          return check(false, "same Morton order");
      }

      for (u32 probe = 0; probe < 400u; ++probe)
      {
        const f32 wx = static_cast<f32>((probe * 53u) % 3000u);
        const f32 wy = static_cast<f32>((probe * 29u) % 1400u);
        const u32 ha = a.hit_test_rect(wx, wy, Span<const f32>(xs), Span<const f32>(ys), Span<const f32>(ws),
                                       Span<const f32>(hs), Span<const u32>(flags), DELETED_MASK);
        if (ha != b.hit_test_items(wx, wy, items, DELETED_MASK))
          return check(false, "same hit-test result");
      }

      recs[10].x = -9000.0f;
      recs[10].y = -9000.0f;
      if (!check(b.refit_item(10u, items, DELETED_MASK), "strided refit succeeded"))
        return false;
      if (!check_eq(b.hit_test_items(-8950.0f, -8970.0f, items, DELETED_MASK), 10u, "moved record hit"))
        return false;

      recs[10].flags = DELETED_MASK;
      b.refit_item(10u, items, DELETED_MASK);
      if (!check_eq(b.hit_test_items(-8950.0f, -8970.0f, items, DELETED_MASK), INVALID_INDEX,
                    "deleted record skipped after refit"))
        return false;
      return true;
    }
  };

  const test::AutoRegister<IAVisSpatialTestBlock> _registered;
} // namespace
