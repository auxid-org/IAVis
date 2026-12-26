// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// The tree of rectangles. It is built over the rectangles in the order of a Z-shaped curve, so neighbors on the screen
// are neighbors in the list, and halving the list again and again gives small boxes.

module;

#include <algorithm>
#include <array>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

module iavis.spatial;

namespace iavis
{
  namespace
  {
    constexpr auto expand_bits_16(u32 v) -> u32
    {
      v &= 0xFFFFu;
      v = (v | (v << 8u)) & 0x00FF00FFu;
      v = (v | (v << 4u)) & 0x0F0F0F0Fu;
      v = (v | (v << 2u)) & 0x33333333u;
      v = (v | (v << 1u)) & 0x55555555u;
      return v;
    }

    constexpr auto morton2d(f32 nx, f32 ny) -> u32
    {
      const f32 cx = std::clamp(nx, 0.0f, 1.0f);
      const f32 cy = std::clamp(ny, 0.0f, 1.0f);
      const u32 ix = static_cast<u32>(cx * 65535.0f);
      const u32 iy = static_cast<u32>(cy * 65535.0f);
      return expand_bits_16(ix) | (expand_bits_16(iy) << 1u);
    }

    constexpr auto blend_rgba_weighted(u32 c0, u32 w0, u32 c1, u32 w1) -> u32
    {
      const u64 tot = static_cast<u64>(w0) + static_cast<u64>(w1);
      if (tot == 0)
        return c0;
      const u64 r = ((c0 & 0xFFu) * w0 + (c1 & 0xFFu) * w1) / tot;
      const u64 g = (((c0 >> 8u) & 0xFFu) * w0 + ((c1 >> 8u) & 0xFFu) * w1) / tot;
      const u64 b = (((c0 >> 16u) & 0xFFu) * w0 + ((c1 >> 16u) & 0xFFu) * w1) / tot;
      return pack_rgba8(static_cast<u8>(r), static_cast<u8>(g), static_cast<u8>(b), 255u);
    }

    // How far a point is between two others, from 0 to 1.
    constexpr auto fraction_of(f32 value, f32 from, f32 length) -> f32
    {
      return length > 1e-5f ? (value - from) / length : 0.0f;
    }

    // Where an item is on the curve.
    struct MortonEntry
    {
      u32 code{0};
      u32 index{0};
    };

    // Sorts by the code, one byte after the other. What has the same code stays in its order.
    auto sort_by_code(Vec<MortonEntry> &entries) -> void
    {
      Vec<MortonEntry> sorted;
      sorted.resize(entries.size());
      for (u32 shift = 0; shift < 32; shift += 8)
      {
        std::array<u32, 256> places{};
        for (const MortonEntry &entry : entries)
          ++places[(entry.code >> shift) & 0xFFu];
        u32 sum = 0;
        for (u32 &place : places)
          sum += std::exchange(place, sum);
        for (const MortonEntry &entry : entries)
          sorted[places[(entry.code >> shift) & 0xFFu]++] = entry;
        std::swap(entries, sorted);
      }
    }

    auto bounds_of(const BvhNode &node) -> Aabb2D
    {
      return {node.min_x, node.min_y, node.max_x, node.max_y};
    }

    auto set_bounds(BvhNode &node, const Aabb2D &box) -> void
    {
      node.min_x = box.min_x;
      node.min_y = box.min_y;
      node.max_x = box.max_x;
      node.max_y = box.max_y;
    }

    // The nodes that are still to be visited. The tree halves its list, so it is never deeper than 32.
    class NodeStack
    {
  public:
      auto push(u32 node) -> void
      {
        if (m_count == MAX_COUNT)
          panic("this tree is too deep, so it was not made by FlatBvh");
        m_nodes[m_count++] = node;
      }

      // The left child is looked at first.
      auto push_children(const BvhNode &node) -> void
      {
        push(node.first_or_left + 1);
        push(node.first_or_left);
      }

      auto pop() -> Option<u32>
      {
        if (m_count == 0)
          return nullopt;
        return m_nodes[--m_count];
      }

      [[nodiscard]] auto size() const -> u32
      {
        return m_count;
      }

  private:
      static constexpr u32 MAX_COUNT = 128;
      std::array<u32, MAX_COUNT> m_nodes{};
      u32 m_count{0};
    };
  } // namespace

  auto FlatBvh::clear() -> void
  {
    nodes.clear();
    indices.clear();
    node_parent.clear();
    item_to_leaf.clear();
  }

  auto FlatBvh::build(const RectItems2D &items, u32 hidden_mask) -> void
  {
    clear();
    Aabb2D centers{};
    u32 count = 0;
    for (u32 i = 0; i < items.count(); ++i)
    {
      if ((items.flags(i) & hidden_mask) != 0)
        continue;
      const Aabb2D box = items.rect(i);
      centers.expand(box.center_x(), box.center_y(), box.center_x(), box.center_y());
      ++count;
    }
    if (count == 0)
      return;

    Vec<MortonEntry> entries;
    entries.reserve(count);
    for (u32 i = 0; i < items.count(); ++i)
    {
      if ((items.flags(i) & hidden_mask) != 0)
        continue;
      const Aabb2D box = items.rect(i);
      entries.push_back({.code = morton2d(fraction_of(box.center_x(), centers.min_x, centers.width()),
                                          fraction_of(box.center_y(), centers.min_y, centers.height())),
                         .index = i});
    }
    sort_by_code(entries);
    indices.reserve(count);
    for (const MortonEntry &entry : entries)
      indices.push_back(entry.index);
    build_nodes(items);
  }

  auto FlatBvh::build_nodes(const RectItems2D &items) -> void
  {
    const u32 count = static_cast<u32>(indices.size());
    const usize expected = static_cast<usize>(count / LEAF_CAPACITY + 1) * 4;
    nodes.reserve(expected);
    node_parent.reserve(expected);
    item_to_leaf.assign(items.count(), INVALID_INDEX);

    struct Part
    {
      u32 node{0};
      u32 first{0};
      u32 count{0};
    };

    Vec<Part> parts;
    parts.push_back({.node = 0, .first = 0, .count = count});
    nodes.push_back(BvhNode{});
    node_parent.push_back(INVALID_INDEX);
    while (!parts.empty())
    {
      const Part part = parts.back();
      parts.pop_back();
      if (part.count <= LEAF_CAPACITY)
      {
        nodes[part.node].first_or_left = part.first;
        nodes[part.node].count = part.count;
        fill_leaf(part.node, items);
        continue;
      }
      const u32 left = static_cast<u32>(nodes.size());
      nodes[part.node].first_or_left = left;
      for (u32 i = 0; i < 2; ++i)
      {
        nodes.push_back(BvhNode{});
        node_parent.push_back(part.node);
      }
      const u32 half = part.count / 2;
      parts.push_back({.node = left + 1, .first = part.first + half, .count = part.count - half});
      parts.push_back({.node = left, .first = part.first, .count = half});
    }

    // Children come after their parents.
    for (u32 i = static_cast<u32>(nodes.size()); i > 0; --i)
    {
      if (nodes[i - 1].count == 0)
        merge_children(i - 1);
    }
  }

  auto FlatBvh::fill_leaf(u32 node, const RectItems2D &items) -> void
  {
    BvhNode &leaf = nodes[node];
    Aabb2D box{};
    u64 red = 0;
    u64 green = 0;
    u64 blue = 0;
    for (u32 i = 0; i < leaf.count; ++i)
    {
      const u32 item = indices[leaf.first_or_left + i];
      item_to_leaf[item] = node;
      box.expand(items.rect(item));
      const u32 color = items.rgba(item);
      red += color & 0xFFu;
      green += (color >> 8) & 0xFFu;
      blue += (color >> 16) & 0xFFu;
    }
    set_bounds(leaf, box);
    leaf.total_items = leaf.count;
    leaf.avg_rgba = pack_rgba8(static_cast<u8>(red / leaf.count), static_cast<u8>(green / leaf.count),
                               static_cast<u8>(blue / leaf.count));
  }

  auto FlatBvh::merge_children(u32 node) -> void
  {
    const BvhNode left = nodes[nodes[node].first_or_left];
    const BvhNode right = nodes[nodes[node].first_or_left + 1];
    Aabb2D box = bounds_of(left);
    box.expand(bounds_of(right));
    set_bounds(nodes[node], box);
    nodes[node].total_items = left.total_items + right.total_items;
    nodes[node].avg_rgba = blend_rgba_weighted(left.avg_rgba, left.total_items, right.avg_rgba, right.total_items);
  }

  auto FlatBvh::refit(u32 item, const RectItems2D &items, u32 hidden_mask) -> bool
  {
    if (item >= item_to_leaf.size() || item_to_leaf[item] == INVALID_INDEX)
      return false;

    const u32 leaf_index = item_to_leaf[item];
    BvhNode &leaf = nodes[leaf_index];
    // If all are hidden, the box stays the wrong way round, and nothing overlaps it.
    Aabb2D box{};
    leaf.total_items = 0;
    for (u32 i = 0; i < leaf.count; ++i)
    {
      const u32 other = indices[leaf.first_or_left + i];
      if (other >= items.count() || (items.flags(other) & hidden_mask) != 0)
        continue;
      box.expand(items.rect(other));
      ++leaf.total_items;
    }
    set_bounds(leaf, box);

    for (u32 node = node_parent[leaf_index]; node != INVALID_INDEX; node = node_parent[node])
      merge_children(node);
    return true;
  }

  auto FlatBvh::query_into(const Aabb2D &area, u32 max_count, Vec<u32> &out) const -> void
  {
    out.clear();
    if (nodes.empty())
      return;
    NodeStack open;
    open.push(0);
    while (const auto next = open.pop())
    {
      const BvhNode &node = nodes[*next];
      if (!bounds_of(node).intersects(area))
        continue;
      if (node.count == 0)
      {
        open.push_children(node);
        continue;
      }
      for (u32 i = 0; i < node.count; ++i)
      {
        if (out.size() >= max_count)
          return;
        out.push_back(indices[node.first_or_left + i]);
      }
    }
  }

  auto FlatBvh::clusters_into(const Aabb2D &area, f32 zoom, f32 max_pixels, u32 max_count, Vec<Cluster2D> &out,
                              f32 item_area) const -> void
  {
    out.clear();
    if (nodes.empty())
      return;
    NodeStack open;
    open.push(0);
    while (const auto next = open.pop())
    {
      const BvhNode &node = nodes[*next];
      const Aabb2D box = bounds_of(node);
      if (node.total_items == 0 || !box.intersects(area))
        continue;
      if (out.size() >= max_count)
        return;
      // Both children and everything that is still open need a place.
      const bool has_room = out.size() + open.size() + 2 < max_count;
      if (node.count == 0 && has_room && std::max(box.width(), box.height()) * zoom > max_pixels)
      {
        open.push_children(node);
        continue;
      }
      const f32 density = static_cast<f32>(node.total_items) * item_area / std::max(1.0f, box.width() * box.height());
      out.push_back({
          .min_x = node.min_x,
          .min_y = node.min_y,
          .max_x = node.max_x,
          .max_y = node.max_y,
          .avg_rgba = node.avg_rgba,
          .item_count = node.total_items,
          .density = std::clamp(density, 0.08f, 1.0f),
          .pad = 0,
      });
    }
  }

  auto FlatBvh::hit_test(f32 x, f32 y, const RectItems2D &items, u32 hidden_mask) const -> u32
  {
    u32 best = INVALID_INDEX;
    if (nodes.empty())
      return best;
    NodeStack open;
    open.push(0);
    while (const auto next = open.pop())
    {
      const BvhNode &node = nodes[*next];
      if (!bounds_of(node).contains(x, y))
        continue;
      if (node.count == 0)
      {
        open.push_children(node);
        continue;
      }
      for (u32 i = 0; i < node.count; ++i)
      {
        const u32 item = indices[node.first_or_left + i];
        const bool is_better = best == INVALID_INDEX || item > best;
        if (is_better && item < items.count() && (items.flags(item) & hidden_mask) == 0 &&
            items.rect(item).contains(x, y))
          best = item;
      }
    }
    return best;
  }
} // namespace iavis
