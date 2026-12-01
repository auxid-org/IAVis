// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file iavis-canvas2d.cppm
 * @brief GPU-driven 2D canvas renderer supporting 1M+ SDF cards, markers, cubic Beziers,
 *        generic layered SDF primitives, SDF font text, and LOD 2 BVH clusters via IAGHI.
 * @module iavis.canvas2d
 */

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

export module iavis.canvas2d;

export import auxid;
export import iaghi;
export import iavis.spatial;
export import iavis.text;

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
    u32 flags;        // bit 0: recessed value slot, bit 1: error border, bit 2: selected, bit 4 (16u): deleted/hidden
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

  // 16-byte GPU-aligned SDF marker primitive (circular dot or directional chevron).
  struct alignas(16) Marker2D
  {
    f32 world_x;
    f32 world_y;
    u32 rgba;
    u32 marker_flags; // bit 0: right-facing, bit 1: chevron vs dot, bit 2: connected/lit, bits 3..31: owner card ID
  };
  static_assert(sizeof(Marker2D) == 16);

  [[nodiscard]] constexpr auto pack_marker_flags(u32 owner_card_id, bool is_right, bool is_chevron,
                                                 bool is_connected = false) noexcept -> u32
  {
    return (owner_card_id << 3u) | (is_connected ? 4u : 0u) | (is_chevron ? 2u : 0u) | (is_right ? 1u : 0u);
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
    u32 flags; // bit 0: highlighted, bit 1 (2u): deleted/hidden
  };
  static_assert(sizeof(Bezier2D) == 32);

  // Draws the bezier gold and above other connectors, like one attached to selected_card.
  // Set it on the connectors of every CARD_FLAG_SELECTED card for a multi-selection.
  inline constexpr u32 BEZIER_FLAG_HIGHLIGHT = 1u << 0u;
  inline constexpr u32 BEZIER_FLAG_HIDDEN = 1u << 1u;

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

  // Retained scene buffers owned by the caller and mirrored on GPU by Canvas2D.
  struct Canvas2DSceneData
  {
    au::Span<const Card2D> cards{};
    au::Span<const Marker2D> markers{};
    au::Span<const Bezier2D> beziers{};
    au::Span<const Primitive2D> primitives{};
    u64 generation = 0; // increment to force a full GPU re-upload
  };

  // Per-frame rendering parameters passed to Canvas2D::render_frame().
  struct Canvas2DFrameParams
  {
    Camera2D camera{};
    LodLevel lod = LodLevel::Lod0_Full;
    f32 time_sec = 0.0f;
    f32 clear_color[4] = {0.039f, 0.043f, 0.055f, 1.0f};
    bool draw_grid = true;

    u32 selected_card = INVALID_INDEX;
    u32 hovered_card = INVALID_INDEX;
    u32 dragging_card = INVALID_INDEX;
    u32 selected_bezier = INVALID_INDEX;
    u32 hovered_marker = INVALID_INDEX;
    u32 snap_marker = INVALID_INDEX;

    au::Span<const Cluster2D> clusters{};
    au::Span<const GlyphQuad> glyphs{};
    au::Span<const Primitive2D> overlay_primitives{};
    OverlayWire2D overlay_wire{};
  };

  struct Canvas2DInitInfo
  {
    const char *app_name = "IAVisCanvas2D";
    u32 framebuffer_width = 1280u;
    u32 framebuffer_height = 720u;
    bool validation_enabled = true;
    ghi::SurfaceCreationCallback surface_callback = nullptr;
    void *surface_user_data = nullptr;
  };

  /**
   * @brief High-scale GPU-driven 2D canvas renderer built on IAGHI (WebGPU WGSL & Vulkan GLSL 450).
   */
  class Canvas2D
  {
public:
    static constexpr u32 MAX_GPU_VIS_CARDS = 65536u;
    static constexpr u32 MAX_GPU_VIS_MARKERS = 262144u;
    static constexpr u32 MAX_GPU_VIS_BEZIERS = 262144u;
    static constexpr u32 MAX_GPU_VIS_PRIMS = 65536u;
    static constexpr u32 MAX_CLUSTERS = 16384u;
    static constexpr u32 INITIAL_GLYPH_CAPACITY = 65536u;
    static constexpr u32 MAX_VISIBLE_GLYPHS = 262144u;
    static constexpr u32 INITIAL_OVERLAY_PRIM_CAPACITY = 256u;
    static constexpr u32 MAX_OVERLAY_PRIMS = 65536u;
    static constexpr u64 PATCH_STAGING_BYTES = 16384u; // 16 KB partial update staging budget per frame in flight

    Canvas2D() = default;
    ~Canvas2D()
    {
      shutdown();
    }

    Canvas2D(const Canvas2D &) = delete;
    auto operator=(const Canvas2D &) -> Canvas2D & = delete;

    // Asynchronous initialization (recommended for WebGPU/Emscripten). Poll status(): 0=pending, 1=ready, -1=failed.
    auto init_async(const Canvas2DInitInfo &info) -> void;

    // Synchronous initialization (for native Vulkan desktop/offscreen apps).
    [[nodiscard]] auto init_sync(const Canvas2DInitInfo &info) -> au::Result<void>;

    // Attach to an existing caller-owned IAGHI device (Canvas2D will not destroy the device on shutdown).
    [[nodiscard]] auto init_with_device(ghi::Device device, u32 fb_w, u32 fb_h) -> au::Result<void>;

    auto shutdown() -> void;

    [[nodiscard]] auto status() const noexcept -> i32
    {
      return m_status;
    }

    [[nodiscard]] auto last_error() const noexcept -> const char *
    {
      return m_last_error.empty() ? "" : m_last_error.c_str();
    }

    auto set_error(const char *msg) -> void
    {
      m_status = -1;
      m_last_error = au::String(msg ? msg : "Unknown GPU error");
    }

    [[nodiscard]] auto device() const noexcept -> ghi::Device
    {
      return m_device;
    }

    auto resize(u32 fb_w, u32 fb_h) -> void;

    // Force a full upload of all retained scene buffers.
    [[nodiscard]] auto sync_scene(const Canvas2DSceneData &scene) -> au::Result<void>;

    // Applies dirty patches or full sync if needed, runs GPU compute culling, and draws one frame.
    // Returns 1 if a frame was rendered, 0 otherwise.
    auto render_frame(const Canvas2DSceneData &scene, DirtyPatches2D &dirty, const Canvas2DFrameParams &params) -> i32;

private:
    struct PendingCopy
    {
      ghi::Buffer dst{nullptr};
      u64 src_offset = 0;
      u64 dst_offset = 0;
      u64 size = 0;
    };

    auto setup_resources(ghi::Device device) -> au::Result<void>;
    auto update_scene_descriptor_tables() -> void;
    auto upload_static_storage_buffer(ghi::Buffer &target, const void *data, usize used_bytes, usize alloc_bytes,
                                      const char *debug_name) -> au::Result<void>;
    auto ensure_glyph_buffer_capacity(u32 required_glyphs) -> au::Result<void>;
    auto ensure_overlay_prim_capacity(u32 required_prims) -> au::Result<void>;
    auto prepare_dirty_patches(const Canvas2DSceneData &scene, DirtyPatches2D &dirty, u64 staging_slot_offset,
                               au::Vec<PendingCopy> &out_copies) -> bool;

    ghi::Device m_device{nullptr};
    bool m_owns_device = false;
    bool m_owns_ghi_utils = false;
    i32 m_status = 0; // 0=pending, 1=ready, -1=failed
    au::String m_last_error;

    u32 m_fb_w = 1280u;
    u32 m_fb_h = 720u;
    u64 m_uploaded_generation = ~0ULL;

    // Capacities of retained GPU storage buffers (with headroom for interactive appends)
    u32 m_cards_cap = 0;
    u32 m_markers_cap = 0;
    u32 m_beziers_cap = 0;
    u32 m_prims_cap = 0;
    u32 m_glyph_capacity = INITIAL_GLYPH_CAPACITY;
    u32 m_overlay_prim_capacity = INITIAL_OVERLAY_PRIM_CAPACITY;

    // Buffers
    ghi::Buffer m_camera_buf{nullptr};
    ghi::Buffer m_overlay_wire_buf{nullptr};
    ghi::Buffer m_patch_staging_buf{nullptr};
    ghi::Buffer m_indirect_buf{nullptr};
    ghi::Buffer m_vis_cards_buf{nullptr};
    ghi::Buffer m_vis_markers_buf{nullptr};
    ghi::Buffer m_vis_beziers_buf{nullptr};
    ghi::Buffer m_vis_prims_buf{nullptr};
    ghi::Buffer m_clusters_buf{nullptr};
    ghi::Buffer m_glyphs_buf{nullptr};
    ghi::Buffer m_overlay_prims_buf{nullptr};

    // Retained scene buffers
    ghi::Buffer m_cards_buf{nullptr};
    ghi::Buffer m_markers_buf{nullptr};
    ghi::Buffer m_beziers_buf{nullptr};
    ghi::Buffer m_prims_buf{nullptr};

    // SDF font atlas texture & sampler
    ghi::Image m_atlas_image{nullptr};
    ghi::Sampler m_atlas_sampler{nullptr};

    // Binding layouts
    ghi::BindingLayout m_cull_layout{nullptr};
    ghi::BindingLayout m_grid_layout{nullptr};
    ghi::BindingLayout m_single_storage_layout{nullptr};  // clusters + overlay primitives
    ghi::BindingLayout m_indexed_storage_layout{nullptr}; // beziers, cards, markers, retained primitives
    ghi::BindingLayout m_text_layout{nullptr};
    ghi::BindingLayout m_overlay_wire_layout{nullptr};

    // Descriptor tables
    ghi::DescriptorTable m_cull_table{nullptr};
    ghi::DescriptorTable m_grid_table{nullptr};
    ghi::DescriptorTable m_cluster_table{nullptr};
    ghi::DescriptorTable m_overlay_prim_table{nullptr};
    ghi::DescriptorTable m_bezier_table{nullptr};
    ghi::DescriptorTable m_card_table{nullptr};
    ghi::DescriptorTable m_marker_table{nullptr};
    ghi::DescriptorTable m_prim_table{nullptr};
    ghi::DescriptorTable m_text_table{nullptr};
    ghi::DescriptorTable m_overlay_wire_table{nullptr};

    // Compute culling pipelines
    ghi::Pipeline m_reset_indirect_pipe{nullptr};
    ghi::Pipeline m_cull_cards_pipe{nullptr};
    ghi::Pipeline m_cull_beziers_pipe{nullptr};
    ghi::Pipeline m_cull_prims_pipe{nullptr};
    ghi::Pipeline m_clamp_indirect_pipe{nullptr};

    // Graphics pipelines
    ghi::Pipeline m_grid_pipe{nullptr};
    ghi::Pipeline m_cluster_pipe{nullptr};
    ghi::Pipeline m_bezier_pipe{nullptr};
    ghi::Pipeline m_prim_pipe{nullptr};
    ghi::Pipeline m_card_pipe{nullptr};
    ghi::Pipeline m_marker_pipe{nullptr};
    ghi::Pipeline m_text_pipe{nullptr};
    ghi::Pipeline m_overlay_wire_pipe{nullptr};
    ghi::Pipeline m_overlay_prim_pipe{nullptr};

    // Reusable scratch buffer for per-frame partial GPU copies
    au::Vec<PendingCopy> m_pending_copies;
  };
} // namespace iavis
