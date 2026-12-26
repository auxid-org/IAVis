// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Geometry for 2D scenes: the camera, boxes, curves, colors, and a tree that finds rectangles.

module;

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

export module iavis.spatial;

export import auxid;

export namespace iavis
{
  using namespace au;

  inline constexpr u32 INVALID_INDEX = 0xFFFF'FFFFu;

  inline constexpr f32 DEFAULT_BEZIER_CURVATURE = 0.5f;
  inline constexpr f32 DEFAULT_BEZIER_MIN_DX = 40.0f;

  // Packs R, G, B, A (0..255) into a little-endian ABGR u32 (fast unpack in WGSL & GLSL).
  [[nodiscard]] constexpr auto pack_rgba8(u8 r, u8 g, u8 b, u8 a = 255u) -> u32
  {
    return static_cast<u32>(r) | (static_cast<u32>(g) << 8u) | (static_cast<u32>(b) << 16u) |
           (static_cast<u32>(a) << 24u);
  }

  [[nodiscard]] constexpr auto parse_hex_digit(char c) -> i32
  {
    AU_EXAMPLE(parse_hex_digit('7') == 7);
    AU_EXAMPLE(parse_hex_digit('c') == 12);
    AU_EXAMPLE(parse_hex_digit('F') == 15);
    AU_EXAMPLE(parse_hex_digit('g') == -1);
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
      return 10 + (c - 'A');
    return -1;
  }

  // "#RRGGBB", "#RRGGBBAA" or "#RGB", also without the "#". Nothing if it is none of them.
  [[nodiscard]] constexpr auto parse_hex_color(StringView text) -> Option<u32>
  {
    AU_EXAMPLE(parse_hex_color("#FF8000").value_or(0) == pack_rgba8(255, 128, 0));
    AU_EXAMPLE(parse_hex_color("ff800040").value_or(0) == pack_rgba8(255, 128, 0, 64));
    AU_EXAMPLE(parse_hex_color("#f80").value_or(0) == pack_rgba8(255, 136, 0));
    AU_EXAMPLE(!parse_hex_color("#ff80").has_value());
    AU_EXAMPLE(!parse_hex_color("#ggg").has_value());
    if (!text.empty() && text[0] == '#')
      text = text.substr(1);
    const bool is_short = text.size() == 3;
    if (!is_short && text.size() != 6 && text.size() != 8)
      return nullopt;

    u8 channels[4]{0, 0, 0, 255};
    const usize digits = is_short ? 1 : 2;
    for (usize i = 0; i < text.size() / digits; ++i)
    {
      const i32 high = parse_hex_digit(text[i * digits]);
      const i32 low = parse_hex_digit(text[i * digits + digits - 1]);
      if (high < 0 || low < 0)
        return nullopt;
      channels[i] = static_cast<u8>(high * 16 + low);
    }
    return pack_rgba8(channels[0], channels[1], channels[2], channels[3]);
  }

  // How much of a scene is drawn. The shaders know the numbers.
  enum class LodLevel : u32
  {
    // Cards with markers and text.
    Full = 0,
    // Flat rectangles, and connectors of few pieces.
    Simple = 1,
    // Only the clusters of a FlatBvh.
    Clusters = 2,
  };

  struct Aabb2D
  {
    f32 min_x = 1e30f;
    f32 min_y = 1e30f;
    f32 max_x = -1e30f;
    f32 max_y = -1e30f;

    [[nodiscard]] constexpr auto is_valid() const -> bool
    {
      return min_x <= max_x && min_y <= max_y;
    }

    [[nodiscard]] constexpr auto width() const -> f32
    {
      return max_x - min_x;
    }

    [[nodiscard]] constexpr auto height() const -> f32
    {
      return max_y - min_y;
    }

    [[nodiscard]] constexpr auto center_x() const -> f32
    {
      return 0.5f * (min_x + max_x);
    }

    [[nodiscard]] constexpr auto center_y() const -> f32
    {
      return 0.5f * (min_y + max_y);
    }

    constexpr auto expand(f32 x0, f32 y0, f32 x1, f32 y1) -> void
    {
      min_x = std::min(min_x, x0);
      min_y = std::min(min_y, y0);
      max_x = std::max(max_x, x1);
      max_y = std::max(max_y, y1);
    }

    constexpr auto expand(const Aabb2D &o) -> void
    {
      min_x = std::min(min_x, o.min_x);
      min_y = std::min(min_y, o.min_y);
      max_x = std::max(max_x, o.max_x);
      max_y = std::max(max_y, o.max_y);
    }

    [[nodiscard]] constexpr auto intersects(const Aabb2D &o) const -> bool
    {
      return min_x <= o.max_x && max_x >= o.min_x && min_y <= o.max_y && max_y >= o.min_y;
    }

    [[nodiscard]] constexpr auto contains(f32 px, f32 py) const -> bool
    {
      return px >= min_x && px <= max_x && py >= min_y && py <= max_y;
    }
  };

  // Compute tight AABB of a horizontal-tangent cubic Bezier curve.
  [[nodiscard]] inline auto bezier_bounds(f32 x0, f32 y0, f32 x1, f32 y1,
                                                f32 curvature = DEFAULT_BEZIER_CURVATURE,
                                                f32 min_dx = DEFAULT_BEZIER_MIN_DX) -> Aabb2D
  {
    const f32 dx = std::max(std::fabs(x1 - x0) * curvature, min_dx);
    const f32 cx1 = x0 + dx;
    const f32 cx2 = x1 - dx;
    Aabb2D box{};
    box.min_x = std::min(std::min(x0, x1), std::min(cx1, cx2)) - 4.0f;
    box.max_x = std::max(std::max(x0, x1), std::max(cx1, cx2)) + 4.0f;
    box.min_y = std::min(y0, y1) - 4.0f;
    box.max_y = std::max(y0, y1) + 4.0f;
    return box;
  }

  // Point-to-cubic-Bezier distance via 20-segment polyline projection.
  [[nodiscard]] inline auto distance_to_bezier(f32 px, f32 py, f32 x0, f32 y0, f32 x1, f32 y1,
                                               f32 curvature = DEFAULT_BEZIER_CURVATURE,
                                               f32 min_dx = DEFAULT_BEZIER_MIN_DX) -> f32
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
    f32 min_x{0.0f};
    f32 min_y{0.0f};
    f32 max_x{0.0f};
    f32 max_y{0.0f};
    u32 avg_rgba{0};
    u32 item_count{0};
    // From 0.08 to 1.
    f32 density{0.0f};
    u32 pad{0};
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

    auto set_viewport(f32 css_w, f32 css_h, f32 device_pixel_ratio) -> void
    {
      viewport_w = std::max(1.0f, css_w);
      viewport_h = std::max(1.0f, css_h);
      dpr = std::max(0.5f, device_pixel_ratio);
    }

    auto pan_screen_delta(f32 dx_css, f32 dy_css) -> void
    {
      origin_x -= static_cast<f64>(dx_css) / static_cast<f64>(zoom);
      origin_y -= static_cast<f64>(dy_css) / static_cast<f64>(zoom);
    }

    auto zoom_at_screen(f32 screen_x, f32 screen_y, f32 zoom_factor) -> void
    {
      const f64 wx = origin_x + static_cast<f64>(screen_x) / static_cast<f64>(zoom);
      const f64 wy = origin_y + static_cast<f64>(screen_y) / static_cast<f64>(zoom);
      zoom = std::clamp(zoom * zoom_factor, MIN_ZOOM, MAX_ZOOM);
      origin_x = wx - static_cast<f64>(screen_x) / static_cast<f64>(zoom);
      origin_y = wy - static_cast<f64>(screen_y) / static_cast<f64>(zoom);
    }

    auto fit_bounds(const Aabb2D &bounds, f32 padding_px = 48.0f) -> void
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

    [[nodiscard]] auto screen_to_world_x(f32 sx) const -> f32
    {
      return static_cast<f32>(origin_x + static_cast<f64>(sx) / static_cast<f64>(zoom));
    }

    [[nodiscard]] auto screen_to_world_y(f32 sy) const -> f32
    {
      return static_cast<f32>(origin_y + static_cast<f64>(sy) / static_cast<f64>(zoom));
    }

    [[nodiscard]] auto world_to_screen_x(f32 wx) const -> f32
    {
      return static_cast<f32>((static_cast<f64>(wx) - origin_x) * static_cast<f64>(zoom));
    }

    [[nodiscard]] auto world_to_screen_y(f32 wy) const -> f32
    {
      return static_cast<f32>((static_cast<f64>(wy) - origin_y) * static_cast<f64>(zoom));
    }

    [[nodiscard]] auto visible_bounds(f32 margin_world = 0.0f) const -> Aabb2D
    {
      Aabb2D b{};
      b.min_x = static_cast<f32>(origin_x) - margin_world;
      b.min_y = static_cast<f32>(origin_y) - margin_world;
      b.max_x = static_cast<f32>(origin_x + static_cast<f64>(viewport_w) / static_cast<f64>(zoom)) + margin_world;
      b.max_y = static_cast<f32>(origin_y + static_cast<f64>(viewport_h) / static_cast<f64>(zoom)) + margin_world;
      return b;
    }

    [[nodiscard]] auto lod_level(f32 full_from_zoom = 0.35f, f32 simple_from_zoom = 0.07f) const -> LodLevel
    {
      if (zoom >= full_from_zoom)
        return LodLevel::Full;
      if (zoom >= simple_from_zoom)
        return LodLevel::Simple;
      return LodLevel::Clusters;
    }
  };

  // Cache-friendly 32-byte flat BVH node.
  struct alignas(32) BvhNode
  {
    f32 min_x{0.0f};
    f32 min_y{0.0f};
    f32 max_x{0.0f};
    f32 max_y{0.0f};
    // Of a leaf, the first of its items in the list. Otherwise the left child, and the right one is next to it.
    u32 first_or_left{0};
    // How many items a leaf has. 0 if it is not a leaf.
    u32 count{0};
    u32 avg_rgba{0};
    // How many are visible in it and in everything below.
    u32 total_items{0};
  };
  static_assert(sizeof(BvhNode) == 32);

  // Rectangles, colors and flags inside of records, such as cards, so that a tree needs no copies of them.
  class AU_LIFETIME(a) RectItems2D
  {
public:
    RectItems2D() = default;

    // For example RectItems2D::of<&Card2D::x, &Card2D::header_rgba, &Card2D::flags>(cards). `x` is the first of four
    // numbers in a record: x, y, width and height.
    template<auto x, auto rgba, auto flags, typename Record>
      requires(std::is_standard_layout_v<Record> && std::is_trivially_copyable_v<Record> &&
               std::is_same_v<decltype(x), f32 Record::*> && std::is_same_v<decltype(rgba), u32 Record::*> &&
               std::is_same_v<decltype(flags), u32 Record::*>)
    [[nodiscard]] static auto of(Span<const Record> AU_IN(b) records) -> RectItems2D AU_IN(b)
    {
      RectItems2D items;
      AU_TRUSTED("the records are there as long as this, and all three are members of them")
      {
        if (records.empty())
          return items;
        const Record &first = records[0];
        items.m_base = reinterpret_cast<const u8 *>(&first);
        items.m_stride = sizeof(Record);
        items.m_count = static_cast<u32>(records.size());
        items.m_rect_offset = static_cast<usize>(reinterpret_cast<const u8 *>(&(first.*x)) - items.m_base);
        items.m_rgba_offset = static_cast<usize>(reinterpret_cast<const u8 *>(&(first.*rgba)) - items.m_base);
        items.m_flags_offset = static_cast<usize>(reinterpret_cast<const u8 *>(&(first.*flags)) - items.m_base);
        if (items.m_rect_offset + 4 * sizeof(f32) > items.m_stride)
          panic("a record needs three more numbers after x");
      }
      return items;
    }

    [[nodiscard]] auto count() const -> u32
    {
      return m_count;
    }

    [[nodiscard]] auto rect(u32 index) const -> Aabb2D
    {
      const auto v = read<Rect>(index, m_rect_offset);
      return {v.x, v.y, v.x + v.w, v.y + v.h};
    }

    [[nodiscard]] auto rgba(u32 index) const -> u32
    {
      return read<u32>(index, m_rgba_offset);
    }

    [[nodiscard]] auto flags(u32 index) const -> u32
    {
      return read<u32>(index, m_flags_offset);
    }

private:
    struct Rect
    {
      f32 x{0.0f};
      f32 y{0.0f};
      f32 w{0.0f};
      f32 h{0.0f};
    };

    template<typename T> [[nodiscard]] auto read(u32 index, usize offset) const -> T
    {
      if (index >= m_count)
        panic("there is no such rectangle");
      T value{};
      // SAFETY: the record is there, and the constructor checked that the value is inside of it.
      AU_UNSAFE std::memcpy(&value, m_base + index * m_stride + offset, sizeof(T));
      return value;
    }

    const u8 *AU_IN(a) m_base{nullptr};
    usize m_stride{0};
    u32 m_count{0};
    usize m_rect_offset{0};
    usize m_rgba_offset{0};
    usize m_flags_offset{0};
  };

  // A tree of rectangles, which finds those in an area or under a point without looking at all of them.
  //
  // It is built from scratch in linear time, and moving or hiding one rectangle only changes the boxes above it. The
  // rectangles stay where they are: every function gets them again, because they can move in memory in between.
  class FlatBvh
  {
public:
    static constexpr u32 LEAF_CAPACITY = 16;

    // Plain lists, so that a tree can be saved and loaded.
    Vec<BvhNode> nodes;
    // What is in the leaves.
    Vec<u32> indices;
    // INVALID_INDEX for the root.
    Vec<u32> node_parent;
    // INVALID_INDEX for what is not in the tree.
    Vec<u32> item_to_leaf;

    auto clear() -> void;

    // Leaves out what has one of the bits of `hidden_mask` in its flags.
    auto build(const RectItems2D &items, u32 hidden_mask) -> void;
    // After a rectangle was moved, hidden or shown again. False if it is not in the tree.
    auto refit(u32 item, const RectItems2D &items, u32 hidden_mask) -> bool;

    [[nodiscard]] auto empty() const -> bool
    {
      return nodes.empty();
    }

    // Replaces what is in `out`. Goes by the boxes of the leaves, so there can be some that are just outside.
    auto query_into(const Aabb2D &area, u32 max_count, Vec<u32> &out) const -> void;

    // Replaces what is in `out` with parts of the tree that are not bigger than `max_pixels` on the screen, or are
    // leaves. `item_area` is what one item takes, and decides how dense a cluster looks.
    auto clusters_into(const Aabb2D &area, f32 zoom, f32 max_pixels, u32 max_count, Vec<Cluster2D> &out,
                       f32 item_area = 16000.0f) const -> void;

    // The one with the highest index under the point, or INVALID_INDEX.
    [[nodiscard]] auto hit_test(f32 x, f32 y, const RectItems2D &items, u32 hidden_mask) const -> u32;

    [[nodiscard]] auto memory_size() const -> usize
    {
      return nodes.capacity() * sizeof(BvhNode) +
             (indices.capacity() + node_parent.capacity() + item_to_leaf.capacity()) * sizeof(u32);
    }

private:
    auto build_nodes(const RectItems2D &items) -> void;
    auto fill_leaf(u32 node, const RectItems2D &items) -> void;
    auto merge_children(u32 node) -> void;
  };
} // namespace iavis
