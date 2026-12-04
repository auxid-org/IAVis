// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>

import auxid;
import auxid.test;
import iavis.scene2d;
import iavis.text;

using namespace au;
using namespace iavis;

namespace
{
  // Three 100x60 cards in a row, each with an input marker (left) and an output marker (right).
  // Connectors: 0 -> 1 and 1 -> 2.
  auto make_row(Scene2D &s) -> void
  {
    for (u32 i = 0; i < 3; ++i)
    {
      const f32 x = static_cast<f32>(i) * 200.0f;
      const u32 m0 = s.add_marker(Marker2D{x, 30.0f, 0xFFFFFFFFu, pack_marker_flags(i, false, false)});
      s.add_marker(Marker2D{x + 100.0f, 30.0f, 0xFFFFFFFFu, pack_marker_flags(i, true, true)});
      s.add_card(Card2D{x, 0.0f, 100.0f, 60.0f, 0xFF3366FFu, 0u, m0, 2u});
    }
    s.add_connector(1u, 2u, 0xFFFFFFFFu);
    s.add_connector(3u, 4u, 0xFFFFFFFFu);
    s.finalize();
  }

  struct IAVisScene2DTestBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis::scene2d";
    }

    auto declare_tests() -> void override
    {
      add_test("finalize_links_and_lights_markers", [this] { return test_finalize(); });
      add_test("move_card_drags_markers_and_connector_ends", [this] { return test_move(); });
      add_test("hide_restore_cards_and_connectors", [this] { return test_hide_restore(); });
      add_test("selection_flags_and_highlight", [this] { return test_selection(); });
      add_test("card_shape_and_rail_bits_survive_edits", [this] { return test_shape_bits(); });
      add_test("pick_card_marker_connector", [this] { return test_pick(); });
      add_test("live_index_pending_items_and_policy", [this] { return test_live_index(); });
      add_test("text_run_cache_reuses_and_relays", [this] { return test_text_cache(); });
    }

    auto test_finalize() -> bool
    {
      Scene2D s;
      make_row(s);
      if (!check_eq(s.beziers[0].src_card, 0u, "src card from marker owner") ||
          !check_eq(s.beziers[0].dst_card, 1u, "dst card from marker owner"))
        return false;
      u32 n = 0;
      s.for_each_connector(1u, [&](u32) { ++n; });
      if (!check_eq(n, 2u, "middle card touches both connectors"))
        return false;
      if (!check((s.markers[1].marker_flags & MARKER_FLAG_CONNECTED) != 0u, "linked marker lit") ||
          !check((s.markers[0].marker_flags & MARKER_FLAG_CONNECTED) == 0u, "free marker dark"))
        return false;
      // A connector added after finalize is linked incrementally.
      const u32 late = s.add_connector(5u, 0u, 0xFFFFFFFFu);
      n = 0;
      s.for_each_connector(0u, [&](u32 b) { n += (b == late) ? 1u : 0u; });
      return check_eq(n, 1u, "late connector reachable from card 0") &&
             check((s.markers[0].marker_flags & MARKER_FLAG_CONNECTED) != 0u, "late link lights marker");
    }

    auto test_move() -> bool
    {
      Scene2D s;
      make_row(s);
      s.dirty.clear();
      if (!check(s.move_card(1u, 220.0f, 50.0f), "move"))
        return false;
      if (!check_approx(s.markers[2].world_x, 220.0f, "input marker followed") ||
          !check_approx(s.markers[3].world_y, 80.0f, "output marker followed"))
        return false;
      if (!check_approx(s.beziers[0].x1, 220.0f, "incoming connector end followed") ||
          !check_approx(s.beziers[1].y0, 80.0f, "outgoing connector start followed"))
        return false;
      if (!check_eq(s.dirty.cards.size(), usize(1), "one card patched") ||
          !check_eq(s.dirty.beziers.size(), usize(2), "two connectors patched"))
        return false;
      return check_eq(s.pick_card(230.0f, 60.0f), 1u, "BVH refit to new spot");
    }

    auto test_hide_restore() -> bool
    {
      Scene2D s;
      make_row(s);
      Vec<u32> took;
      if (!check(s.hide_card(1u, &took), "hide"))
        return false;
      if (!check_eq(took.size(), usize(2), "both connectors hidden with it"))
        return false;
      if (!check((s.markers[1].marker_flags & MARKER_FLAG_CONNECTED) == 0u, "far marker unlit"))
        return false;
      if (!check_eq(s.pick_card(250.0f, 30.0f), INVALID_INDEX, "hidden card not pickable"))
        return false;
      if (!check_not(s.restore_connector(took[0]), "connector refuses while its card is hidden"))
        return false;
      s.restore_card(1u);
      for (u32 b : took)
        s.restore_connector(b);
      return check(s.is_connector_live(0u) && s.is_connector_live(1u), "connectors back") &&
             check((s.markers[1].marker_flags & MARKER_FLAG_CONNECTED) != 0u, "marker relit") &&
             check_eq(s.pick_card(250.0f, 30.0f), 1u, "restored card pickable");
    }

    auto test_shape_bits() -> bool
    {
      for (u32 k = 0u; k <= 8u; ++k)
      {
        const auto shape = static_cast<CardShape2D>(k);
        const u32 others = CARD_FLAG_RECESSED_SLOT | CARD_FLAG_ERROR | CARD_FLAG_HIDDEN;
        const u32 f = with_card_shape(others, shape);
        if (!check(card_shape(f) == shape, "shape round trip") ||
            !check_eq(f & ~CARD_SHAPE_MASK, others, "other bits kept"))
          return false;
      }
      if (!check(card_shape(with_card_shape(with_card_shape(0u, CardShape2D::Note), CardShape2D::Tag)) == CardShape2D::Tag,
                 "replacing a shape"))
        return false;

      Scene2D s;
      make_row(s);
      s.cards[1].flags = with_card_shape(s.cards[1].flags, CardShape2D::Chamfer);
      s.beziers[0].flags |= BEZIER_FLAG_RAIL;
      Vec<u32> took;
      s.hide_card(1u, &took);
      s.restore_card(1u);
      for (u32 b : took)
        s.restore_connector(b);
      s.select_only(1u);
      s.toggle_selected(1u);
      return check(card_shape(s.cards[1].flags) == CardShape2D::Chamfer, "shape survives hide, restore and selection") &&
             check((s.beziers[0].flags & BEZIER_FLAG_RAIL) != 0u, "rail survives hide, restore and highlight") &&
             check(card_shape(s.cards[0].flags) == CardShape2D::Panel, "default shape is Panel");
    }

    auto test_selection() -> bool
    {
      Scene2D s;
      make_row(s);
      s.select_only(0u);
      s.toggle_selected(2u);
      if (!check_eq(s.selection.size(), usize(2), "two selected") || !check_eq(s.primary, 2u, "primary last added"))
        return false;
      if (!check((s.beziers[0].flags & BEZIER_FLAG_HIGHLIGHT) != 0u, "0->1 lit by card 0") ||
          !check((s.beziers[1].flags & BEZIER_FLAG_HIGHLIGHT) != 0u, "1->2 lit by card 2"))
        return false;
      s.toggle_selected(0u);
      if (!check((s.beziers[0].flags & BEZIER_FLAG_HIGHLIGHT) == 0u, "0->1 unlit"))
        return false;
      s.hide_card(2u);
      if (!check(s.selection.empty() && !s.is_selected(2u), "hidden card leaves the selection"))
        return false;
      s.restore_card(2u);
      return check(!s.is_selected(2u), "restored card not selected");
    }

    auto test_pick() -> bool
    {
      Scene2D s;
      make_row(s);
      if (!check_eq(s.pick_marker(102.0f, 31.0f, 8.0f), 1u, "nearest marker"))
        return false;
      if (!check_eq(s.pick_marker(102.0f, 31.0f, 8.0f, [](u32 m) { return m != 1u; }), INVALID_INDEX,
                    "filter rejects it"))
        return false;
      const Aabb2D everywhere{-1e6f, -1e6f, 1e6f, 1e6f};
      return check_eq(s.pick_connector(150.0f, 30.0f, 6.0f, everywhere), 0u, "connector midpoint") &&
             check_eq(s.pick_connector(150.0f, 300.0f, 6.0f, everywhere), INVALID_INDEX, "far from connectors");
    }

    auto test_live_index() -> bool
    {
      Scene2D s;
      make_row(s);
      const u64 t = 1'000'000'000ull;
      const u32 m = s.add_marker(Marker2D{900.0f, 30.0f, 0xFFFFFFFFu, pack_marker_flags(3u, false, false)});
      const u32 c = s.add_card(Card2D{900.0f, 0.0f, 100.0f, 60.0f, 0xFF00FF00u, 0u, m, 1u});
      if (!check_eq(s.index.pending_items().size(), usize(1), "appended card is pending"))
        return false;
      if (!check_eq(s.pick_card(950.0f, 30.0f), c, "pending card pickable"))
        return false;
      Vec<u32> vis;
      s.index.query_frustum(Aabb2D{850.0f, -10.0f, 1050.0f, 70.0f}, 16u, s.card_items(), vis);
      if (!check_eq(vis.size(), usize(1), "pending card in frustum query"))
        return false;
      if (!check_not(s.index.rebuild_if_due(s.card_items(), 4u, false, 0u), "not idle yet (time before the change)"))
        return false;
      if (!check_not(s.index.rebuild_if_due(s.card_items(), 4u, true, au::time::monotonic_ns() + 10 * t),
                     "interaction postpones"))
        return false;
      if (!check(s.index.rebuild_if_due(s.card_items(), 4u, false, au::time::monotonic_ns() + 10 * t),
                 "rebuild once idle"))
        return false;
      return check(s.index.pending_items().empty() && s.index.in_tree(c), "card folded into the tree");
    }

    auto test_text_cache() -> bool
    {
      TextRunCache cache;
      Vec<GlyphQuad> out;
      u32 layouts = 0;
      auto layout = [&](f32 ox, f32 oy, Vec<GlyphQuad> &dst) {
        ++layouts;
        emit_text("Hello", ox + 5.0f, oy + 10.0f, 12.0f, 200.0f, 0xFFFFFFFFu, TextAlign::Left, 7u, 4096u, dst);
      };
      cache.begin_frame(1u);
      cache.emit(7u, 42u, 100.0f, 100.0f, 4096u, out, layout);
      const f32 first_x = out[0].x;
      out.clear();
      cache.begin_frame(1u);
      cache.emit(7u, 42u, 130.0f, 100.0f, 4096u, out, layout);
      if (!check_eq(layouts, 1u, "moved owner reuses the run") || !check_approx(out[0].x, first_x + 30.0f, "shifted"))
        return false;
      out.clear();
      cache.emit(7u, 43u, 130.0f, 100.0f, 4096u, out, layout);
      if (!check_eq(layouts, 2u, "new key lays out again"))
        return false;
      out.clear();
      cache.emit(7u, 43u, 130.0f, 100.0f, 3u, out, layout);
      if (!check_eq(out.size(), usize(3), "cap respected"))
        return false;
      cache.begin_frame(2u);
      out.clear();
      cache.emit(7u, 43u, 130.0f, 100.0f, 4096u, out, layout);
      return check_eq(layouts, 3u, "new generation drops runs");
    }
  };

  const test::AutoRegister<IAVisScene2DTestBlock> _registered;
} // namespace
