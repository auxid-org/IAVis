// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Editing a scene, and the tree of rectangles that stays correct meanwhile.

module;

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

#include <algorithm>
#include <array>
#include <utility>

module iavis.scene2d;

namespace iavis
{
  namespace
  {
    constexpr auto has(Span<const u32> values, u32 value) -> bool
    {
      AU_EXAMPLE(has(std::array{3u, 7u}, 7));
      AU_EXAMPLE(!has(std::array{3u, 7u}, 5));
      AU_EXAMPLE(!has({}, 0));
      for (const u32 other : values)
      {
        if (other == value)
          return true;
      }
      return false;
    }

    // The rest keeps its order.
    auto remove_from(Vec<u32> &values, u32 value) -> void
    {
      usize kept = 0;
      for (usize i = 0; i < values.size(); ++i)
      {
        const u32 other = values[i];
        if (other != value)
          values[kept++] = other;
      }
      values.resize(kept);
    }

    [[nodiscard]] auto now_or(u64 now_ns) -> u64
    {
      return now_ns != 0 ? now_ns : time::monotonic_ns();
    }
  } // namespace

  // --- LiveRectIndex2D ---

  auto LiveRectIndex2D::clear() -> void
  {
    m_bvh.clear();
    m_pending.clear();
    m_pending_changes = 0;
  }

  auto LiveRectIndex2D::build(const RectItems2D &items, u32 hidden_mask) -> void
  {
    const u64 t0 = time::monotonic_ns();
    m_hidden_mask = hidden_mask;
    m_bvh.build(items, hidden_mask);
    m_pending.clear();
    m_pending_changes = 0;
    m_last_build_ms = static_cast<f32>(time::monotonic_ns() - t0) * 1e-6f;
  }

  auto LiveRectIndex2D::adopt(FlatBvh bvh, u32 hidden_mask) -> void
  {
    m_bvh = std::move(bvh);
    m_hidden_mask = hidden_mask;
    m_pending.clear();
    m_pending_changes = 0;
    m_last_build_ms = 0.0f;
  }

  auto LiveRectIndex2D::update_item(u32 item, const RectItems2D &items, bool is_structural, u64 now_ns) -> void
  {
    if (is_structural)
    {
      ++m_pending_changes;
      m_last_change_ns = now_or(now_ns);
    }
    if (!m_bvh.refit(item, items, m_hidden_mask) && !has(m_pending, item))
      m_pending.push_back(item);
  }

  auto LiveRectIndex2D::is_visible(u32 item, const RectItems2D &items) const -> bool
  {
    return item < items.count() && (items.flags(item) & m_hidden_mask) == 0;
  }

  auto LiveRectIndex2D::query_into(const Aabb2D &area, u32 max_count, const RectItems2D &items, Vec<u32> &out) const
      -> void
  {
    m_bvh.query_into(area, max_count, out);
    for (const u32 item : m_pending)
    {
      if (out.size() >= max_count)
        return;
      if (is_visible(item, items) && items.rect(item).intersects(area))
        out.push_back(item);
    }
  }

  auto LiveRectIndex2D::hit_test(f32 wx, f32 wy, const RectItems2D &items) const -> u32
  {
    u32 best = m_bvh.hit_test(wx, wy, items, m_hidden_mask);
    for (const u32 item : m_pending)
    {
      const bool is_better = best == INVALID_INDEX || item > best;
      if (is_better && is_visible(item, items) && items.rect(item).contains(wx, wy))
        best = item;
    }
    return best;
  }

  auto LiveRectIndex2D::clusters_into(const Aabb2D &area, f32 zoom, f32 max_pixels, u32 max_count,
                                      const RectItems2D &items, Vec<Cluster2D> &out) const -> void
  {
    m_bvh.clusters_into(area, zoom, max_pixels, max_count, out);
    for (const u32 item : m_pending)
    {
      if (out.size() >= max_count)
        return;
      if (!is_visible(item, items))
        continue;
      const Aabb2D box = items.rect(item);
      if (!box.intersects(area))
        continue;
      out.push_back({
          .min_x = box.min_x,
          .min_y = box.min_y,
          .max_x = box.max_x,
          .max_y = box.max_y,
          .avg_rgba = items.rgba(item),
          .item_count = 1,
          .density = 1.0f,
          .pad = 0,
      });
    }
  }

  auto LiveRectIndex2D::rebuild_if_due(const RectItems2D &items, u32 live_items, bool is_interacting, u64 now_ns)
      -> bool
  {
    if (m_pending_changes == 0 && m_pending.empty())
      return false;

    const u32 pending = static_cast<u32>(m_pending.size());
    if (pending < policy.force_pending_items)
    {
      const bool idle = now_ns >= m_last_change_ns && now_ns - m_last_change_ns >= policy.idle_ns;
      if (is_interacting || !idle)
        return false;
      // Big trees cost real time to rebuild (~11 ms at 1M), so wait until it buys something.
      const bool worth = live_items <= policy.free_rebuild_items || pending >= policy.min_pending_items ||
                         m_pending_changes >= live_items / std::max(1u, policy.change_fraction);
      if (!worth)
        return false;
    }
    build(items, m_hidden_mask);
    return true;
  }

  // --- Scene2D ---

  auto Scene2D::clear() -> void
  {
    cards.clear();
    markers.clear();
    beziers.clear();
    bezier_src_marker.clear();
    bezier_dst_marker.clear();
    marker_links.clear();
    card_adj_offset.clear();
    card_adj.clear();
    card_adj_extra.clear();
    selection.clear();
    primary = INVALID_INDEX;
    index.clear();
    dirty.clear();
    m_is_finalized = false;
  }

  auto Scene2D::add_card(const Card2D &card) -> u32
  {
    const u32 id = static_cast<u32>(cards.size());
    cards.push_back(card);
    if (m_is_finalized)
    {
      dirty.cards.push_back(id);
      index.update_item(id, card_items(cards), true, 0);
    }
    return id;
  }

  auto Scene2D::add_marker(const Marker2D &marker) -> u32
  {
    const u32 id = static_cast<u32>(markers.size());
    markers.push_back(marker);
    marker_links.push_back(0u);
    if (m_is_finalized)
      dirty.markers.push_back(id);
    return id;
  }

  auto Scene2D::add_connector(u32 src_marker, u32 dst_marker, u32 rgba, u32 flags) -> u32
  {
    const u32 id = static_cast<u32>(beziers.size());
    Bezier2D bezier{.rgba = rgba, .src_card = INVALID_INDEX, .dst_card = INVALID_INDEX, .flags = flags};
    if (src_marker < markers.size())
    {
      const Marker2D &from = markers[src_marker];
      bezier.x0 = from.world_x;
      bezier.y0 = from.world_y;
      bezier.src_card = marker_owner(from);
    }
    if (dst_marker < markers.size())
    {
      const Marker2D &to = markers[dst_marker];
      bezier.x1 = to.world_x;
      bezier.y1 = to.world_y;
      bezier.dst_card = marker_owner(to);
    }
    beziers.push_back(bezier);
    bezier_src_marker.push_back(src_marker);
    bezier_dst_marker.push_back(dst_marker);
    if (m_is_finalized)
    {
      link_connector(id);
      if (is_connector_live(id))
      {
        add_marker_link(src_marker, +1);
        add_marker_link(dst_marker, +1);
      }
      refresh_highlight(id);
      dirty.beziers.push_back(id);
    }
    return id;
  }

  auto Scene2D::finalize(bool builds_index) -> void
  {
    const u32 n = card_count();
    const u32 mc = marker_count();
    const u32 e = connector_count();

    marker_links.assign(mc, 0u);
    card_adj_extra.clear();
    card_adj_offset.assign(static_cast<usize>(n) + 1u, 0u);

    for (u32 b = 0; b < e; ++b)
    {
      Bezier2D &z = beziers[b];
      const u32 sm = bezier_src_marker[b];
      const u32 dm = bezier_dst_marker[b];
      if (sm < mc)
      {
        z.x0 = markers[sm].world_x;
        z.y0 = markers[sm].world_y;
      }
      if (dm < mc)
      {
        z.x1 = markers[dm].world_x;
        z.y1 = markers[dm].world_y;
      }
      // Every connector goes in the CSR, hidden ones too, so a restore needs no relink.
      if (z.src_card < n)
        ++card_adj_offset[z.src_card + 1u];
      if (z.dst_card < n && z.dst_card != z.src_card)
        ++card_adj_offset[z.dst_card + 1u];
      if ((z.flags & BEZIER_FLAG_HIDDEN) == 0u)
      {
        if (sm < mc)
          ++marker_links[sm];
        if (dm < mc)
          ++marker_links[dm];
      }
    }
    for (u32 m = 0; m < mc; ++m)
    {
      if (marker_links[m] > 0u)
        markers[m].marker_flags |= MARKER_FLAG_CONNECTED;
      else
        markers[m].marker_flags &= ~MARKER_FLAG_CONNECTED;
    }

    for (u32 i = 0; i < n; ++i)
      card_adj_offset[i + 1u] += card_adj_offset[i];
    card_adj.resize(card_adj_offset[n]);
    Vec<u32> cursor = card_adj_offset;
    for (u32 b = 0; b < e; ++b)
    {
      const Bezier2D &z = beziers[b];
      if (z.src_card < n)
        card_adj[cursor[z.src_card]++] = b;
      if (z.dst_card < n && z.dst_card != z.src_card)
        card_adj[cursor[z.dst_card]++] = b;
    }

    if (builds_index)
      index.build(card_items(cards), CARD_FLAG_HIDDEN);
    else
      index.clear();
    m_is_finalized = true;
  }

  auto Scene2D::link_connector(u32 b) -> void
  {
    const Bezier2D z = beziers[b];
    if (z.src_card < card_count())
      card_adj_extra[z.src_card].push_back(b);
    if (z.dst_card < card_count() && z.dst_card != z.src_card)
      card_adj_extra[z.dst_card].push_back(b);
  }

  auto Scene2D::add_marker_link(u32 m, i32 delta) -> void
  {
    if (m >= marker_links.size())
      return;
    u32 &links = marker_links[m];
    if (delta < 0 && links == 0u)
      return;
    const bool was = links > 0u;
    links = (delta > 0) ? links + 1u : links - 1u;
    const bool now = links > 0u;
    if (was != now)
    {
      markers[m].marker_flags =
          now ? (markers[m].marker_flags | MARKER_FLAG_CONNECTED) : (markers[m].marker_flags & ~MARKER_FLAG_CONNECTED);
      dirty.markers.push_back(m);
    }
  }

  auto Scene2D::update_connector_ends(u32 b) -> void
  {
    Bezier2D &z = beziers[b];
    const u32 sm = bezier_src_marker[b];
    const u32 dm = bezier_dst_marker[b];
    if (sm < markers.size())
    {
      z.x0 = markers[sm].world_x;
      z.y0 = markers[sm].world_y;
    }
    if (dm < markers.size())
    {
      z.x1 = markers[dm].world_x;
      z.y1 = markers[dm].world_y;
    }
    dirty.beziers.push_back(b);
  }

  auto Scene2D::move_card(u32 card, f32 x, f32 y, u64 now_ns) -> bool
  {
    if (!is_card_live(card))
      return false;
    Card2D &c = cards[card];
    const f32 dx = x - c.x;
    const f32 dy = y - c.y;
    if (dx == 0.0f && dy == 0.0f)
      return false;

    c.x = x;
    c.y = y;
    dirty.cards.push_back(card);
    for (u32 k = 0; k < c.marker_count; ++k)
    {
      const u32 m = c.marker_start + k;
      markers[m].world_x += dx;
      markers[m].world_y += dy;
      dirty.markers.push_back(m);
    }
    for (const u32 b : connectors_of(card))
      update_connector_ends(b);
    index.update_item(card, card_items(cards), false, now_ns);
    return true;
  }

  auto Scene2D::connectors_of(u32 card) const -> Vec<u32>
  {
    Vec<u32> found;
    append_connectors(card, found);
    return found;
  }

  auto Scene2D::append_connectors(u32 card, Vec<u32> &out) const -> void
  {
    if (static_cast<usize>(card) + 1u < card_adj_offset.size())
    {
      for (u32 k = card_adj_offset[card]; k < card_adj_offset[card + 1u]; ++k)
      {
        if (is_connector_live(card_adj[k]))
          out.push_back(card_adj[k]);
      }
    }
    if (const auto extra = card_adj_extra.get(card))
    {
      for (const u32 b : extra->get())
      {
        if (is_connector_live(b))
          out.push_back(b);
      }
    }
  }

  auto Scene2D::hide_connector(u32 b) -> bool
  {
    if (!is_connector_live(b))
      return false;
    beziers[b].flags |= BEZIER_FLAG_HIDDEN;
    dirty.beziers.push_back(b);
    add_marker_link(bezier_src_marker[b], -1);
    add_marker_link(bezier_dst_marker[b], -1);
    return true;
  }

  auto Scene2D::restore_connector(u32 b) -> bool
  {
    if (b >= beziers.size() || is_connector_live(b))
      return false;
    if (!is_card_live(beziers[b].src_card) || !is_card_live(beziers[b].dst_card))
      return false;
    beziers[b].flags &= ~BEZIER_FLAG_HIDDEN;
    update_connector_ends(b);
    add_marker_link(bezier_src_marker[b], +1);
    add_marker_link(bezier_dst_marker[b], +1);
    refresh_highlight(b);
    return true;
  }

  auto Scene2D::hide_card(u32 card, u64 now_ns) -> Option<Vec<u32>>
  {
    if (!is_card_live(card))
      return nullopt;

    Vec<u32> attached = connectors_of(card);
    for (const u32 b : attached)
      hide_connector(b);

    cards[card].flags |= CARD_FLAG_HIDDEN;
    dirty.cards.push_back(card);
    index.update_item(card, card_items(cards), true, now_ns);
    if (is_selected(card))
      prune_selection();
    return attached;
  }

  auto Scene2D::restore_card(u32 card, u64 now_ns) -> bool
  {
    if (card >= cards.size() || is_card_live(card))
      return false;
    cards[card].flags &= ~CARD_FLAG_HIDDEN;
    dirty.cards.push_back(card);
    index.update_item(card, card_items(cards), true, now_ns);
    return true;
  }

  // --- Selection ---

  auto Scene2D::refresh_highlight(u32 b) -> void
  {
    if (b >= beziers.size())
      return;
    const Bezier2D z = beziers[b];
    const bool on = is_connector_live(b) && (is_selected(z.src_card) || is_selected(z.dst_card));
    const u32 next = on ? (z.flags | BEZIER_FLAG_HIGHLIGHT) : (z.flags & ~BEZIER_FLAG_HIGHLIGHT);
    if (next == z.flags)
      return;
    beziers[b].flags = next;
    dirty.beziers.push_back(b);
  }

  auto Scene2D::set_selected_flag(u32 card, bool on) -> void
  {
    if (card >= cards.size())
      return;
    const u32 flags = cards[card].flags;
    const u32 next = on ? (flags | CARD_FLAG_SELECTED) : (flags & ~CARD_FLAG_SELECTED);
    if (next == flags)
      return;
    cards[card].flags = next;
    dirty.cards.push_back(card);
    for (const u32 b : connectors_of(card))
      refresh_highlight(b);
  }

  auto Scene2D::clear_selection() -> void
  {
    for (const u32 card : std::exchange(selection, Vec<u32>()))
      set_selected_flag(card, false);
    primary = INVALID_INDEX;
  }

  auto Scene2D::select_only(u32 card) -> void
  {
    clear_selection();
    if (!is_card_live(card))
      return;
    selection.push_back(card);
    set_selected_flag(card, true);
    primary = card;
  }

  auto Scene2D::toggle_selected(u32 card) -> void
  {
    if (!is_card_live(card))
      return;
    if (is_selected(card))
    {
      remove_from(selection, card);
      set_selected_flag(card, false);
      primary = selection.empty() ? INVALID_INDEX : selection.back();
    }
    else
    {
      selection.push_back(card);
      set_selected_flag(card, true);
      primary = card;
    }
  }

  auto Scene2D::prune_selection() -> void
  {
    for (const u32 card : std::exchange(selection, Vec<u32>()))
    {
      if (is_card_live(card))
        selection.push_back(card);
      else
        set_selected_flag(card, false);
    }
    if (!is_card_live(primary))
      primary = selection.empty() ? INVALID_INDEX : selection.back();
  }

  // --- Picking ---

  auto Scene2D::pick_card(f32 wx, f32 wy) const -> u32
  {
    return index.hit_test(wx, wy, card_items(cards));
  }

  auto Scene2D::pick_connector(f32 wx, f32 wy, f32 threshold, const Aabb2D &search_box) const -> u32
  {
    u32 best = INVALID_INDEX;
    f32 best_dist = threshold;
    auto test = [&](u32 b) {
      if (!is_connector_live(b))
        return;
      const Bezier2D &z = beziers[b];
      const Aabb2D box = bezier_bounds(z.x0, z.y0, z.x1, z.y1);
      if (wx < box.min_x - threshold || wx > box.max_x + threshold || wy < box.min_y - threshold ||
          wy > box.max_y + threshold)
        return;
      const f32 d = distance_to_bezier(wx, wy, z.x0, z.y0, z.x1, z.y1);
      if (d < best_dist)
      {
        best_dist = d;
        best = b;
      }
    };

    if (connector_count() <= LINEAR_PICK_LIMIT)
    {
      for (u32 b = 0; b < connector_count(); ++b)
        test(b);
      return best;
    }

    // Large scenes: only connectors touching cards near the point.
    Vec<u32> near;
    index.query_into(search_box, 4096, card_items(cards), near);
    Vec<u32> attached;
    for (const u32 card : near)
    {
      if (is_card_live(card))
        append_connectors(card, attached);
    }
    for (const u32 b : attached)
      test(b);
    return best;
  }

  auto Scene2D::memory_size() const -> usize
  {
    usize bytes = 0;
    bytes += cards.capacity() * sizeof(Card2D);
    bytes += markers.capacity() * sizeof(Marker2D);
    bytes += beziers.capacity() * sizeof(Bezier2D);
    bytes += (bezier_src_marker.capacity() + bezier_dst_marker.capacity()) * sizeof(u32);
    bytes += marker_links.capacity() * sizeof(u32);
    bytes += (card_adj_offset.capacity() + card_adj.capacity()) * sizeof(u32);
    bytes += selection.capacity() * sizeof(u32);
    bytes += index.memory_size();
    return bytes;
  }
} // namespace iavis
