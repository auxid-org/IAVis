// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

#include <algorithm>

import auxid;
import auxid.test;
import iavis.spatial;

using namespace au;
using namespace iavis;

AU_PROFILE(trusted, "the macros of auxid.test register tests before main");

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
      add_test("flat_bvh_finds_what_is_there", [this] { return test_flat_bvh(); });
      add_test("flat_bvh_after_changes", [this] { return test_flat_bvh_changes(); });
      add_test("flat_bvh_clusters", [this] { return test_clusters(); });
    }

    auto test_colors() -> bool
    {
      if (!check_eq(pack_rgba8(0x12, 0x34, 0x56, 0x78), 0x78563412u, "pack_rgba8 ABGR"))
        return false;
      if (!check_eq(parse_hex_color("#3b82f6").value_or(0), pack_rgba8(0x3B, 0x82, 0xF6, 0xFF), "parse 6-digit hex"))
        return false;
      if (!check_eq(parse_hex_color("#0f8").value_or(0), pack_rgba8(0x00, 0xFF, 0x88, 0xFF), "parse 3-digit hex"))
        return false;
      if (!check_eq(parse_hex_color("#11223380").value_or(0), pack_rgba8(0x11, 0x22, 0x33, 0x80), "parse 8-digit hex"))
        return false;
      if (!check(!parse_hex_color("invalid") && !parse_hex_color("#12345g") && !parse_hex_color("#1122334") &&
                     !parse_hex_color("#112233zz") && !parse_hex_color("#") && !parse_hex_color(""),
                 "what is no color"))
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
      if (!check_eq(static_cast<u32>(cam.lod_level()), static_cast<u32>(LodLevel::Full), "LOD 0"))
        return false;
      cam.zoom = 0.2f;
      if (!check_eq(static_cast<u32>(cam.lod_level()), static_cast<u32>(LodLevel::Simple), "LOD 1"))
        return false;
      cam.zoom = 0.02f;
      if (!check_eq(static_cast<u32>(cam.lod_level()), static_cast<u32>(LodLevel::Clusters), "LOD 2"))
        return false;
      return true;
    }

    auto test_bezier() -> bool
    {
      const Aabb2D box = bezier_bounds(0.0f, 0.0f, 200.0f, 100.0f);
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

    // Shaped like a card, but with other things in between.
    struct Record
    {
      u32 id{0};
      f32 x{0.0f};
      f32 y{0.0f};
      f32 w{0.0f};
      f32 h{0.0f};
      u32 flags{0};
      u32 rgba{0};
    };

    static constexpr u32 HIDDEN = 16;

    static auto items_of(Span<const Record> records) -> RectItems2D
    {
      return RectItems2D::of<&Record::x, &Record::rgba, &Record::flags>(records);
    }

    static auto make_records(u32 count) -> Vec<Record>
    {
      Vec<Record> records;
      for (u32 i = 0; i < count; ++i)
      {
        records.push_back({.id = i,
                           .x = static_cast<f32>((i * 37) % 1000) * 3.0f,
                           .y = static_cast<f32>((i * 91) % 700) * 2.0f,
                           .w = 120.0f,
                           .h = 60.0f,
                           .flags = i % 7 == 0 ? HIDDEN : 0,
                           .rgba = pack_rgba8(static_cast<u8>(i), 90, 200)});
      }
      return records;
    }

    // What the tree says is what a search through all of them says.
    auto check_against_all(const FlatBvh &bvh, const Vec<Record> &records) -> bool
    {
      const RectItems2D items = items_of(records);
      Vec<u32> found;
      for (u32 probe = 0; probe < 200; ++probe)
      {
        const f32 x = static_cast<f32>((probe * 53) % 3000);
        const f32 y = static_cast<f32>((probe * 29) % 1400);
        const Aabb2D area{x, y, x + 200.0f, y + 100.0f};
        bvh.query_into(area, 100'000, found);

        u32 topmost = INVALID_INDEX;
        for (const Record &record : records)
        {
          if (record.flags != 0)
            continue;
          const Aabb2D box = items.rect(record.id);
          if (box.contains(x, y))
            topmost = record.id;
          if (box.intersects(area) && std::ranges::find(found, record.id) == found.end())
            return check(false, "the tree misses one");
        }
        if (bvh.hit_test(x, y, items, HIDDEN) != topmost)
          return check(false, "the tree finds another one under the point");
      }
      return true;
    }

    auto test_flat_bvh() -> bool
    {
      for (const u32 count : {1u, 2u, 16u, 17u, 33u, 3000u})
      {
        const Vec<Record> records = make_records(count);
        FlatBvh bvh;
        bvh.build(items_of(records), HIDDEN);
        if (!check_against_all(bvh, records))
          return false;
      }

      // Nothing to find.
      FlatBvh bvh;
      Vec<u32> found;
      bvh.build({}, HIDDEN);
      bvh.query_into({0.0f, 0.0f, 1.0f, 1.0f}, 10, found);
      return check(bvh.empty() && found.empty() && bvh.hit_test(0.0f, 0.0f, {}, HIDDEN) == INVALID_INDEX, "no items") &&
             check(!bvh.refit(0, {}, HIDDEN), "nothing to refit");
    }

    auto test_flat_bvh_changes() -> bool
    {
      Vec<Record> records = make_records(3000);
      FlatBvh bvh;
      bvh.build(items_of(records), HIDDEN);
      for (u32 i = 0; i < 600; i += 3)
      {
        records[i].x += 500.0f;
        records[i].y = 1300.0f - records[i].y;
        if (i % 2 == 0)
          records[i].flags = HIDDEN;
        const bool was_there = i % 7 != 0;
        if (!check_eq(bvh.refit(i, items_of(records), HIDDEN), was_there, "only what is in the tree"))
          return false;
      }
      return check_against_all(bvh, records);
    }

    auto test_clusters() -> bool
    {
      const Vec<Record> records = make_records(3000);
      const RectItems2D items = items_of(records);
      FlatBvh bvh;
      bvh.build(items, HIDDEN);
      u32 visible_count = 0;
      for (const Record &record : records)
        visible_count += record.flags == 0 ? 1 : 0;

      const Aabb2D everywhere{-1e6f, -1e6f, 1e6f, 1e6f};
      Vec<Cluster2D> clusters;
      for (const u32 most : {1u, 2u, 3u, 10u, 100u, 10'000u})
      {
        bvh.clusters_into(everywhere, 0.01f, 0.0f, most, clusters);
        u32 count = 0;
        for (const Cluster2D &cluster : clusters)
          count += cluster.item_count;
        if (!check(clusters.size() <= most, "not more than wanted") || !check_eq(count, visible_count, "none is lost"))
          return false;
      }
      return true;
    }
  };

  const test::AutoRegister<IAVisSpatialTestBlock> _registered;
} // namespace
