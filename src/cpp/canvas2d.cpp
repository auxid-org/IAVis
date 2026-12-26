// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// The canvas: compute shaders write the numbers of what is visible, and one indirect draw for each kind draws it.

module;

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
#  define IAVIS_IS_WEBGPU 1
#else
#  define IAVIS_IS_WEBGPU 0
#endif

module iavis.canvas2d;

import auxid;
import iaghi;
import iavis.scene2d;
import iavis.spatial;
import iavis.text;
#if !IAVIS_IS_WEBGPU
// Not there on the web, where only the 3D part needs it.
import iaghi.utils;
#endif

#if IAVIS_IS_WEBGPU
#  include "../hpp/canvas2d_shaders_wgsl.hpp"
#else
#  include "../hpp/canvas2d_shaders_glsl.hpp"
#endif

namespace iavis
{
  using iaghi::BindingLayoutEntry;
  using iaghi::BindingType;
  using iaghi::BlendMode;
  using iaghi::BufferUsage;
  using iaghi::DescriptorUpdate;
  using iaghi::ShaderStage;

  namespace
  {
    // -----------------------------------------------------------------------------
    // What the shaders read, so the order and the gaps matter
    // -----------------------------------------------------------------------------

    struct CameraData
    {
      f32 origin_x{0.0f};
      f32 origin_y{0.0f};
      f32 zoom{1.0f};
      f32 viewport_w{0.0f};
      f32 viewport_h{0.0f};
      f32 dpr{1.0f};
      u32 lod_level{0};
      u32 card_count{0};
      u32 bezier_count{0};
      u32 selected_card{INVALID_INDEX};
      u32 hovered_card{INVALID_INDEX};
      u32 max_vis_cards{0};
      u32 max_vis_markers{0};
      u32 max_vis_beziers{0};
      f32 frustum_min_x{0.0f};
      f32 frustum_min_y{0.0f};
      f32 frustum_max_x{0.0f};
      f32 frustum_max_y{0.0f};
      f32 time_sec{0.0f};
      f32 sdf_px_range{0.0f};
      u32 selected_bezier{INVALID_INDEX};
      u32 hovered_marker{INVALID_INDEX};
      u32 snap_marker{INVALID_INDEX};
      u32 dragging_card{INVALID_INDEX};
      u32 prim_count{0};
      u32 max_vis_prims{0};
      u32 output_is_srgb{0};
      u32 pad{0};
    };

    static_assert(sizeof(CameraData) == 112);

    struct OverlayWireData
    {
      f32 x0{0.0f};
      f32 y0{0.0f};
      f32 x1{0.0f};
      f32 y1{0.0f};
      u32 rgba{0};
      u32 is_snapped{0};
      u32 is_active{0};
      u32 pad{0};
    };

    static_assert(sizeof(OverlayWireData) == 32);

    // One indirect draw is four numbers, and there is one for each kind.
    constexpr u32 DRAW_SIZE = 4 * sizeof(u32);
    constexpr u64 CARD_DRAW = 0;
    constexpr u64 MARKER_DRAW = DRAW_SIZE;
    constexpr u64 BEZIER_DRAW = 2 * DRAW_SIZE;
    constexpr u64 PRIMITIVE_DRAW = 3 * DRAW_SIZE;

    // How many each compute shader looks at in one group.
    constexpr u32 GROUP_SIZE = 256;

    // -----------------------------------------------------------------------------
    // Lists on the GPU
    // -----------------------------------------------------------------------------

    // A buffer with room for more than is in it.
    struct StoredList
    {
      iaghi::Buffer buffer{};
      u32 capacity{0};
    };

    // Everything that never changes after the start.
    struct Pipelines
    {
      iaghi::Pipeline reset_draws{};
      iaghi::Pipeline cull_cards{};
      iaghi::Pipeline cull_beziers{};
      iaghi::Pipeline cull_primitives{};
      iaghi::Pipeline clamp_draws{};

      iaghi::Pipeline grid{};
      iaghi::Pipeline clusters{};
      iaghi::Pipeline beziers{};
      iaghi::Pipeline primitives{};
      iaghi::Pipeline cards{};
      iaghi::Pipeline markers{};
      iaghi::Pipeline text{};
      iaghi::Pipeline overlay_wire{};
      iaghi::Pipeline overlay_primitives{};
    };

    struct Layouts
    {
      iaghi::BindingLayout cull{};
      iaghi::BindingLayout grid{};
      // For a list of which everything is drawn.
      iaghi::BindingLayout list{};
      // For a list with the numbers of what is visible.
      iaghi::BindingLayout visible_list{};
      iaghi::BindingLayout text{};
      iaghi::BindingLayout overlay_wire{};
    };

    struct Tables
    {
      iaghi::DescriptorTable cull{};
      iaghi::DescriptorTable grid{};
      iaghi::DescriptorTable clusters{};
      iaghi::DescriptorTable overlay_primitives{};
      iaghi::DescriptorTable beziers{};
      iaghi::DescriptorTable cards{};
      iaghi::DescriptorTable markers{};
      iaghi::DescriptorTable primitives{};
      iaghi::DescriptorTable text{};
      iaghi::DescriptorTable overlay_wire{};
    };

    struct Buffers
    {
      iaghi::Buffer camera{};
      iaghi::Buffer overlay_wire{};
      // One part for each frame that the GPU may still be reading.
      iaghi::Buffer patches{};
      iaghi::Buffer draws{};
      iaghi::Buffer visible_cards{};
      iaghi::Buffer visible_markers{};
      iaghi::Buffer visible_beziers{};
      iaghi::Buffer visible_primitives{};
      iaghi::Buffer clusters{};
    };

    // Records that go from the patches to one of the lists.
    struct PendingCopy
    {
      iaghi::Buffer destination{};
      u64 source_offset{0};
      u64 destination_offset{0};
      u64 size{0};
    };

    // Room for some more, so that adding things one by one does not send everything each time.
    auto capacity_for(usize count, u32 least) -> u32
    {
      const u32 needed = static_cast<u32>(count);
      return needed + std::min(std::max(needed / 8, least), 8192u);
    }

    auto remove_doubles(Vec<u32> &indices) -> void
    {
      if (indices.size() < 2)
        return;
      std::ranges::sort(indices);
      usize kept = 1;
      for (usize i = 1; i < indices.size(); ++i)
      {
        const u32 index = indices[i];
        if (index != indices[kept - 1])
          indices[kept++] = index;
      }
      indices.resize(kept);
    }

    // In bytes.
    auto size_of_patches(const DirtyPatches2D &dirty) -> u64
    {
      return static_cast<u64>(dirty.cards.size()) * sizeof(Card2D) +
             static_cast<u64>(dirty.markers.size()) * sizeof(Marker2D) +
             static_cast<u64>(dirty.beziers.size()) * sizeof(Bezier2D) +
             static_cast<u64>(dirty.primitives.size()) * sizeof(Primitive2D);
    }

    auto is_srgb(iaghi::Format format) -> bool
    {
      return format == iaghi::Format::R8G8B8A8Srgb || format == iaghi::Format::B8G8R8A8Srgb;
    }

    auto srgb_to_linear(f32 channel) -> f32
    {
      const f32 c = std::clamp(channel, 0.0f, 1.0f);
      return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    // -----------------------------------------------------------------------------
    // Pipelines
    // -----------------------------------------------------------------------------

    // On WebGPU the two stages are functions in one text, and on Vulkan they are two texts.
    struct AU_LIFETIME(a) DrawSource
    {
#if IAVIS_IS_WEBGPU
      StringView AU_IN(a) code{};
      StringView AU_IN(a) vertex_entry{};
      StringView AU_IN(a) fragment_entry{};
#else
      StringView AU_IN(a) vertex_code{};
      StringView AU_IN(a) fragment_code{};
#endif
    };

    auto create_draw_pipeline(iaghi::Device &device, iaghi::BindingLayout layout, const DrawSource &source,
                              bool has_depth_test, BlendMode blend_mode = BlendMode::Alpha) -> Result<iaghi::Pipeline>
    {
#if IAVIS_IS_WEBGPU
      const String code = String::format("{}\n{}", canvas2d_wgsl::COMMON_TYPES_WGSL, source.code);
      const auto vertex = AU_TRY(device.create_shader_from_wgsl(code, ShaderStage::Vertex, source.vertex_entry));
      const auto fragment = AU_TRY(device.create_shader_from_wgsl(code, ShaderStage::Fragment, source.fragment_entry));
#else
      using iaghi::utils::create_shader_from_glsl;
      const String vertex_code = String::format("{}\n{}", canvas2d_glsl::COMMON_TYPES_GLSL, source.vertex_code);
      const String fragment_code = String::format("{}\n{}", canvas2d_glsl::COMMON_TYPES_GLSL, source.fragment_code);
      const auto vertex = AU_TRY(create_shader_from_glsl(device, vertex_code, ShaderStage::Vertex));
      const auto fragment = AU_TRY(create_shader_from_glsl(device, fragment_code, ShaderStage::Fragment));
#endif
      const iaghi::BindingLayout layouts[] = {layout};
      const auto pipeline = AU_TRY(device.create_graphics_pipeline({
          .vertex_shader = vertex,
          .fragment_shader = fragment,
          // All are drawn in one pass, which has a depth image.
          .depth_format = device.screen_depth_format(),
          .has_depth_test = has_depth_test,
          .cull_mode = iaghi::CullMode::None,
          .blend_mode = blend_mode,
          .binding_layouts = layouts,
      }));
      device.destroy_shader(vertex);
      device.destroy_shader(fragment);
      return pipeline;
    }

    // `source` is a function of the shader on WebGPU, and the code of one on Vulkan.
    auto create_cull_pipeline(iaghi::Device &device, iaghi::BindingLayout layout, StringView source)
        -> Result<iaghi::Pipeline>
    {
#if IAVIS_IS_WEBGPU
      const String code = String::format("{}\n{}", canvas2d_wgsl::COMMON_TYPES_WGSL, canvas2d_wgsl::CULL_COMPUTE_WGSL);
      const auto shader = AU_TRY(device.create_shader_from_wgsl(code, ShaderStage::Compute, source));
#else
      const String code =
          String::format("{}\n{}\n{}", canvas2d_glsl::COMMON_TYPES_GLSL, canvas2d_glsl::CULL_BINDINGS_GLSL, source);
      const auto shader = AU_TRY(iaghi::utils::create_shader_from_glsl(device, code, ShaderStage::Compute));
#endif
      const iaghi::BindingLayout layouts[] = {layout};
      const auto pipeline =
          AU_TRY(device.create_compute_pipeline({.compute_shader = shader, .binding_layouts = layouts}));
      device.destroy_shader(shader);
      return pipeline;
    }

    auto create_pipelines(iaghi::Device &device, const Layouts &layouts) -> Result<Pipelines>
    {
#if IAVIS_IS_WEBGPU
      using namespace canvas2d_wgsl;
      constexpr StringView RESET = "reset_indirect";
      constexpr StringView CULL_CARDS = "cull_cards";
      constexpr StringView CULL_BEZIERS = "cull_beziers";
      constexpr StringView CULL_PRIMITIVES = "cull_prims";
      constexpr StringView CLAMP = "clamp_indirect";
      const DrawSource grid{GRID_WGSL, "vs_grid", "fs_grid"};
      const DrawSource clusters{CLUSTER_WGSL, "vs_cluster", "fs_cluster"};
      const DrawSource beziers{BEZIER_WGSL, "vs_bezier", "fs_bezier"};
      const DrawSource primitives{PRIMITIVE_WGSL, "vs_primitive", "fs_primitive"};
      const DrawSource cards{CARD_WGSL, "vs_card", "fs_card"};
      const DrawSource markers{MARKER_WGSL, "vs_marker", "fs_marker"};
      const DrawSource text{TEXT_WGSL, "vs_text", "fs_text"};
      const DrawSource overlay_wire{OVERLAY_WIRE_WGSL, "vs_overlay_wire", "fs_overlay_wire"};
      const DrawSource overlay_primitives{OVERLAY_PRIMITIVE_WGSL, "vs_overlay_primitive", "fs_overlay_primitive"};
#else
      using namespace canvas2d_glsl;
      constexpr StringView RESET = CS_RESET_INDIRECT_GLSL;
      constexpr StringView CULL_CARDS = CS_CULL_CARDS_GLSL;
      constexpr StringView CULL_BEZIERS = CS_CULL_BEZIERS_GLSL;
      constexpr StringView CULL_PRIMITIVES = CS_CULL_PRIMS_GLSL;
      constexpr StringView CLAMP = CS_CLAMP_INDIRECT_GLSL;
      const DrawSource grid{VS_GRID_GLSL, FS_GRID_GLSL};
      const DrawSource clusters{VS_CLUSTER_GLSL, FS_CLUSTER_GLSL};
      const DrawSource beziers{VS_BEZIER_GLSL, FS_BEZIER_GLSL};
      const DrawSource primitives{VS_PRIMITIVE_GLSL, FS_PRIMITIVE_GLSL};
      const DrawSource cards{VS_CARD_GLSL, FS_CARD_GLSL};
      const DrawSource markers{VS_MARKER_GLSL, FS_MARKER_GLSL};
      const DrawSource text{VS_TEXT_GLSL, FS_TEXT_GLSL};
      const DrawSource overlay_wire{VS_OVERLAY_WIRE_GLSL, FS_OVERLAY_WIRE_GLSL};
      const DrawSource overlay_primitives{VS_OVERLAY_PRIMITIVE_GLSL, FS_PRIMITIVE_GLSL};
#endif
      Pipelines p;
      p.reset_draws = AU_TRY(create_cull_pipeline(device, layouts.cull, RESET));
      p.cull_cards = AU_TRY(create_cull_pipeline(device, layouts.cull, CULL_CARDS));
      p.cull_beziers = AU_TRY(create_cull_pipeline(device, layouts.cull, CULL_BEZIERS));
      p.cull_primitives = AU_TRY(create_cull_pipeline(device, layouts.cull, CULL_PRIMITIVES));
      p.clamp_draws = AU_TRY(create_cull_pipeline(device, layouts.cull, CLAMP));

      p.grid = AU_TRY(create_draw_pipeline(device, layouts.grid, grid, false, BlendMode::Opaque));
      p.clusters = AU_TRY(create_draw_pipeline(device, layouts.list, clusters, false));
      p.beziers = AU_TRY(create_draw_pipeline(device, layouts.visible_list, beziers, true));
      p.primitives = AU_TRY(create_draw_pipeline(device, layouts.visible_list, primitives, true));
      p.cards = AU_TRY(create_draw_pipeline(device, layouts.visible_list, cards, true));
      p.markers = AU_TRY(create_draw_pipeline(device, layouts.visible_list, markers, true));
      p.text = AU_TRY(create_draw_pipeline(device, layouts.text, text, true));
      p.overlay_wire = AU_TRY(create_draw_pipeline(device, layouts.overlay_wire, overlay_wire, false));
      p.overlay_primitives = AU_TRY(create_draw_pipeline(device, layouts.list, overlay_primitives, false));
      return p;
    }

    // -----------------------------------------------------------------------------
    // Layouts, tables and buffers
    // -----------------------------------------------------------------------------

    constexpr ShaderStage DRAWING = ShaderStage::Vertex | ShaderStage::Fragment;

    constexpr auto uniform_entry(u32 binding, ShaderStage stages) -> BindingLayoutEntry
    {
      return {.binding = binding, .stages = stages, .type = BindingType::UniformBuffer};
    }

    constexpr auto storage_entry(u32 binding, ShaderStage stages, bool is_read_only) -> BindingLayoutEntry
    {
      return {.binding = binding, .stages = stages, .type = BindingType::StorageBuffer, .is_read_only = is_read_only};
    }

    auto create_layouts(iaghi::Device &device) -> Result<Layouts>
    {
      constexpr ShaderStage COMPUTE = ShaderStage::Compute;
      constexpr ShaderStage VERTEX = ShaderStage::Vertex;

      const BindingLayoutEntry cull[] = {
          uniform_entry(0, COMPUTE),
          // The cards, beziers and primitives,
          storage_entry(1, COMPUTE, true),
          storage_entry(2, COMPUTE, true),
          storage_entry(3, COMPUTE, true),
          // which of them and of the markers are visible,
          storage_entry(4, COMPUTE, false),
          storage_entry(5, COMPUTE, false),
          storage_entry(6, COMPUTE, false),
          storage_entry(7, COMPUTE, false),
          // and how many.
          storage_entry(8, COMPUTE, false),
      };
      const BindingLayoutEntry grid[] = {uniform_entry(0, DRAWING)};
      const BindingLayoutEntry list[] = {uniform_entry(0, DRAWING), storage_entry(1, VERTEX, true)};
      const BindingLayoutEntry visible_list[] = {uniform_entry(0, DRAWING), storage_entry(1, VERTEX, true),
                                                 storage_entry(2, VERTEX, true)};
      const BindingLayoutEntry text[] = {
          uniform_entry(0, DRAWING),
          storage_entry(1, VERTEX, true),
          {.binding = 2, .stages = ShaderStage::Fragment, .type = BindingType::SampledImage},
          {.binding = 3, .stages = ShaderStage::Fragment, .type = BindingType::Sampler},
      };
      const BindingLayoutEntry overlay_wire[] = {uniform_entry(0, DRAWING), uniform_entry(1, DRAWING)};

      Layouts layouts;
      layouts.cull = AU_TRY(device.create_binding_layout(cull));
      layouts.grid = AU_TRY(device.create_binding_layout(grid));
      layouts.list = AU_TRY(device.create_binding_layout(list));
      layouts.visible_list = AU_TRY(device.create_binding_layout(visible_list));
      layouts.text = AU_TRY(device.create_binding_layout(text));
      layouts.overlay_wire = AU_TRY(device.create_binding_layout(overlay_wire));
      return layouts;
    }

    auto create_tables(iaghi::Device &device, const Layouts &layouts) -> Result<Tables>
    {
      // The camera has a copy for each frame, and every table has the camera.
      constexpr iaghi::DescriptorTableOptions OPTIONS{.is_frame_bound = true};
      Tables tables;
      tables.cull = AU_TRY(device.create_descriptor_table(layouts.cull, OPTIONS));
      tables.grid = AU_TRY(device.create_descriptor_table(layouts.grid, OPTIONS));
      tables.clusters = AU_TRY(device.create_descriptor_table(layouts.list, OPTIONS));
      tables.overlay_primitives = AU_TRY(device.create_descriptor_table(layouts.list, OPTIONS));
      tables.beziers = AU_TRY(device.create_descriptor_table(layouts.visible_list, OPTIONS));
      tables.cards = AU_TRY(device.create_descriptor_table(layouts.visible_list, OPTIONS));
      tables.markers = AU_TRY(device.create_descriptor_table(layouts.visible_list, OPTIONS));
      tables.primitives = AU_TRY(device.create_descriptor_table(layouts.visible_list, OPTIONS));
      tables.text = AU_TRY(device.create_descriptor_table(layouts.text, OPTIONS));
      tables.overlay_wire = AU_TRY(device.create_descriptor_table(layouts.overlay_wire, OPTIONS));
      return tables;
    }

    auto create_visible_list(iaghi::Device &device, u32 count, StringView name) -> Result<iaghi::Buffer>
    {
      return device.create_buffer({
          .size = static_cast<u64>(count) * sizeof(u32),
          .usage = BufferUsage::StaticStorage,
          .name = name,
      });
    }

    // For what is new in each picture.
    auto create_frame_buffer(iaghi::Device &device, u64 size, BufferUsage usage, StringView name)
        -> Result<iaghi::Buffer>
    {
      return device.create_buffer({.size = size, .usage = usage, .is_cpu_visible = true, .name = name});
    }

    auto create_buffers(iaghi::Device &device) -> Result<Buffers>
    {
      Buffers buffers;
      buffers.camera =
          AU_TRY(create_frame_buffer(device, sizeof(CameraData), BufferUsage::FrameBoundUniform, "camera"));
      buffers.overlay_wire =
          AU_TRY(create_frame_buffer(device, sizeof(OverlayWireData), BufferUsage::FrameBoundUniform, "overlay wire"));
      buffers.clusters =
          AU_TRY(create_frame_buffer(device, static_cast<u64>(Canvas2D::MAX_CLUSTER_COUNT) * sizeof(Cluster2D),
                                     BufferUsage::FrameBoundStorage, "clusters"));
      buffers.patches = AU_TRY(create_frame_buffer(device, Canvas2D::MAX_PATCH_SIZE * device.frame_count(),
                                                   BufferUsage::TransferSrc, "patches"));
      buffers.draws = AU_TRY(device.create_buffer({
          .size = static_cast<u64>(4) * DRAW_SIZE,
          .usage = BufferUsage::StaticStorage | BufferUsage::Indirect,
          .name = "draws",
      }));
      buffers.visible_cards = AU_TRY(create_visible_list(device, Canvas2D::MAX_VISIBLE_CARD_COUNT, "visible cards"));
      buffers.visible_markers =
          AU_TRY(create_visible_list(device, Canvas2D::MAX_VISIBLE_MARKER_COUNT, "visible markers"));
      buffers.visible_beziers =
          AU_TRY(create_visible_list(device, Canvas2D::MAX_VISIBLE_BEZIER_COUNT, "visible beziers"));
      buffers.visible_primitives =
          AU_TRY(create_visible_list(device, Canvas2D::MAX_VISIBLE_PRIMITIVE_COUNT, "visible primitives"));
      return buffers;
    }

    template<typename T>
    [[nodiscard]] auto send_all(iaghi::Device &device, StoredList &list, Span<const T> items, u32 spare,
                                StringView name) -> Result<void>
    {
      const u32 capacity = capacity_for(items.size(), spare);
      const auto buffer = AU_TRY(device.create_buffer({
          .size = static_cast<u64>(capacity) * sizeof(T),
          .usage = BufferUsage::StaticStorage | BufferUsage::TransferDst,
          .data = iaghi::bytes_of(items),
          .name = name,
      }));
      device.destroy_buffer(list.buffer);
      list = {.buffer = buffer, .capacity = capacity};
      return {};
    }

    // Shows a list and what is visible of it to the shaders that draw it.
    [[nodiscard]] auto show_list(iaghi::Device &device, iaghi::DescriptorTable table, iaghi::Buffer list,
                                 iaghi::Buffer visible) -> Result<void>
    {
      const DescriptorUpdate updates[] = {{.binding = 1, .buffer = list}, {.binding = 2, .buffer = visible}};
      return device.update_descriptor_table(table, updates);
    }

    // Makes room in a list that is new in each picture, up to `most`.
    template<typename T>
    [[nodiscard]] auto grow(iaghi::Device &device, StoredList &list, usize count, u32 least, u32 most,
                            iaghi::DescriptorTable table, StringView name) -> Result<void>
    {
      if (count <= list.capacity)
        return {};
      u32 capacity = std::max(list.capacity, least);
      while (capacity < count && capacity < most)
        capacity = std::min(capacity * 2, most);
      if (capacity == list.capacity)
        return {};

      const auto buffer = AU_TRY(
          create_frame_buffer(device, static_cast<u64>(capacity) * sizeof(T), BufferUsage::FrameBoundStorage, name));
      // The last pictures may still use the table.
      device.wait_idle();
      const DescriptorUpdate updates[] = {{.binding = 1, .buffer = buffer}};
      if (auto shown = device.update_descriptor_table(table, updates); shown.is_err())
      {
        device.destroy_buffer(buffer);
        return fail(std::move(shown.unwrap_err()));
      }
      device.destroy_buffer(list.buffer);
      list = {.buffer = buffer, .capacity = capacity};
      return {};
    }

    // Puts the records that have changed into the patches, and notes where they go from there.
    template<typename T>
    [[nodiscard]] auto write_patches(iaghi::Device &device, iaghi::Buffer patches, iaghi::Buffer destination,
                                     Span<const T> items, const Vec<u32> &changed, Vec<PendingCopy> &copies,
                                     u64 &offset) -> Result<void>
    {
      for (const u32 index : changed)
      {
        if (index >= items.size())
          continue;
        AU_TRY_DISCARD(device.write_buffer(patches, iaghi::bytes_of(items[index]), offset));
        copies.push_back({
            .destination = destination,
            .source_offset = offset,
            .destination_offset = static_cast<u64>(index) * sizeof(T),
            .size = sizeof(T),
        });
        offset += sizeof(T);
      }
      return {};
    }

  } // namespace

  // -----------------------------------------------------------------------------
  // State
  // -----------------------------------------------------------------------------

  // The device frees everything that is made here.
  struct Canvas2D::State
  {
    inline explicit State(iaghi::Device device) : device(std::move(device))
    {
    }

    [[nodiscard]] static auto create(iaghi::Device device) -> Result<State>;

    // Fills what stays the same in the tables.
    [[nodiscard]] auto fill_tables() -> Result<void>;
    // Fills the places of the lists, which are other buffers after they have grown.
    [[nodiscard]] auto show_lists() -> Result<void>;
    [[nodiscard]] auto add_atlas() -> Result<void>;

    [[nodiscard]] auto send_scene(const Canvas2DSceneData &scene) -> Result<void>;
    [[nodiscard]] auto needs_all(const Canvas2DSceneData &scene) const -> bool;

    auto cull(iaghi::Frame &frame, const CameraData &camera) const -> void;
    auto draw_lists(iaghi::Frame &frame, const CameraData &camera, LodLevel lod, u32 cluster_count,
                    u32 glyph_count) const -> void;

    iaghi::Device device;
    Pipelines pipelines{};
    Tables tables{};
    Buffers buffers{};

    StoredList cards{};
    StoredList markers{};
    StoredList beziers{};
    StoredList primitives{};
    StoredList glyphs{};
    StoredList overlay_primitives{};

    // The number of the scene that is on the GPU.
    Option<u64> generation{};
    // Kept for its memory.
    Vec<PendingCopy> copies{};
  };

  auto Canvas2D::State::create(iaghi::Device device) -> Result<State>
  {
    State state(std::move(device));
    const Layouts layouts = AU_TRY(create_layouts(state.device));
    state.pipelines = AU_TRY(create_pipelines(state.device, layouts));
    state.tables = AU_TRY(create_tables(state.device, layouts));
    state.buffers = AU_TRY(create_buffers(state.device));
    AU_TRY_DISCARD(state.fill_tables());
    AU_TRY_DISCARD(state.add_atlas());
    AU_TRY_DISCARD(grow<GlyphQuad>(state.device, state.glyphs, 1, 65536, MAX_GLYPH_COUNT, state.tables.text, "glyphs"));
    AU_TRY_DISCARD(grow<Primitive2D>(state.device, state.overlay_primitives, 1, 256, MAX_OVERLAY_PRIMITIVE_COUNT,
                                     state.tables.overlay_primitives, "overlay primitives"));
    return state;
  }

  auto Canvas2D::State::fill_tables() -> Result<void>
  {
    const DescriptorUpdate camera[] = {{.binding = 0, .buffer = buffers.camera}};
    const iaghi::DescriptorTable all[] = {
        tables.cull,    tables.grid,       tables.clusters, tables.overlay_primitives, tables.beziers, tables.cards,
        tables.markers, tables.primitives, tables.text,     tables.overlay_wire,
    };
    for (const iaghi::DescriptorTable table : all)
      AU_TRY_DISCARD(device.update_descriptor_table(table, camera));

    const DescriptorUpdate visible[] = {
        {.binding = 4, .buffer = buffers.visible_cards},   {.binding = 5, .buffer = buffers.visible_markers},
        {.binding = 6, .buffer = buffers.visible_beziers}, {.binding = 7, .buffer = buffers.visible_primitives},
        {.binding = 8, .buffer = buffers.draws},
    };
    AU_TRY_DISCARD(device.update_descriptor_table(tables.cull, visible));
    const DescriptorUpdate clusters[] = {{.binding = 1, .buffer = buffers.clusters}};
    AU_TRY_DISCARD(device.update_descriptor_table(tables.clusters, clusters));
    const DescriptorUpdate wire[] = {{.binding = 1, .buffer = buffers.overlay_wire}};
    return device.update_descriptor_table(tables.overlay_wire, wire);
  }

  // The letters, as distances to their edges.
  auto Canvas2D::State::add_atlas() -> Result<void>
  {
    const SdfAtlasInfo atlas = default_sdf_atlas();
    const auto image = AU_TRY(device.create_image({
        .width = atlas.width,
        .height = atlas.height,
        .format = iaghi::Format::R8Unorm,
        .name = "letters",
    }));
    AU_TRY_DISCARD(device.upload_image(image, atlas.pixels));
    const auto sampler = AU_TRY(device.create_sampler({.is_repeating = false, .name = "letters"}));
    const DescriptorUpdate updates[] = {{.binding = 2, .image = image}, {.binding = 3, .sampler = sampler}};
    return device.update_descriptor_table(tables.text, updates);
  }

  // -----------------------------------------------------------------------------
  // Sending the scene
  // -----------------------------------------------------------------------------

  auto Canvas2D::State::send_scene(const Canvas2DSceneData &scene) -> Result<void>
  {
    // If something fails, all is sent again the next time.
    generation = nullopt;
    AU_TRY_DISCARD(send_all(device, cards, scene.cards, 256, "cards"));
    AU_TRY_DISCARD(send_all(device, markers, scene.markers, 1024, "markers"));
    AU_TRY_DISCARD(send_all(device, beziers, scene.beziers, 512, "beziers"));
    AU_TRY_DISCARD(send_all(device, primitives, scene.primitives, scene.primitives.empty() ? 2 : 256, "primitives"));
    AU_TRY_DISCARD(show_lists());
    generation = scene.generation;
    return {};
  }

  auto Canvas2D::State::show_lists() -> Result<void>
  {
    // The last pictures may still use the tables.
    device.wait_idle();
    const DescriptorUpdate culled[] = {
        {.binding = 1, .buffer = cards.buffer},
        {.binding = 2, .buffer = beziers.buffer},
        {.binding = 3, .buffer = primitives.buffer},
    };
    AU_TRY_DISCARD(device.update_descriptor_table(tables.cull, culled));

    AU_TRY_DISCARD(show_list(device, tables.cards, cards.buffer, buffers.visible_cards));
    AU_TRY_DISCARD(show_list(device, tables.markers, markers.buffer, buffers.visible_markers));
    AU_TRY_DISCARD(show_list(device, tables.beziers, beziers.buffer, buffers.visible_beziers));
    return show_list(device, tables.primitives, primitives.buffer, buffers.visible_primitives);
  }

  auto Canvas2D::State::needs_all(const Canvas2DSceneData &scene) const -> bool
  {
    return !generation.has_value() || *generation != scene.generation || scene.cards.size() > cards.capacity ||
           scene.markers.size() > markers.capacity || scene.beziers.size() > beziers.capacity ||
           scene.primitives.size() > primitives.capacity;
  }

  // -----------------------------------------------------------------------------
  // Drawing
  // -----------------------------------------------------------------------------

  namespace
  {
    auto use_pipeline(iaghi::Frame &frame, iaghi::Pipeline pipeline, iaghi::DescriptorTable table) -> void
    {
      frame.bind_pipeline(pipeline);
      frame.bind_descriptor_table(0, table);
    }

    // `count` is how many things there are to look at.
    auto run_for(iaghi::Frame &frame, iaghi::Pipeline pipeline, iaghi::DescriptorTable table, u32 count) -> void
    {
      if (count == 0)
        return;
      use_pipeline(frame, pipeline, table);
      frame.dispatch((count + GROUP_SIZE - 1) / GROUP_SIZE);
    }

    // `offset` says which of the draws it is.
    auto draw_visible(iaghi::Frame &frame, iaghi::Pipeline pipeline, iaghi::DescriptorTable table, iaghi::Buffer draws,
                      u64 offset) -> void
    {
      use_pipeline(frame, pipeline, table);
      frame.draw_indirect(draws, offset, 1, DRAW_SIZE);
    }
  } // namespace

  auto Canvas2D::State::cull(iaghi::Frame &frame, const CameraData &camera) const -> void
  {
    using enum iaghi::ResourceState;
    const iaghi::BufferBarrier between[] = {{.buffer = buffers.draws, .before = GeneralWrite, .after = GeneralWrite}};

    use_pipeline(frame, pipelines.reset_draws, tables.cull);
    frame.dispatch(1);
    frame.barrier(between);
    run_for(frame, pipelines.cull_cards, tables.cull, camera.card_count);
    run_for(frame, pipelines.cull_beziers, tables.cull, camera.bezier_count);
    run_for(frame, pipelines.cull_primitives, tables.cull, camera.prim_count);
    frame.barrier(between);
    use_pipeline(frame, pipelines.clamp_draws, tables.cull);
    frame.dispatch(1);

    const iaghi::BufferBarrier after[] = {
        {.buffer = buffers.draws},
        {.buffer = buffers.visible_cards},
        {.buffer = buffers.visible_markers},
        {.buffer = buffers.visible_beziers},
        {.buffer = buffers.visible_primitives},
    };
    frame.barrier(after);
  }

  auto Canvas2D::State::draw_lists(iaghi::Frame &frame, const CameraData &camera, LodLevel lod, u32 cluster_count,
                                   u32 glyph_count) const -> void
  {
    if (lod == LodLevel::Clusters)
    {
      if (cluster_count > 0)
      {
        use_pipeline(frame, pipelines.clusters, tables.clusters);
        frame.draw(6, cluster_count);
      }
      return;
    }
    if (camera.bezier_count > 0)
      draw_visible(frame, pipelines.beziers, tables.beziers, buffers.draws, BEZIER_DRAW);
    if (camera.prim_count > 0)
      draw_visible(frame, pipelines.primitives, tables.primitives, buffers.draws, PRIMITIVE_DRAW);
    if (camera.card_count > 0)
      draw_visible(frame, pipelines.cards, tables.cards, buffers.draws, CARD_DRAW);
    if (lod != LodLevel::Full)
      return;
    if (camera.card_count > 0)
      draw_visible(frame, pipelines.markers, tables.markers, buffers.draws, MARKER_DRAW);
    if (glyph_count > 0)
    {
      use_pipeline(frame, pipelines.text, tables.text);
      frame.draw(6, glyph_count);
    }
  }

  namespace
  {
    auto camera_data_of(const Canvas2DSceneData &scene, const Canvas2DFrameParams &params, bool output_is_srgb)
        -> CameraData
    {
      const Camera2D &camera = params.camera;
      const Aabb2D seen = camera.visible_bounds(24.0f);
      return {
          .origin_x = static_cast<f32>(camera.origin_x),
          .origin_y = static_cast<f32>(camera.origin_y),
          .zoom = camera.zoom,
          .viewport_w = camera.viewport_w,
          .viewport_h = camera.viewport_h,
          .dpr = camera.dpr,
          .lod_level = static_cast<u32>(params.lod),
          .card_count = static_cast<u32>(scene.cards.size()),
          .bezier_count = static_cast<u32>(scene.beziers.size()),
          .selected_card = params.selected_card,
          .hovered_card = params.hovered_card,
          .max_vis_cards = Canvas2D::MAX_VISIBLE_CARD_COUNT,
          .max_vis_markers = Canvas2D::MAX_VISIBLE_MARKER_COUNT,
          .max_vis_beziers = Canvas2D::MAX_VISIBLE_BEZIER_COUNT,
          .frustum_min_x = seen.min_x,
          .frustum_min_y = seen.min_y,
          .frustum_max_x = seen.max_x,
          .frustum_max_y = seen.max_y,
          .time_sec = params.time_in_seconds,
          .sdf_px_range = default_sdf_atlas().px_range,
          .selected_bezier = params.selected_bezier,
          .hovered_marker = params.hovered_marker,
          .snap_marker = params.snap_marker,
          .dragging_card = params.dragged_card,
          .prim_count = static_cast<u32>(scene.primitives.size()),
          .max_vis_prims = Canvas2D::MAX_VISIBLE_PRIMITIVE_COUNT,
          .output_is_srgb = output_is_srgb ? 1u : 0u,
      };
    }

    auto wire_data_of(const Option<OverlayWire2D> &wire) -> OverlayWireData
    {
      if (!wire.has_value())
        return {};
      return {
          .x0 = wire->x0,
          .y0 = wire->y0,
          .x1 = wire->x1,
          .y1 = wire->y1,
          .rgba = wire->rgba,
          .is_snapped = wire->is_snapped ? 1u : 0u,
          .is_active = 1,
      };
    }

    // The background is a color for the screen, and an sRGB image takes linear ones.
    auto background_of(const Canvas2DFrameParams &params, bool output_is_srgb) -> iaghi::ColorAttachment
    {
      const auto channel = [&](f32 value) { return output_is_srgb ? srgb_to_linear(value) : value; };
      const auto &color = params.background;
      return {.clear_color = {channel(color[0]), channel(color[1]), channel(color[2]), color[3]}};
    }
  } // namespace

  auto Canvas2D::draw(const Canvas2DSceneData &scene, DirtyPatches2D &dirty, const Canvas2DFrameParams &params)
      -> Result<bool>
  {
    State &state = *m_state;
    remove_doubles(dirty.cards);
    remove_doubles(dirty.markers);
    remove_doubles(dirty.beziers);
    remove_doubles(dirty.primitives);
    if (state.needs_all(scene) || size_of_patches(dirty) > MAX_PATCH_SIZE)
    {
      AU_TRY_DISCARD(state.send_scene(scene));
      dirty.clear();
    }

    iaghi::Device &device = state.device;
    const bool has_text = params.lod == LodLevel::Full;
    const bool has_clusters = params.lod == LodLevel::Clusters;
    const auto clusters =
        params.clusters.first(has_clusters ? std::min<usize>(params.clusters.size(), MAX_CLUSTER_COUNT) : 0);
    const auto glyphs = params.glyphs.first(has_text ? std::min<usize>(params.glyphs.size(), MAX_GLYPH_COUNT) : 0);
    const auto overlays =
        params.overlay_primitives.first(std::min<usize>(params.overlay_primitives.size(), MAX_OVERLAY_PRIMITIVE_COUNT));
    AU_TRY_DISCARD(
        grow<GlyphQuad>(device, state.glyphs, glyphs.size(), 65536, MAX_GLYPH_COUNT, state.tables.text, "glyphs"));
    AU_TRY_DISCARD(grow<Primitive2D>(device, state.overlay_primitives, overlays.size(), 256,
                                     MAX_OVERLAY_PRIMITIVE_COUNT, state.tables.overlay_primitives,
                                     "overlay primitives"));

    auto begun = AU_TRY(device.begin_frame());
    if (!begun.has_value())
      return false;
    iaghi::Frame &frame = *begun;

    // Now the GPU is done with this frame's part of the buffers.
    state.copies.clear();
    u64 patch_offset = MAX_PATCH_SIZE * frame.index();
    AU_TRY_DISCARD(write_patches(device, state.buffers.patches, state.cards.buffer, scene.cards, dirty.cards,
                                 state.copies, patch_offset));
    AU_TRY_DISCARD(write_patches(device, state.buffers.patches, state.markers.buffer, scene.markers, dirty.markers,
                                 state.copies, patch_offset));
    AU_TRY_DISCARD(write_patches(device, state.buffers.patches, state.beziers.buffer, scene.beziers, dirty.beziers,
                                 state.copies, patch_offset));
    AU_TRY_DISCARD(write_patches(device, state.buffers.patches, state.primitives.buffer, scene.primitives,
                                 dirty.primitives, state.copies, patch_offset));

    const bool output_is_srgb = is_srgb(device.screen_format());
    const CameraData camera = camera_data_of(scene, params, output_is_srgb);
    AU_TRY_DISCARD(device.write_buffer(state.buffers.camera, iaghi::bytes_of(camera)));
    AU_TRY_DISCARD(device.write_buffer(state.buffers.overlay_wire, iaghi::bytes_of(wire_data_of(params.overlay_wire))));
    if (!clusters.empty())
      AU_TRY_DISCARD(device.write_buffer(state.buffers.clusters, iaghi::bytes_of(clusters)));
    if (!glyphs.empty())
      AU_TRY_DISCARD(device.write_buffer(state.glyphs.buffer, iaghi::bytes_of(glyphs)));
    if (!overlays.empty())
      AU_TRY_DISCARD(device.write_buffer(state.overlay_primitives.buffer, iaghi::bytes_of(overlays)));

    if (!state.copies.empty())
    {
      for (const PendingCopy &copy : state.copies)
        frame.copy_buffer(state.buffers.patches, copy.destination, copy.size, copy.source_offset,
                          copy.destination_offset);
      const iaghi::BufferBarrier after[] = {{.buffer = state.cards.buffer},
                                            {.buffer = state.markers.buffer},
                                            {.buffer = state.beziers.buffer},
                                            {.buffer = state.primitives.buffer}};
      frame.barrier(after);
    }
    if (!has_clusters && (camera.card_count > 0 || camera.bezier_count > 0 || camera.prim_count > 0))
      state.cull(frame, camera);

    const iaghi::ColorAttachment screen[] = {background_of(params, output_is_srgb)};
    frame.begin_render_pass({.colors = screen, .depth = iaghi::DepthAttachment{}});
    if (params.has_grid)
    {
      use_pipeline(frame, state.pipelines.grid, state.tables.grid);
      frame.draw(3);
    }
    state.draw_lists(frame, camera, params.lod, static_cast<u32>(clusters.size()), static_cast<u32>(glyphs.size()));
    if (!overlays.empty())
    {
      use_pipeline(frame, state.pipelines.overlay_primitives, state.tables.overlay_primitives);
      frame.draw(6, static_cast<u32>(overlays.size()));
    }
    if (params.overlay_wire.has_value())
    {
      // 32 pieces of two triangles.
      use_pipeline(frame, state.pipelines.overlay_wire, state.tables.overlay_wire);
      frame.draw(32 * 6);
    }
    frame.end_render_pass();
    if (auto ended = std::move(frame).end(); ended.is_err())
    {
      // The patches may not have arrived.
      state.generation = nullopt;
      return fail(std::move(ended.unwrap_err()));
    }
    dirty.clear();
    return true;
  }

  // -----------------------------------------------------------------------------
  // Canvas2D
  // -----------------------------------------------------------------------------

  namespace
  {
    auto device_options_of(const Canvas2DOptions AU_IN(a) & options) -> iaghi::DeviceOptions AU_IN(a)
    {
      return {
          .app_name = options.app_name,
          .has_validation = options.has_validation,
          .width = options.width,
          .height = options.height,
          .surface = options.surface,
      };
    }
  } // namespace

  Canvas2D::Canvas2D(State state) : m_state(make_box<State>(std::move(state)))
  {
  }

  Canvas2D::Canvas2D(Canvas2D &&) noexcept = default;
  auto Canvas2D::operator=(Canvas2D &&) noexcept -> Canvas2D & = default;
  Canvas2D::~Canvas2D() = default;

  auto Canvas2D::create(const Canvas2DOptions &options) -> Result<Canvas2D>
  {
    auto device = AU_TRY(iaghi::Device::create(device_options_of(options)));
    auto state = AU_TRY(State::create(std::move(device)));
    return Canvas2D(std::move(state));
  }

  auto Canvas2D::create_async(const Canvas2DOptions &options, Function<auto(Result<Canvas2D>)->void> on_done) -> void
  {
    iaghi::Device::create_async(device_options_of(options),
                                [on_done = std::move(on_done)](Result<iaghi::Device> device) mutable {
                                  if (device.is_err())
                                  {
                                    on_done(fail(std::move(device.unwrap_err())));
                                    return;
                                  }
                                  auto state = State::create(std::move(device.unwrap()));
                                  if (state.is_err())
                                  {
                                    on_done(fail(std::move(state.unwrap_err())));
                                    return;
                                  }
                                  on_done(Canvas2D(std::move(state.unwrap())));
                                });
  }

  auto Canvas2D::resize(u32 width, u32 height) -> Result<void>
  {
    return m_state->device.resize(width, height);
  }

  auto Canvas2D::screen_size() const -> iaghi::Size
  {
    return m_state->device.screen_size();
  }

  auto Canvas2D::screen_format() const -> iaghi::Format
  {
    return m_state->device.screen_format();
  }

  auto Canvas2D::read_screen_into(Span<u8> out) -> Result<void>
  {
    return m_state->device.read_screen_into(out);
  }
} // namespace iavis
