// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file iavis-spatial.cppm
 * @brief 2D spatial primitives, precision f64 Camera2D, color packing, Bezier geometry, and Morton FlatBvh.
 * @module iavis.spatial
 */

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

export module iavis.spatial;

export import auxid;

export namespace iavis
{
  using au::f32;
  using au::f64;
  using au::i32;
  using au::u16;
  using au::u32;
  using au::u64;
  using au::u8;
  using au::usize;

  inline constexpr u32 INVALID_INDEX = 0xFFFF'FFFFu;

  inline constexpr f32 DEFAULT_BEZIER_CURVATURE = 0.5f;
  inline constexpr f32 DEFAULT_BEZIER_MIN_DX = 40.0f;

  // Packs R, G, B, A (0..255) into a little-endian ABGR u32 (fast unpack in WGSL & GLSL).
  [[nodiscard]] constexpr auto pack_rgba8(u8 r, u8 g, u8 b, u8 a = 255u) noexcept -> u32
  {
    return static_cast<u32>(r) | (static_cast<u32>(g) << 8u) | (static_cast<u32>(b) << 16u) |
           (static_cast<u32>(a) << 24u);
  }

  [[nodiscard]] constexpr auto parse_hex_digit(char c) noexcept -> i32
  {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
      return 10 + (c - 'A');
    return -1;
  }

  // Parses "#RRGGBB", "#RRGGBBAA", or "#RGB" into packed RGBA8. Falls back to #555555.
  [[nodiscard]] constexpr auto parse_hex_color(au::StringView sv) noexcept -> u32
  {
    if (!sv.empty() && sv[0] == '#')
      sv = au::StringView(sv.data() + 1, sv.size() - 1);

    if (sv.size() == 6 || sv.size() == 8)
    {
      const i32 r0 = parse_hex_digit(sv[0]);
      const i32 r1 = parse_hex_digit(sv[1]);
      const i32 g0 = parse_hex_digit(sv[2]);
      const i32 g1 = parse_hex_digit(sv[3]);
      const i32 b0 = parse_hex_digit(sv[4]);
      const i32 b1 = parse_hex_digit(sv[5]);
      if (r0 >= 0 && r1 >= 0 && g0 >= 0 && g1 >= 0 && b0 >= 0 && b1 >= 0)
      {
        u8 a = 255u;
        if (sv.size() == 8)
        {
          const i32 a0 = parse_hex_digit(sv[6]);
          const i32 a1 = parse_hex_digit(sv[7]);
          if (a0 >= 0 && a1 >= 0)
            a = static_cast<u8>((a0 << 4) | a1);
        }
        return pack_rgba8(static_cast<u8>((r0 << 4) | r1), static_cast<u8>((g0 << 4) | g1),
                          static_cast<u8>((b0 << 4) | b1), a);
      }
    }
    else if (sv.size() == 3)
    {
      const i32 r = parse_hex_digit(sv[0]);
      const i32 g = parse_hex_digit(sv[1]);
      const i32 b = parse_hex_digit(sv[2]);
      if (r >= 0 && g >= 0 && b >= 0)
      {
        return pack_rgba8(static_cast<u8>((r << 4) | r), static_cast<u8>((g << 4) | g), static_cast<u8>((b << 4) | b),
                          255u);
      }
    }
    return pack_rgba8(0x55, 0x55, 0x55, 0xFF);
  }

  enum class LodLevel : u32
  {
    Lod0_Full = 0,    // Full SDF cards, markers, SDF text, smooth 24-seg Beziers
    Lod1_Mid = 1,     // Fast flat colored rects, no text/markers, straight/low-seg Beziers
    Lod2_Cluster = 2, // Aggregated BVH clusters / density heatmap
  };

  struct Aabb2D
  {
    f32 min_x = 1e30f;
    f32 min_y = 1e30f;
    f32 max_x = -1e30f;
    f32 max_y = -1e30f;

    [[nodiscard]] constexpr auto is_valid() const noexcept -> bool
    {
      return min_x <= max_x && min_y <= max_y;
    }

    [[nodiscard]] constexpr auto width() const noexcept -> f32
    {
      return max_x - min_x;
    }

    [[nodiscard]] constexpr auto height() const noexcept -> f32
    {
      return max_y - min_y;
    }

    [[nodiscard]] constexpr auto center_x() const noexcept -> f32
    {
      return 0.5f * (min_x + max_x);
    }

    [[nodiscard]] constexpr auto center_y() const noexcept -> f32
    {
      return 0.5f * (min_y + max_y);
    }

    constexpr auto expand(f32 x0, f32 y0, f32 x1, f32 y1) noexcept -> void
    {
      min_x = std::min(min_x, x0);
      min_y = std::min(min_y, y0);
      max_x = std::max(max_x, x1);
      max_y = std::max(max_y, y1);
    }

    constexpr auto expand(const Aabb2D &o) noexcept -> void
    {
      min_x = std::min(min_x, o.min_x);
      min_y = std::min(min_y, o.min_y);
      max_x = std::max(max_x, o.max_x);
      max_y = std::max(max_y, o.max_y);
    }

    [[nodiscard]] constexpr auto intersects(const Aabb2D &o) const noexcept -> bool
    {
      return min_x <= o.max_x && max_x >= o.min_x && min_y <= o.max_y && max_y >= o.min_y;
    }

    [[nodiscard]] constexpr auto contains(f32 px, f32 py) const noexcept -> bool
    {
      return px >= min_x && px <= max_x && py >= min_y && py <= max_y;
    }
  };

  // Compute tight AABB of a horizontal-tangent cubic Bezier curve.
  [[nodiscard]] inline auto compute_bezier_aabb(f32 x0, f32 y0, f32 x1, f32 y1,
                                                f32 curvature = DEFAULT_BEZIER_CURVATURE,
                                                f32 min_dx = DEFAULT_BEZIER_MIN_DX) noexcept -> Aabb2D
  {
    const f32 dx = std::max(std::fabs(x1 - x0) * curvature, min_dx);
    const f32 cx1 = x0 + dx;
    const f32 cx2 = x1 - dx;
    Aabb2D box{};
    box.min_x = std::min({x0, x1, cx1, cx2}) - 4.0f;
    box.max_x = std::max({x0, x1, cx1, cx2}) + 4.0f;
    box.min_y = std::min(y0, y1) - 4.0f;
    box.max_y = std::max(y0, y1) + 4.0f;
    return box;
  }

  // Point-to-cubic-Bezier distance via 20-segment polyline projection.
  [[nodiscard]] inline auto distance_to_bezier(f32 px, f32 py, f32 x0, f32 y0, f32 x1, f32 y1,
                                               f32 curvature = DEFAULT_BEZIER_CURVATURE,
                                               f32 min_dx = DEFAULT_BEZIER_MIN_DX) noexcept -> f32
  {
    const f32 dx = std::max(std::fabs(x1 - x0) * curvature, min_dx);
    const f32 cx1 = x0 + dx;
    const f32 cy1 = y0;
    const f32 cx2 = x1 - dx;
    const f32 cy2 = y1;

    f32 min_dist_sq = 1e30f;
    f32 prev_x = x0;
    f32 prev_y = y0;
    constexpr u32 STEPS = 20u;
    for (u32 i = 1u; i <= STEPS; ++i)
    {
      const f32 t = static_cast<f32>(i) / static_cast<f32>(STEPS);
      const f32 mt = 1.0f - t;
      const f32 mt2 = mt * mt;
      const f32 t2 = t * t;
      const f32 cur_x = (mt2 * mt) * x0 + (3.0f * mt2 * t) * cx1 + (3.0f * mt * t2) * cx2 + (t2 * t) * x1;
      const f32 cur_y = (mt2 * mt) * y0 + (3.0f * mt2 * t) * cy1 + (3.0f * mt * t2) * cy2 + (t2 * t) * y1;

      const f32 sx = cur_x - prev_x;
      const f32 sy = cur_y - prev_y;
      const f32 len_sq = sx * sx + sy * sy;
      f32 u = 0.0f;
      if (len_sq > 1e-6f)
        u = std::clamp(((px - prev_x) * sx + (py - prev_y) * sy) / len_sq, 0.0f, 1.0f);
      const f32 qx = prev_x + u * sx;
      const f32 qy = prev_y + u * sy;
      const f32 ddx = px - qx;
      const f32 ddy = py - qy;
      const f32 dsq = ddx * ddx + ddy * ddy;
      if (dsq < min_dist_sq)
        min_dist_sq = dsq;

      prev_x = cur_x;
      prev_y = cur_y;
    }
    return std::sqrt(min_dist_sq);
  }

  // 32-byte GPU-aligned LOD 2 BVH cluster / density heatmap block.
  struct alignas(16) Cluster2D
  {
    f32 min_x;
    f32 min_y;
    f32 max_x;
    f32 max_y;
    u32 avg_rgba;
    u32 item_count;
    f32 density; // normalized [0.08..1.0]
    u32 pad;
  };
  static_assert(sizeof(Cluster2D) == 32);

  // Precision 2D Camera with f64 origin (jitter-free even at +/- 1e7 world units).
  struct Camera2D
  {
    f64 origin_x = 0.0;
    f64 origin_y = 0.0;
    f32 zoom = 1.0f;
    f32 viewport_w = 1280.0f;
    f32 viewport_h = 720.0f;
    f32 dpr = 1.0f;

    static constexpr f32 MIN_ZOOM = 0.0005f;
    static constexpr f32 MAX_ZOOM = 6.0f;

    auto set_viewport(f32 css_w, f32 css_h, f32 device_pixel_ratio) noexcept -> void
    {
      viewport_w = std::max(1.0f, css_w);
      viewport_h = std::max(1.0f, css_h);
      dpr = std::max(0.5f, device_pixel_ratio);
    }

    auto pan_screen_delta(f32 dx_css, f32 dy_css) noexcept -> void
    {
      origin_x -= static_cast<f64>(dx_css) / static_cast<f64>(zoom);
      origin_y -= static_cast<f64>(dy_css) / static_cast<f64>(zoom);
    }

    auto zoom_at_screen(f32 screen_x, f32 screen_y, f32 zoom_factor) noexcept -> void
    {
      const f64 wx = origin_x + static_cast<f64>(screen_x) / static_cast<f64>(zoom);
      const f64 wy = origin_y + static_cast<f64>(screen_y) / static_cast<f64>(zoom);
      zoom = std::clamp(zoom * zoom_factor, MIN_ZOOM, MAX_ZOOM);
      origin_x = wx - static_cast<f64>(screen_x) / static_cast<f64>(zoom);
      origin_y = wy - static_cast<f64>(screen_y) / static_cast<f64>(zoom);
    }

    auto fit_bounds(const Aabb2D &bounds, f32 padding_px = 48.0f) noexcept -> void
    {
      if (!bounds.is_valid())
        return;
      const f32 bw = std::max(1.0f, bounds.width());
      const f32 bh = std::max(1.0f, bounds.height());
      const f32 avail_w = std::max(64.0f, viewport_w - 2.0f * padding_px);
      const f32 avail_h = std::max(64.0f, viewport_h - 2.0f * padding_px);
      zoom = std::clamp(std::min(avail_w / bw, avail_h / bh), MIN_ZOOM, MAX_ZOOM);
      const f64 cx = 0.5 * (static_cast<f64>(bounds.min_x) + static_cast<f64>(bounds.max_x));
      const f64 cy = 0.5 * (static_cast<f64>(bounds.min_y) + static_cast<f64>(bounds.max_y));
      origin_x = cx - 0.5 * static_cast<f64>(viewport_w) / static_cast<f64>(zoom);
      origin_y = cy - 0.5 * static_cast<f64>(viewport_h) / static_cast<f64>(zoom);
    }

    [[nodiscard]] auto screen_to_world_x(f32 sx) const noexcept -> f32
    {
      return static_cast<f32>(origin_x + static_cast<f64>(sx) / static_cast<f64>(zoom));
    }

    [[nodiscard]] auto screen_to_world_y(f32 sy) const noexcept -> f32
    {
      return static_cast<f32>(origin_y + static_cast<f64>(sy) / static_cast<f64>(zoom));
    }

    [[nodiscard]] auto world_to_screen_x(f32 wx) const noexcept -> f32
    {
      return static_cast<f32>((static_cast<f64>(wx) - origin_x) * static_cast<f64>(zoom));
    }

    [[nodiscard]] auto world_to_screen_y(f32 wy) const noexcept -> f32
    {
      return static_cast<f32>((static_cast<f64>(wy) - origin_y) * static_cast<f64>(zoom));
    }

    [[nodiscard]] auto visible_bounds(f32 margin_world = 0.0f) const noexcept -> Aabb2D
    {
      Aabb2D b{};
      b.min_x = static_cast<f32>(origin_x) - margin_world;
      b.min_y = static_cast<f32>(origin_y) - margin_world;
      b.max_x = static_cast<f32>(origin_x + static_cast<f64>(viewport_w) / static_cast<f64>(zoom)) + margin_world;
      b.max_y = static_cast<f32>(origin_y + static_cast<f64>(viewport_h) / static_cast<f64>(zoom)) + margin_world;
      return b;
    }

    [[nodiscard]] auto compute_lod(f32 lod0_min_zoom = 0.35f, f32 lod1_min_zoom = 0.07f) const noexcept -> LodLevel
    {
      if (zoom >= lod0_min_zoom)
        return LodLevel::Lod0_Full;
      if (zoom >= lod1_min_zoom)
        return LodLevel::Lod1_Mid;
      return LodLevel::Lod2_Cluster;
    }
  };

  // Cache-friendly 32-byte flat BVH node.
  struct alignas(32) BvhNode
  {
    f32 min_x;
    f32 min_y;
    f32 max_x;
    f32 max_y;
    u32 first_or_left;
    u32 count;       // 0 for internal node, >0 for leaf
    u32 avg_rgba;    // aggregated color for LOD 2 cluster rendering
    u32 total_items; // total live items in this subtree
  };
  static_assert(sizeof(BvhNode) == 32);

  // Read-only strided view of rectangles stored inside an array of records (for example Card2D),
  // so a FlatBvh can index render records directly instead of separate x/y/w/h columns.
  // Each record holds four consecutive f32 (x, y, w, h) at `rect_offset`, a u32 color at
  // `rgba_offset` and a u32 flags word at `flags_offset`.
  struct RectItems2D
  {
    const u8 *base = nullptr;
    usize stride = 0;
    u32 count = 0;
    u32 rect_offset = 0;
    u32 rgba_offset = 0;
    u32 flags_offset = 0;

    [[nodiscard]] auto rect(u32 i) const noexcept -> Aabb2D
    {
      f32 v[4];
      // SAFETY: callers pass i < count; the view covers count * stride bytes of records.
      AU_UNSAFE std::memcpy(v, base + static_cast<usize>(i) * stride + rect_offset, sizeof(v));
      return Aabb2D{v[0], v[1], v[0] + v[2], v[1] + v[3]};
    }

    [[nodiscard]] auto rgba(u32 i) const noexcept -> u32
    {
      return read_u32(i, rgba_offset);
    }

    [[nodiscard]] auto flags(u32 i) const noexcept -> u32
    {
      return read_u32(i, flags_offset);
    }

private:
    [[nodiscard]] auto read_u32(u32 i, u32 offset) const noexcept -> u32
    {
      u32 v = 0;
      // SAFETY: see rect().
      AU_UNSAFE std::memcpy(&v, base + static_cast<usize>(i) * stride + offset, sizeof(v));
      return v;
    }
  };

  // Flat Morton-ordered LBVH2 with 16-item leaves:
  //   - O(N) build via 4-pass 8-bit LSD radix sort on 32-bit Z-order Morton codes
  //   - O(log N + K) frustum queries and O(log N) mouse point hit-testing
  //   - O(log N) incremental bottom-up AABB refitting on item move/delete
  //   - Built-in bounded LOD 2 cluster emission
  class FlatBvh
  {
public:
    static constexpr u32 LEAF_CAPACITY = 16u;

    au::Vec<BvhNode> nodes;
    au::Vec<u32> indices;      // leaf primitive indices in Morton order
    au::Vec<u32> node_parent;  // parent index per BVH node (INVALID_INDEX for root)
    au::Vec<u32> item_to_leaf; // maps item_idx -> leaf BVH node index for O(log N) refit

    auto clear() -> void;

    auto build_rects(au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w, au::Span<const f32> h,
                     au::Span<const u32> rgba) -> void;

    auto build_rects_filtered(au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                              au::Span<const f32> h, au::Span<const u32> rgba, au::Span<const u32> flags,
                              u32 deleted_mask) -> void;

    auto build_aabbs(au::Span<const Aabb2D> boxes, au::Span<const u32> rgba) -> void;

    auto refit_rect_item(u32 item_idx, au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                         au::Span<const f32> h, au::Span<const u32> flags, u32 deleted_mask) -> bool;

    // Same as build_rects_filtered / refit_rect_item / hit_test_rect, reading from a strided view.
    auto build_items(const RectItems2D &items, u32 deleted_mask) -> void;
    auto refit_item(u32 item_idx, const RectItems2D &items, u32 deleted_mask) -> bool;
    [[nodiscard]] auto hit_test_items(f32 wx, f32 wy, const RectItems2D &items, u32 deleted_mask) const -> u32;

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return nodes.empty();
    }

    [[nodiscard]] auto bvh_node_count() const noexcept -> u32
    {
      return static_cast<u32>(nodes.size());
    }

    auto query_frustum(const Aabb2D &frustum, u32 max_items, au::Vec<u32> &out_items) const -> void;

    auto query_lod2_clusters(const Aabb2D &frustum, f32 zoom, f32 cluster_px_threshold, u32 max_clusters,
                             au::Vec<Cluster2D> &out_clusters, f32 ref_item_area = 16000.0f) const -> void;

    [[nodiscard]] auto hit_test_rect(f32 wx, f32 wy, au::Span<const f32> x, au::Span<const f32> y,
                                     au::Span<const f32> w, au::Span<const f32> h) const -> u32;

    [[nodiscard]] auto hit_test_rect(f32 wx, f32 wy, au::Span<const f32> x, au::Span<const f32> y,
                                     au::Span<const f32> w, au::Span<const f32> h, au::Span<const u32> flags,
                                     u32 deleted_mask) const -> u32;

    [[nodiscard]] auto memory_bytes() const noexcept -> usize
    {
      return nodes.capacity() * sizeof(BvhNode) + indices.capacity() * sizeof(u32) +
             node_parent.capacity() * sizeof(u32) + item_to_leaf.capacity() * sizeof(u32);
    }

private:
    struct MortonEntry
    {
      u32 code;
      u32 index;
    };

    static auto radix_sort_morton(au::Vec<MortonEntry> &items, au::Vec<MortonEntry> &scratch) -> void;

    template<typename GetAabbFn, typename GetColorFn>
    auto build_from_sorted(u32 count, GetAabbFn &&get_aabb, GetColorFn &&get_color) -> void;

    template<typename GetAabbFn, typename GetColorFn, typename IsLiveFn>
    auto build_filtered(u32 total, GetAabbFn &&get_aabb, GetColorFn &&get_color, IsLiveFn &&is_live) -> void;

    template<typename GetAabbFn, typename IsLiveFn>
    auto refit_leaf_of(u32 item_idx, GetAabbFn &&get_aabb, IsLiveFn &&is_live) -> bool;

    template<typename GetAabbFn, typename IsLiveFn>
    [[nodiscard]] auto hit_test_impl(f32 wx, f32 wy, GetAabbFn &&get_aabb, IsLiveFn &&is_live) const -> u32;
  };
} // namespace iavis
