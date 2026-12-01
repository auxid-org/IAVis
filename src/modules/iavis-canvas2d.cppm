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
export import iavis.scene2d; // Card2D, Marker2D, Bezier2D, Primitive2D, DirtyPatches2D

export namespace iavis
{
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
