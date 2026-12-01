// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file spatial.cpp
 * @brief Morton-ordered FlatBvh implementation (O(N) radix build, O(log N) refit/query/hit-test, LOD 2 clusters).
 */

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

module iavis.spatial;

namespace iavis
{
  namespace
  {
    [[nodiscard]] constexpr auto expand_bits_16(u32 v) noexcept -> u32
    {
      v &= 0xFFFFu;
      v = (v | (v << 8u)) & 0x00FF00FFu;
      v = (v | (v << 4u)) & 0x0F0F0F0Fu;
      v = (v | (v << 2u)) & 0x33333333u;
      v = (v | (v << 1u)) & 0x55555555u;
      return v;
    }

    [[nodiscard]] constexpr auto morton2d(f32 nx, f32 ny) noexcept -> u32
    {
      const f32 cx = std::clamp(nx, 0.0f, 1.0f);
      const f32 cy = std::clamp(ny, 0.0f, 1.0f);
      const u32 ix = static_cast<u32>(cx * 65535.0f);
      const u32 iy = static_cast<u32>(cy * 65535.0f);
      return expand_bits_16(ix) | (expand_bits_16(iy) << 1u);
    }

    [[nodiscard]] constexpr auto blend_rgba_weighted(u32 c0, u32 w0, u32 c1, u32 w1) noexcept -> u32
    {
      const u64 tot = static_cast<u64>(w0) + static_cast<u64>(w1);
      if (tot == 0)
        return c0;
      const u64 r = ((c0 & 0xFFu) * w0 + (c1 & 0xFFu) * w1) / tot;
      const u64 g = (((c0 >> 8u) & 0xFFu) * w0 + ((c1 >> 8u) & 0xFFu) * w1) / tot;
      const u64 b = (((c0 >> 16u) & 0xFFu) * w0 + ((c1 >> 16u) & 0xFFu) * w1) / tot;
      return pack_rgba8(static_cast<u8>(r), static_cast<u8>(g), static_cast<u8>(b), 255u);
    }
  } // namespace

  auto FlatBvh::clear() -> void
  {
    nodes.clear();
    indices.clear();
    node_parent.clear();
    item_to_leaf.clear();
  }

  auto FlatBvh::radix_sort_morton(au::Vec<MortonEntry> &items, au::Vec<MortonEntry> &scratch) -> void
  {
    const usize n = items.size();
    if (n <= 1)
      return;

    scratch.resize(n);

    u32 counts[256];
    MortonEntry *src = items.data();
    MortonEntry *dst = scratch.data();

    for (u32 shift = 0; shift < 32; shift += 8)
    {
      std::memset(counts, 0, sizeof(counts));
      for (usize i = 0; i < n; ++i)
      {
        counts[(src[i].code >> shift) & 0xFFu]++;
      }

      u32 sum = 0;
      for (u32 b = 0; b < 256; ++b)
      {
        const u32 c = counts[b];
        counts[b] = sum;
        sum += c;
      }

      for (usize i = 0; i < n; ++i)
      {
        const u32 bucket = (src[i].code >> shift) & 0xFFu;
        dst[counts[bucket]++] = src[i];
      }

      std::swap(src, dst);
    }
  }

  template<typename GetAabbFn, typename GetColorFn>
  auto FlatBvh::build_from_sorted(u32 count, GetAabbFn &&get_aabb, GetColorFn &&get_color) -> void
  {
    const u32 est_leaves = (count + LEAF_CAPACITY - 1u) / LEAF_CAPACITY;
    nodes.clear();
    nodes.reserve(static_cast<usize>(est_leaves) * 2u + 4u);
    node_parent.clear();
    node_parent.reserve(static_cast<usize>(est_leaves) * 2u + 4u);

    u32 max_prim = 0u;
    for (u32 i = 0; i < count; ++i)
      max_prim = std::max(max_prim, indices[i]);
    item_to_leaf.assign(static_cast<usize>(max_prim) + 1u, INVALID_INDEX);

    struct BuildTask
    {
      u32 node_idx;
      u32 first;
      u32 len;
    };

    nodes.push_back(BvhNode{});
    node_parent.push_back(INVALID_INDEX);
    au::Vec<BuildTask> stack;
    stack.reserve(128);
    stack.push_back(BuildTask{0u, 0u, count});

    au::Vec<u32> post_order;
    post_order.reserve(static_cast<usize>(est_leaves) * 2u + 4u);

    while (!stack.empty())
    {
      const BuildTask task = stack.back();
      stack.pop_back();
      post_order.push_back(task.node_idx);

      if (task.len <= LEAF_CAPACITY)
      {
        Aabb2D box{};
        u64 sum_r = 0;
        u64 sum_g = 0;
        u64 sum_b = 0;
        for (u32 i = 0; i < task.len; ++i)
        {
          const u32 prim = indices[task.first + i];
          item_to_leaf[prim] = task.node_idx;
          box.expand(get_aabb(prim));
          const u32 c = get_color(prim);
          sum_r += (c & 0xFFu);
          sum_g += ((c >> 8u) & 0xFFu);
          sum_b += ((c >> 16u) & 0xFFu);
        }
        const u32 avg = pack_rgba8(static_cast<u8>(sum_r / task.len), static_cast<u8>(sum_g / task.len),
                                   static_cast<u8>(sum_b / task.len), 255u);
        nodes[task.node_idx] = BvhNode{
            .min_x = box.min_x,
            .min_y = box.min_y,
            .max_x = box.max_x,
            .max_y = box.max_y,
            .first_or_left = task.first,
            .count = task.len,
            .avg_rgba = avg,
            .total_items = task.len,
        };
      }
      else
      {
        const u32 left_idx = static_cast<u32>(nodes.size());
        nodes.push_back(BvhNode{});
        nodes.push_back(BvhNode{});
        node_parent.push_back(task.node_idx);
        node_parent.push_back(task.node_idx);
        const u32 right_idx = left_idx + 1u;

        nodes[task.node_idx].first_or_left = left_idx;
        nodes[task.node_idx].count = 0u;
        nodes[task.node_idx].total_items = task.len;

        const u32 mid = task.len >> 1u;
        stack.push_back(BuildTask{right_idx, task.first + mid, task.len - mid});
        stack.push_back(BuildTask{left_idx, task.first, mid});
      }
    }

    for (usize i = post_order.size(); i > 0; --i)
    {
      const u32 idx = post_order[i - 1];
      BvhNode &n = nodes[idx];
      if (n.count == 0u)
      {
        const BvhNode &L = nodes[n.first_or_left];
        const BvhNode &R = nodes[n.first_or_left + 1u];
        n.min_x = std::min(L.min_x, R.min_x);
        n.min_y = std::min(L.min_y, R.min_y);
        n.max_x = std::max(L.max_x, R.max_x);
        n.max_y = std::max(L.max_y, R.max_y);
        n.total_items = L.total_items + R.total_items;
        n.avg_rgba = blend_rgba_weighted(L.avg_rgba, L.total_items, R.avg_rgba, R.total_items);
      }
    }
  }

  auto FlatBvh::build_rects(au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w, au::Span<const f32> h,
                            au::Span<const u32> rgba) -> void
  {
    const u32 count = static_cast<u32>(x.size());
    clear();
    if (count == 0)
      return;

    Aabb2D centroid_bounds{};
    for (u32 i = 0; i < count; ++i)
    {
      const f32 cx = x[i] + 0.5f * w[i];
      const f32 cy = y[i] + 0.5f * h[i];
      centroid_bounds.expand(cx, cy, cx, cy);
    }

    const f32 inv_dx = (centroid_bounds.width() > 1e-5f) ? (1.0f / centroid_bounds.width()) : 0.0f;
    const f32 inv_dy = (centroid_bounds.height() > 1e-5f) ? (1.0f / centroid_bounds.height()) : 0.0f;

    au::Vec<MortonEntry> entries;
    entries.resize(count);
    for (u32 i = 0; i < count; ++i)
    {
      const f32 nx = ((x[i] + 0.5f * w[i]) - centroid_bounds.min_x) * inv_dx;
      const f32 ny = ((y[i] + 0.5f * h[i]) - centroid_bounds.min_y) * inv_dy;
      entries[i] = MortonEntry{morton2d(nx, ny), i};
    }

    au::Vec<MortonEntry> scratch;
    radix_sort_morton(entries, scratch);

    indices.resize(count);
    for (u32 i = 0; i < count; ++i)
      indices[i] = entries[i].index;

    build_from_sorted(
        count,
        [&](u32 prim) noexcept -> Aabb2D { return Aabb2D{x[prim], y[prim], x[prim] + w[prim], y[prim] + h[prim]}; },
        [&](u32 prim) noexcept -> u32 { return rgba[prim]; });
  }

  template<typename GetAabbFn, typename GetColorFn, typename IsLiveFn>
  auto FlatBvh::build_filtered(u32 total, GetAabbFn &&get_aabb, GetColorFn &&get_color, IsLiveFn &&is_live) -> void
  {
    clear();
    if (total == 0)
      return;

    Aabb2D centroid_bounds{};
    u32 live_count = 0;
    for (u32 i = 0; i < total; ++i)
    {
      if (!is_live(i))
        continue;
      const Aabb2D b = get_aabb(i);
      const f32 cx = b.center_x();
      const f32 cy = b.center_y();
      centroid_bounds.expand(cx, cy, cx, cy);
      ++live_count;
    }
    if (live_count == 0)
      return;

    const f32 inv_dx = (centroid_bounds.width() > 1e-5f) ? (1.0f / centroid_bounds.width()) : 0.0f;
    const f32 inv_dy = (centroid_bounds.height() > 1e-5f) ? (1.0f / centroid_bounds.height()) : 0.0f;

    au::Vec<MortonEntry> entries;
    entries.reserve(live_count);
    for (u32 i = 0; i < total; ++i)
    {
      if (!is_live(i))
        continue;
      const Aabb2D b = get_aabb(i);
      const f32 nx = (b.center_x() - centroid_bounds.min_x) * inv_dx;
      const f32 ny = (b.center_y() - centroid_bounds.min_y) * inv_dy;
      entries.push_back(MortonEntry{morton2d(nx, ny), i});
    }

    au::Vec<MortonEntry> scratch;
    radix_sort_morton(entries, scratch);

    indices.resize(live_count);
    for (u32 i = 0; i < live_count; ++i)
      indices[i] = entries[i].index;

    build_from_sorted(live_count, get_aabb, get_color);
  }

  template<typename GetAabbFn, typename IsLiveFn>
  auto FlatBvh::refit_leaf_of(u32 item_idx, GetAabbFn &&get_aabb, IsLiveFn &&is_live) -> bool
  {
    if (item_idx >= item_to_leaf.size())
      return false;
    const u32 leaf_idx = item_to_leaf[item_idx];
    if (leaf_idx == INVALID_INDEX || leaf_idx >= nodes.size())
      return false;

    BvhNode &leaf = nodes[leaf_idx];
    Aabb2D box{};
    u32 alive = 0;
    for (u32 i = 0; i < leaf.count; ++i)
    {
      const u32 prim = indices[leaf.first_or_left + i];
      if (!is_live(prim))
        continue;
      box.expand(get_aabb(prim));
      ++alive;
    }

    if (alive > 0)
    {
      leaf.min_x = box.min_x;
      leaf.min_y = box.min_y;
      leaf.max_x = box.max_x;
      leaf.max_y = box.max_y;
    }
    else
    {
      leaf.min_x = 1e30f;
      leaf.min_y = 1e30f;
      leaf.max_x = -1e30f;
      leaf.max_y = -1e30f;
    }
    leaf.total_items = alive;

    u32 cur = node_parent[leaf_idx];
    while (cur != INVALID_INDEX)
    {
      BvhNode &p = nodes[cur];
      const BvhNode &L = nodes[p.first_or_left];
      const BvhNode &R = nodes[p.first_or_left + 1u];
      p.min_x = std::min(L.min_x, R.min_x);
      p.min_y = std::min(L.min_y, R.min_y);
      p.max_x = std::max(L.max_x, R.max_x);
      p.max_y = std::max(L.max_y, R.max_y);
      p.total_items = L.total_items + R.total_items;
      cur = node_parent[cur];
    }
    return true;
  }

  auto FlatBvh::build_rects_filtered(au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                                     au::Span<const f32> h, au::Span<const u32> rgba, au::Span<const u32> flags,
                                     u32 deleted_mask) -> void
  {
    build_filtered(
        static_cast<u32>(x.size()),
        [&](u32 i) noexcept -> Aabb2D { return Aabb2D{x[i], y[i], x[i] + w[i], y[i] + h[i]}; },
        [&](u32 i) noexcept -> u32 { return rgba[i]; },
        [&](u32 i) noexcept -> bool { return (flags[i] & deleted_mask) == 0u; });
  }

  auto FlatBvh::refit_rect_item(u32 item_idx, au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                                au::Span<const f32> h, au::Span<const u32> flags, u32 deleted_mask) -> bool
  {
    return refit_leaf_of(
        item_idx, [&](u32 i) noexcept -> Aabb2D { return Aabb2D{x[i], y[i], x[i] + w[i], y[i] + h[i]}; },
        [&](u32 i) noexcept -> bool { return flags.empty() || i >= flags.size() || (flags[i] & deleted_mask) == 0u; });
  }

  auto FlatBvh::build_items(const RectItems2D &items, u32 deleted_mask) -> void
  {
    build_filtered(
        items.count, [&](u32 i) noexcept -> Aabb2D { return items.rect(i); },
        [&](u32 i) noexcept -> u32 { return items.rgba(i); },
        [&](u32 i) noexcept -> bool { return (items.flags(i) & deleted_mask) == 0u; });
  }

  auto FlatBvh::refit_item(u32 item_idx, const RectItems2D &items, u32 deleted_mask) -> bool
  {
    return refit_leaf_of(
        item_idx, [&](u32 i) noexcept -> Aabb2D { return items.rect(i); },
        [&](u32 i) noexcept -> bool { return i < items.count && (items.flags(i) & deleted_mask) == 0u; });
  }

  auto FlatBvh::build_aabbs(au::Span<const Aabb2D> boxes, au::Span<const u32> rgba) -> void
  {
    const u32 count = static_cast<u32>(boxes.size());
    clear();
    if (count == 0)
      return;

    Aabb2D centroid_bounds{};
    for (u32 i = 0; i < count; ++i)
    {
      const f32 cx = boxes[i].center_x();
      const f32 cy = boxes[i].center_y();
      centroid_bounds.expand(cx, cy, cx, cy);
    }

    const f32 inv_dx = (centroid_bounds.width() > 1e-5f) ? (1.0f / centroid_bounds.width()) : 0.0f;
    const f32 inv_dy = (centroid_bounds.height() > 1e-5f) ? (1.0f / centroid_bounds.height()) : 0.0f;

    au::Vec<MortonEntry> entries;
    entries.resize(count);
    for (u32 i = 0; i < count; ++i)
    {
      const f32 nx = (boxes[i].center_x() - centroid_bounds.min_x) * inv_dx;
      const f32 ny = (boxes[i].center_y() - centroid_bounds.min_y) * inv_dy;
      entries[i] = MortonEntry{morton2d(nx, ny), i};
    }

    au::Vec<MortonEntry> scratch;
    radix_sort_morton(entries, scratch);

    indices.resize(count);
    for (u32 i = 0; i < count; ++i)
      indices[i] = entries[i].index;

    build_from_sorted(
        count, [&](u32 prim) noexcept -> Aabb2D { return boxes[prim]; },
        [&](u32 prim) noexcept -> u32 { return rgba[prim]; });
  }

  auto FlatBvh::query_frustum(const Aabb2D &frustum, u32 max_items, au::Vec<u32> &out_items) const -> void
  {
    out_items.clear();
    if (nodes.empty() || max_items == 0)
      return;

    u32 stack[128];
    u32 sp = 0;
    stack[sp++] = 0u;

    while (sp > 0)
    {
      const BvhNode &n = nodes[stack[--sp]];
      if (n.max_x < frustum.min_x || n.min_x > frustum.max_x || n.max_y < frustum.min_y || n.min_y > frustum.max_y)
        continue;

      if (n.count > 0u)
      {
        for (u32 i = 0; i < n.count; ++i)
        {
          if (out_items.size() >= max_items)
            return;
          out_items.push_back(indices[n.first_or_left + i]);
        }
      }
      else
      {
        if (sp + 2 <= 128)
        {
          stack[sp++] = n.first_or_left + 1u;
          stack[sp++] = n.first_or_left;
        }
      }
    }
  }

  auto FlatBvh::query_lod2_clusters(const Aabb2D &frustum, f32 zoom, f32 cluster_px_threshold, u32 max_clusters,
                                    au::Vec<Cluster2D> &out_clusters, f32 ref_item_area) const -> void
  {
    out_clusters.clear();
    if (nodes.empty() || max_clusters == 0)
      return;

    u32 stack[128];
    u32 sp = 0;
    stack[sp++] = 0u;

    while (sp > 0)
    {
      const BvhNode &n = nodes[stack[--sp]];
      if (n.total_items == 0u || n.max_x < frustum.min_x || n.min_x > frustum.max_x || n.max_y < frustum.min_y ||
          n.min_y > frustum.max_y)
      {
        continue;
      }

      const f32 w_world = n.max_x - n.min_x;
      const f32 h_world = n.max_y - n.min_y;
      const f32 max_px = std::max(w_world, h_world) * zoom;

      if (n.count > 0u || max_px <= cluster_px_threshold || (out_clusters.size() + sp + 2u) >= max_clusters)
      {
        const f32 area = std::max(1.0f, w_world * h_world);
        const f32 density = std::clamp((static_cast<f32>(n.total_items) * ref_item_area) / area, 0.08f, 1.0f);
        out_clusters.push_back(Cluster2D{
            .min_x = n.min_x,
            .min_y = n.min_y,
            .max_x = n.max_x,
            .max_y = n.max_y,
            .avg_rgba = n.avg_rgba,
            .item_count = n.total_items,
            .density = density,
            .pad = 0u,
        });
        if (out_clusters.size() >= max_clusters)
          return;
      }
      else
      {
        if (sp + 2 <= 128)
        {
          stack[sp++] = n.first_or_left + 1u;
          stack[sp++] = n.first_or_left;
        }
      }
    }
  }

  auto FlatBvh::hit_test_rect(f32 wx, f32 wy, au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                              au::Span<const f32> h) const -> u32
  {
    return hit_test_rect(wx, wy, x, y, w, h, {}, 0u);
  }

  template<typename GetAabbFn, typename IsLiveFn>
  auto FlatBvh::hit_test_impl(f32 wx, f32 wy, GetAabbFn &&get_aabb, IsLiveFn &&is_live) const -> u32
  {
    if (nodes.empty())
      return INVALID_INDEX;

    u32 best_id = INVALID_INDEX;
    u32 stack[128];
    u32 sp = 0;
    stack[sp++] = 0u;

    while (sp > 0)
    {
      const BvhNode &n = nodes[stack[--sp]];
      if (wx < n.min_x || wx > n.max_x || wy < n.min_y || wy > n.max_y)
        continue;

      if (n.count > 0u)
      {
        for (u32 i = 0; i < n.count; ++i)
        {
          const u32 idx = indices[n.first_or_left + i];
          if (!is_live(idx))
            continue;
          const Aabb2D b = get_aabb(idx);
          if (wx >= b.min_x && wx <= b.max_x && wy >= b.min_y && wy <= b.max_y)
          {
            if (best_id == INVALID_INDEX || idx > best_id)
              best_id = idx;
          }
        }
      }
      else
      {
        if (sp + 2 <= 128)
        {
          stack[sp++] = n.first_or_left + 1u;
          stack[sp++] = n.first_or_left;
        }
      }
    }
    return best_id;
  }

  auto FlatBvh::hit_test_rect(f32 wx, f32 wy, au::Span<const f32> x, au::Span<const f32> y, au::Span<const f32> w,
                              au::Span<const f32> h, au::Span<const u32> flags, u32 deleted_mask) const -> u32
  {
    return hit_test_impl(
        wx, wy, [&](u32 i) noexcept -> Aabb2D { return Aabb2D{x[i], y[i], x[i] + w[i], y[i] + h[i]}; },
        [&](u32 i) noexcept -> bool { return flags.empty() || (flags[i] & deleted_mask) == 0u; });
  }

  auto FlatBvh::hit_test_items(f32 wx, f32 wy, const RectItems2D &items, u32 deleted_mask) const -> u32
  {
    return hit_test_impl(
        wx, wy, [&](u32 i) noexcept -> Aabb2D { return items.rect(i); },
        [&](u32 i) noexcept -> bool { return (items.flags(i) & deleted_mask) == 0u; });
  }
} // namespace iavis
