// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file iavis-scene2d.cppm
 * @brief GPU-free 2D scene records (Card2D, Marker2D, Bezier2D, Primitive2D) and the editable
 *        scene built on them: live BVH index, connector incidence, hide/restore, selection,
 *        dirty patches and picking. iavis.canvas2d re-exports this module and draws its records.
 * @module iavis.scene2d
 */

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

export module iavis.scene2d;

export import auxid;
export import iavis.spatial;

export namespace iavis
{
  // 32-byte GPU-aligned optimized SDF card primitive (header + body + optional recessed slot + state borders).
  struct alignas(16) Card2D
  {
    f32 x;
    f32 y;
    f32 w;
    f32 h;
    u32 header_rgba;
    u32 flags;        // bit 0: recessed value slot, bit 1: error border, bit 2: selected, bit 4 (16u): deleted/hidden,
                      // bits 8..11: CardShape2D
    u32 marker_start; // first index into Marker2D array
    u32 marker_count; // number of markers owned by this card
  };
  static_assert(sizeof(Card2D) == 32);

  inline constexpr u32 CARD_FLAG_RECESSED_SLOT = 1u << 0u;
  inline constexpr u32 CARD_FLAG_ERROR = 1u << 1u;
  // Draws the selection outline, same as Canvas2DFrameParams::selected_card. Lets any number of
  // cards show as selected; only selected_card / dragging_card are also raised to the top.
  inline constexpr u32 CARD_FLAG_SELECTED = 1u << 2u;
  inline constexpr u32 CARD_FLAG_HIDDEN = 1u << 4u;

  // A card's outline and how it shows its colour (header_rgba is the accent). Every shape stays
  // inside the card's rectangle, so picking and culling do not depend on it. The title row is the
  // top 30 world units.
  enum class CardShape2D : u8
  {
    Panel = 0,      // rounded corners, accent spine down the left edge
    Soft = 1,       // large radius, body tinted with the accent
    Chamfer = 2,    // cut corners, accent rule along the top
    Tag = 3,        // right end comes to a point, tinted body
    Subroutine = 4, // accent rules just inside both side edges
    RoundLeft = 5,  // left end fully rounded, accent outline
    RoundRight = 6, // right end fully rounded, accent outline
    Folder = 7,     // tab on the top left, in the accent
    Note = 8,       // folded top right corner
  };

  inline constexpr u32 CARD_SHAPE_SHIFT = 8u;
  inline constexpr u32 CARD_SHAPE_MASK = 0xFu << CARD_SHAPE_SHIFT;

  // `flags` with its shape bits replaced by `shape`.
  [[nodiscard]] constexpr auto with_card_shape(u32 flags, CardShape2D shape) noexcept -> u32
  {
    return (flags & ~CARD_SHAPE_MASK) | (static_cast<u32>(shape) << CARD_SHAPE_SHIFT);
  }

  [[nodiscard]] constexpr auto card_shape(u32 flags) noexcept -> CardShape2D
  {
    return static_cast<CardShape2D>((flags & CARD_SHAPE_MASK) >> CARD_SHAPE_SHIFT);
  }

  // 16-byte GPU-aligned SDF marker primitive (circular dot or directional chevron).
  struct alignas(16) Marker2D
  {
    f32 world_x;
    f32 world_y;
    u32 rgba;
    u32 marker_flags; // bit 0: right-facing, bit 1: flow pin (upright bar) vs data pin (rounded square),
                      // bit 2: connected/lit, bits 3..31: owner card ID
  };
  static_assert(sizeof(Marker2D) == 16);

  [[nodiscard]] constexpr auto pack_marker_flags(u32 owner_card_id, bool is_right, bool is_chevron,
                                                 bool is_connected = false) noexcept -> u32
  {
    return (owner_card_id << 3u) | (is_connected ? 4u : 0u) | (is_chevron ? 2u : 0u) | (is_right ? 1u : 0u);
  }

  inline constexpr u32 MARKER_FLAG_RIGHT = 1u << 0u;
  inline constexpr u32 MARKER_FLAG_CHEVRON = 1u << 1u;
  inline constexpr u32 MARKER_FLAG_CONNECTED = 1u << 2u;
  inline constexpr u32 MARKER_OWNER_SHIFT = 3u;

  [[nodiscard]] constexpr auto marker_owner(const Marker2D &m) noexcept -> u32
  {
    return m.marker_flags >> MARKER_OWNER_SHIFT;
  }

  // 32-byte GPU-aligned cubic Bezier connector ribbon.
  struct alignas(16) Bezier2D
  {
    f32 x0;
    f32 y0;
    f32 x1;
    f32 y1;
    u32 rgba;
    u32 src_card;
    u32 dst_card;
    u32 flags; // bit 0: highlighted, bit 1 (2u): deleted/hidden, bit 2 (4u): rail
  };
  static_assert(sizeof(Bezier2D) == 32);

  // Draws the bezier gold and above other connectors, like one attached to selected_card.
  // Set it on the connectors of every CARD_FLAG_SELECTED card for a multi-selection.
  inline constexpr u32 BEZIER_FLAG_HIGHLIGHT = 1u << 0u;
  inline constexpr u32 BEZIER_FLAG_HIDDEN = 1u << 1u;
  // Draws the connector as two thin rails instead of one line (used for control-flow wires).
  inline constexpr u32 BEZIER_FLAG_RAIL = 1u << 2u;

  // Shape types supported by generic layered SDF Primitive2D.
  enum class ShapeKind2D : u8
  {
    RoundedRect = 0,
    Circle = 1,
    Ring = 2,
    ChevronRight = 3,
    ChevronLeft = 4,
    Line = 5, // interprets (x, y, w, h) as (x0, y0, x1, y1)
  };

  // Packs ShapeKind2D, corner radius (world units, 0..255), border thickness (px, 0..63.75), and hidden bit.
  [[nodiscard]] inline auto pack_primitive_params(ShapeKind2D kind, u8 radius_world = 0u, f32 border_px = 0.0f,
                                                  bool hidden = false) noexcept -> u32
  {
    const u32 k = static_cast<u32>(kind) & 0xFu;
    const u32 r = static_cast<u32>(radius_world) & 0xFFu;
    const u32 b = static_cast<u32>(std::clamp<long>(std::lround(border_px * 4.0f), 0l, 255l)) & 0xFFu;
    return k | (r << 4u) | (b << 12u) | (hidden ? (1u << 20u) : 0u);
  }

  // 32-byte GPU-aligned generic layered SDF primitive (usable both retained GPU-culled and immediate overlay).
  struct alignas(16) Primitive2D
  {
    f32 x;
    f32 y;
    f32 w;
    f32 h;
    u32 fill_rgba;
    u32 border_rgba;
    u32 params;  // packed via pack_primitive_params()
    u32 z_order; // hardware depth rank (matches Card2D index space, or INVALID_INDEX for top overlay)
  };
  static_assert(sizeof(Primitive2D) == 32);

  // Immediate-mode live Bezier overlay preview (e.g., interactive wire dragging).
  struct OverlayWire2D
  {
    bool active = false;
    bool snapped = false;
    f32 x0 = 0.0f;
    f32 y0 = 0.0f;
    f32 x1 = 0.0f;
    f32 y1 = 0.0f;
    u32 rgba = 0xFFFFFFFFu;
  };

  // Tracks dirty element indices for O(dirty) partial GPU buffer patching via a 16 KB staging buffer.
  struct DirtyPatches2D
  {
    au::Vec<u32> cards;
    au::Vec<u32> markers;
    au::Vec<u32> beziers;
    au::Vec<u32> primitives;

    [[nodiscard]] auto has_any() const noexcept -> bool
    {
      return !cards.empty() || !markers.empty() || !beziers.empty() || !primitives.empty();
    }

    auto clear() noexcept -> void
    {
      cards.clear();
      markers.clear();
      beziers.clear();
      primitives.clear();
    }
  };


  // Strided BVH view of a card array (see RectItems2D).
  [[nodiscard]] inline auto card_items(au::Span<const Card2D> cards) noexcept -> RectItems2D
  {
    return RectItems2D{
        .base = reinterpret_cast<const u8 *>(cards.data()),
        .stride = sizeof(Card2D),
        .count = static_cast<u32>(cards.size()),
        .rect_offset = static_cast<u32>(offsetof(Card2D, x)),
        .rgba_offset = static_cast<u32>(offsetof(Card2D, header_rgba)),
        .flags_offset = static_cast<u32>(offsetof(Card2D, flags)),
    };
  }

  // When LiveRectIndex2D folds pending changes into a fresh BVH.
  struct RebuildPolicy2D
  {
    u64 idle_ns = 300'000'000ull;    // no changes for this long before an optional rebuild
    u32 force_pending_items = 4096u; // this many items outside the tree rebuilds at once, idle or not
    u32 free_rebuild_items = 65536u; // up to this many live items a rebuild is cheap: always do it when idle
    u32 min_pending_items = 64u;     // bigger sets: rebuild when idle and this many items are outside the tree...
    u32 change_fraction = 64u;       // ...or the pending changes reach live_items / change_fraction
  };

  // A FlatBvh that stays correct while items are added, moved, hidden and restored.
  //
  // Items the tree was built with are refit in place. Items it doesn't contain (appended, or hidden
  // at the last build and restored since) wait in a pending list that every query scans linearly.
  // Hidden items stay in the tree as tombstones. rebuild_if_due() folds all of that into a new
  // tree according to `policy`. Every query takes the current item view, since the records can
  // move in memory between calls.
  class LiveRectIndex2D
  {
public:
    RebuildPolicy2D policy{};

    auto clear() -> void;

    // Full build; clears the pending list. `hidden_mask` marks items to leave out.
    auto build(const RectItems2D &items, u32 hidden_mask) -> void;

    // Takes a tree built elsewhere (for example loaded from a file) for the current items.
    auto adopt(FlatBvh &&bvh, u32 hidden_mask) -> void;

    // Call after an item's rectangle or hidden flag changed, or after appending it. `structural`
    // (added / hidden / restored) counts toward the rebuild policy; plain moves don't.
    auto update_item(u32 item, const RectItems2D &items, bool structural, u64 now_ns) -> void;

    auto query_frustum(const Aabb2D &frustum, u32 max_items, const RectItems2D &items, au::Vec<u32> &out) const
        -> void;

    // Topmost (highest index) visible item under the point, or INVALID_INDEX.
    [[nodiscard]] auto hit_test(f32 wx, f32 wy, const RectItems2D &items) const -> u32;

    // BVH clusters plus each pending item as its own single-item cluster.
    auto query_lod2_clusters(const Aabb2D &frustum, f32 zoom, f32 cluster_px_threshold, u32 max_clusters,
                             const RectItems2D &items, au::Vec<Cluster2D> &out) const -> void;

    // Rebuilds if the policy says so; returns true if it did. `interacting` (a drag in progress)
    // postpones everything except the forced rebuild.
    auto rebuild_if_due(const RectItems2D &items, u32 live_items, bool interacting, u64 now_ns) -> bool;

    [[nodiscard]] auto bvh() const noexcept -> const FlatBvh &
    {
      return m_bvh;
    }

    [[nodiscard]] auto pending_items() const noexcept -> au::Span<const u32>
    {
      return au::Span<const u32>(m_pending.data(), m_pending.size());
    }

    [[nodiscard]] auto pending_changes() const noexcept -> u32
    {
      return m_pending_changes;
    }

    [[nodiscard]] auto in_tree(u32 item) const noexcept -> bool
    {
      return item < m_bvh.item_to_leaf.size() && m_bvh.item_to_leaf[item] != INVALID_INDEX;
    }

    [[nodiscard]] auto last_build_ms() const noexcept -> f32
    {
      return m_last_build_ms;
    }

    [[nodiscard]] auto memory_bytes() const noexcept -> usize
    {
      return m_bvh.memory_bytes() + m_pending.capacity() * sizeof(u32);
    }

private:
    FlatBvh m_bvh;
    au::Vec<u32> m_pending;
    u32 m_hidden_mask = CARD_FLAG_HIDDEN;
    u32 m_pending_changes = 0;
    u64 m_last_change_ns = 0;
    f32 m_last_build_ms = 0.0f;
  };

  // An editable 2D node-graph scene: cards with markers (ports) joined by connectors.
  //
  // The records (cards, markers, beziers) are exactly what Canvas2D uploads; everything else is
  // plain per-field columns. Each connector runs between two markers (bezier_src_marker /
  // bezier_dst_marker), and the marker's owner bits name its card, so moving a card can drag its
  // markers and every connector end attached to them. Removal is by hiding (CARD_FLAG_HIDDEN /
  // BEZIER_FLAG_HIDDEN), so indices never change and a hide can be undone with restore_*.
  //
  // Every mutation queues the touched records in `dirty` for Canvas2D's partial upload and keeps
  // `index` (the card BVH) correct. Building: add_card / add_marker / add_connector in any order,
  // then finalize(). Anything added after finalize() is linked incrementally.
  class Scene2D
  {
public:
    // --- Render records ---
    au::Vec<Card2D> cards;
    au::Vec<Marker2D> markers;
    au::Vec<Bezier2D> beziers;

    // --- Per-connector columns ---
    au::Vec<u32> bezier_src_marker;
    au::Vec<u32> bezier_dst_marker;

    // --- Per-marker column: live connectors attached (drives MARKER_FLAG_CONNECTED) ---
    au::Vec<u32> marker_links;

    // --- Card -> connector incidence: CSR built by finalize() plus an overflow map for later links ---
    au::Vec<u32> card_adj_offset;
    au::Vec<u32> card_adj;
    au::HashMap<u32, au::Vec<u32>> card_adj_extra;

    // --- Selection: ordered card list; `primary` is the most recently added (INVALID_INDEX if none) ---
    au::Vec<u32> selection;
    u32 primary = INVALID_INDEX;

    LiveRectIndex2D index;
    DirtyPatches2D dirty;

    auto clear() -> void;

    // Appends; returns the new index. A card's markers must be contiguous at marker_start.
    auto add_card(const Card2D &card) -> u32;
    auto add_marker(const Marker2D &marker) -> u32;
    // Endpoints are copied from the markers; src_card / dst_card come from their owners.
    auto add_connector(u32 src_marker, u32 dst_marker, u32 rgba, u32 flags = 0u) -> u32;

    // Recomputes connector endpoints, link counts and the incidence CSR, and builds the BVH (unless
    // `build_index` is false, for a caller that adopts a saved tree). Call it on an empty scene too
    // before editing it, so later additions are linked and patched incrementally.
    auto finalize(bool build_index = true) -> void;

    [[nodiscard]] auto card_count() const noexcept -> u32
    {
      return static_cast<u32>(cards.size());
    }

    [[nodiscard]] auto marker_count() const noexcept -> u32
    {
      return static_cast<u32>(markers.size());
    }

    [[nodiscard]] auto connector_count() const noexcept -> u32
    {
      return static_cast<u32>(beziers.size());
    }

    [[nodiscard]] auto is_card_live(u32 card) const noexcept -> bool
    {
      return card < cards.size() && (cards[card].flags & CARD_FLAG_HIDDEN) == 0u;
    }

    [[nodiscard]] auto is_connector_live(u32 b) const noexcept -> bool
    {
      return b < beziers.size() && (beziers[b].flags & BEZIER_FLAG_HIDDEN) == 0u;
    }

    [[nodiscard]] auto card_items() const noexcept -> RectItems2D
    {
      return iavis::card_items(au::Span<const Card2D>(cards.data(), cards.size()));
    }

    // Invokes fn(u32 connector) for every live connector touching `card`.
    template<typename Fn>
    auto for_each_connector(u32 card, Fn &&fn) const -> void
    {
      if (static_cast<usize>(card) + 1u < card_adj_offset.size())
      {
        for (u32 k = card_adj_offset[card]; k < card_adj_offset[card + 1u]; ++k)
        {
          if (is_connector_live(card_adj[k]))
            fn(card_adj[k]);
        }
      }
      if (const auto *extra = card_adj_extra.find(card))
      {
        for (u32 b : *extra)
        {
          if (is_connector_live(b))
            fn(b);
        }
      }
    }

    // --- Editing (all queue dirty patches and keep `index` current) ---

    // Moves the card's top-left corner; its markers and attached connector ends follow.
    auto move_card(u32 card, f32 x, f32 y, u64 now_ns = 0) -> bool;

    // Hides the card and every live connector touching it; returns those connectors so a caller
    // can restore them (restore the card first). Returns false if it was already hidden.
    auto hide_card(u32 card, au::Vec<u32> *hidden_connectors = nullptr, u64 now_ns = 0) -> bool;
    auto restore_card(u32 card, u64 now_ns = 0) -> bool;
    auto hide_connector(u32 b) -> bool;
    // Refuses unless both end cards are live.
    auto restore_connector(u32 b) -> bool;

    // --- Selection (keeps CARD_FLAG_SELECTED on cards and BEZIER_FLAG_HIGHLIGHT on their connectors) ---
    [[nodiscard]] auto is_selected(u32 card) const noexcept -> bool
    {
      return card < cards.size() && (cards[card].flags & CARD_FLAG_SELECTED) != 0u;
    }
    auto select_only(u32 card) -> void; // INVALID_INDEX just clears
    auto toggle_selected(u32 card) -> void;
    auto clear_selection() -> void;
    // Drops hidden cards from the selection (clearing their flag, so a restore doesn't bring them
    // back looking selected).
    auto prune_selection() -> void;
    // Recomputes BEZIER_FLAG_HIGHLIGHT for one connector.
    auto refresh_highlight(u32 b) -> void;

    // --- Picking (world coordinates) ---
    [[nodiscard]] auto pick_card(f32 wx, f32 wy) const -> u32;

    // Nearest marker within radius on live cards, accepted by filter(u32 marker) -> bool.
    template<typename Filter>
    [[nodiscard]] auto pick_marker(f32 wx, f32 wy, f32 radius, Filter &&filter) const -> u32
    {
      const Aabb2D box{wx - radius, wy - radius, wx + radius, wy + radius};
      index.query_frustum(box, 64u, card_items(), m_scratch);
      u32 best = INVALID_INDEX;
      f32 best_d2 = radius * radius;
      for (u32 card : m_scratch)
      {
        if (!is_card_live(card))
          continue;
        const Card2D &c = cards[card];
        for (u32 k = 0; k < c.marker_count; ++k)
        {
          const u32 m = c.marker_start + k;
          const f32 dx = wx - markers[m].world_x;
          const f32 dy = wy - markers[m].world_y;
          const f32 d2 = dx * dx + dy * dy;
          if (d2 <= best_d2 && filter(m))
          {
            best_d2 = d2;
            best = m;
          }
        }
      }
      return best;
    }

    [[nodiscard]] auto pick_marker(f32 wx, f32 wy, f32 radius) const -> u32
    {
      return pick_marker(wx, wy, radius, [](u32) { return true; });
    }

    // Closest live connector within `threshold` world units. Small scenes test every connector;
    // above LINEAR_PICK_LIMIT only those touching cards within `search_box`.
    [[nodiscard]] auto pick_connector(f32 wx, f32 wy, f32 threshold, const Aabb2D &search_box) const -> u32;

    static constexpr u32 LINEAR_PICK_LIMIT = 16384u;

    [[nodiscard]] auto memory_bytes() const noexcept -> usize;

private:
    auto set_selected_flag(u32 card, bool on) -> void;
    auto link_connector(u32 b) -> void;
    auto add_marker_link(u32 m, i32 delta) -> void;
    auto update_connector_ends(u32 b) -> void;

    mutable au::Vec<u32> m_scratch; // picking candidates
    bool m_finalized = false;
  };
} // namespace iavis
