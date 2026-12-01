// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
#include "../hpp/canvas2d_shaders_wgsl.hpp"
#else
#include "../hpp/canvas2d_shaders_glsl.hpp"
#endif

module iavis.canvas2d;

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
import iaghi.utils;
#endif

namespace iavis
{
  using namespace au;

  namespace
  {
    // Mirrors CameraUniforms in canvas2d_shaders_wgsl.hpp & canvas2d_shaders_glsl.hpp (112 bytes, 16-byte aligned)
    struct alignas(16) CameraUniformsGpu
    {
      f32 origin_x;
      f32 origin_y;
      f32 zoom;
      f32 viewport_w;
      f32 viewport_h;
      f32 dpr;
      u32 lod_level;
      u32 card_count;
      u32 bezier_count;
      u32 selected_card;
      u32 hovered_card;
      u32 max_vis_cards;
      u32 max_vis_markers;
      u32 max_vis_beziers;
      f32 frustum_min_x;
      f32 frustum_min_y;
      f32 frustum_max_x;
      f32 frustum_max_y;
      f32 time_sec;
      f32 sdf_px_range;
      u32 selected_bezier;
      u32 hovered_marker;
      u32 snap_marker;
      u32 dragging_card;
      u32 prim_count;
      u32 max_vis_prims;
      u32 output_is_srgb;
      u32 pad1;
    };
    static_assert(sizeof(CameraUniformsGpu) == 112);

    // Mirrors OverlayWireUniforms in canvas2d_shaders_wgsl.hpp & canvas2d_shaders_glsl.hpp (32 bytes, 16-byte aligned)
    struct alignas(16) OverlayWireUniformsGpu
    {
      f32 x0;
      f32 y0;
      f32 x1;
      f32 y1;
      u32 rgba;
      u32 is_snapped;
      u32 is_active;
      u32 pad;
    };
    static_assert(sizeof(OverlayWireUniformsGpu) == 32);

    [[nodiscard]] auto compute_capacity_with_headroom(u32 count, u32 min_slots) noexcept -> u32
    {
      const u32 extra = std::min<u32>(std::max<u32>(min_slots, count / 8u), 8192u);
      return std::max<u32>(min_slots, count + extra);
    }

    // Sorts and de-duplicates the dirty index lists, then returns the staging bytes the patches need.
    auto dedup_and_measure_patches(DirtyPatches2D &dirty) -> u64
    {
      auto dedup = [](au::Vec<u32> &v) {
        if (v.size() > 1)
        {
          std::sort(v.begin(), v.end());
          auto last = std::unique(v.begin(), v.end());
          v.resize(static_cast<usize>(last - v.begin()));
        }
      };
      dedup(dirty.cards);
      dedup(dirty.markers);
      dedup(dirty.beziers);
      dedup(dirty.primitives);

      return static_cast<u64>(dirty.cards.size()) * sizeof(Card2D) +
             static_cast<u64>(dirty.markers.size()) * sizeof(Marker2D) +
             static_cast<u64>(dirty.beziers.size()) * sizeof(Bezier2D) +
             static_cast<u64>(dirty.primitives.size()) * sizeof(Primitive2D);
    }

    auto concat_sources(const char *a, const char *b, const char *c = nullptr) -> String
    {
      const usize la = std::strlen(a);
      const usize lb = std::strlen(b);
      const usize lc = c ? std::strlen(c) : 0u;
      String out;
      out.reserve(la + lb + lc + 8u);
      out.append(a);
      out.push_back('\n');
      out.append(b);
      if (c)
      {
        out.push_back('\n');
        out.append(c);
      }
      return out;
    }

    auto build_graphics_pipeline(ghi::Device device, ghi::Shader vs, ghi::Shader fs, ghi::BindingLayout layout,
                                 ghi::EBlendMode blend_mode, bool enable_depth_test) -> Result<ghi::Pipeline>
    {
      // Supply explicit color + D32Sfloat depth formats so all pipelines match the depth-attached render pass!
      const ghi::EFormat color_fmt = ghi::get_swapchain_format(device);
      const ghi::GraphicsPipelineDesc desc{
          .vertex_shader = vs,
          .fragment_shader = fs,
          .depth_target_format = ghi::EFormat::D32Sfloat,
          .color_target_formats = Span<const ghi::EFormat>(&color_fmt, 1),
          .enable_depth_test = enable_depth_test,
          .cull_mode = ghi::ECullMode::None,
          .blend_mode = blend_mode,
          .polygon_mode = ghi::EPolygonMode::Fill,
          .primitive_type = ghi::EPrimitiveType::TriangleList,
          .binding_layouts = Span<const ghi::BindingLayout>(&layout, 1),
          .vertex_bindings = {},
          .vertex_attributes = {},
          .push_constant_ranges = {},
      };

      auto pipe_res = ghi::create_graphics_pipeline(device, desc);
      ghi::destroy_shaders(device, ghi::span_from({vs, fs}));
      return pipe_res;
    }

#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
    auto create_graphics_stage_wgsl(ghi::Device device, const char *wgsl_body, const char *vs_entry,
                                    const char *fs_entry, ghi::BindingLayout layout, ghi::EBlendMode blend_mode,
                                    bool enable_depth_test) -> Result<ghi::Pipeline>
    {
      const String src = concat_sources(canvas2d_wgsl::COMMON_TYPES_WGSL, wgsl_body);
      const StringView sv(src.data(), src.size());

      AU_TRY_VAR(vs, ghi::create_shader_from_wgsl(device, sv, ghi::EShaderStage::Vertex, vs_entry));
      auto fs_res = ghi::create_shader_from_wgsl(device, sv, ghi::EShaderStage::Fragment, fs_entry);
      if (!fs_res)
      {
        ghi::destroy_shaders(device, ghi::span_from({vs}));
        return fail(fs_res.error());
      }
      return build_graphics_pipeline(device, vs, fs_res.unwrap(), layout, blend_mode, enable_depth_test);
    }
#else
    auto create_graphics_stage_glsl(ghi::Device device, const char *vs_body, const char *fs_body,
                                    ghi::BindingLayout layout, ghi::EBlendMode blend_mode, bool enable_depth_test)
        -> Result<ghi::Pipeline>
    {
      const String vs_src = concat_sources(canvas2d_glsl::COMMON_TYPES_GLSL, vs_body);
      const String fs_src = concat_sources(canvas2d_glsl::COMMON_TYPES_GLSL, fs_body);

      AU_TRY_VAR(vs, ghi::utils::create_shader_from_glsl(device, vs_src.c_str(), ghi::EShaderStage::Vertex));
      auto fs_res = ghi::utils::create_shader_from_glsl(device, fs_src.c_str(), ghi::EShaderStage::Fragment);
      if (!fs_res)
      {
        ghi::destroy_shaders(device, ghi::span_from({vs}));
        return fail(fs_res.error());
      }
      return build_graphics_pipeline(device, vs, fs_res.unwrap(), layout, blend_mode, enable_depth_test);
    }

    auto create_compute_stage_glsl(ghi::Device device, const char *cs_body, ghi::BindingLayout layout)
        -> Result<ghi::Pipeline>
    {
      const String src = concat_sources(canvas2d_glsl::COMMON_TYPES_GLSL, canvas2d_glsl::CULL_BINDINGS_GLSL, cs_body);
      AU_TRY_VAR(cs, ghi::utils::create_shader_from_glsl(device, src.c_str(), ghi::EShaderStage::Compute));
      const ghi::ComputePipelineDesc cpd{
          .compute_shader = cs,
          .binding_layouts = Span<const ghi::BindingLayout>(&layout, 1),
          .push_constant_ranges = {},
      };
      auto pipe_res = ghi::create_compute_pipeline(device, cpd);
      ghi::destroy_shaders(device, ghi::span_from({cs}));
      return pipe_res;
    }
#endif
  } // namespace

  auto Canvas2D::init_async(const Canvas2DInitInfo &info) -> void
  {
    m_fb_w = std::max(1u, info.framebuffer_width);
    m_fb_h = std::max(1u, info.framebuffer_height);
    m_status = 0;
    m_owns_device = true;
    m_last_error.destroy();

    const ghi::InitInfo init_info{
        .app_name = info.app_name ? info.app_name : "IAVisCanvas2D",
        .validation_enabled = static_cast<u8>(info.validation_enabled ? 1u : 0u),
        .surface_width = m_fb_w,
        .surface_height = m_fb_h,
        .surface_creation_callback = info.surface_callback,
        .surface_creation_callback_user_data = info.surface_user_data,
    };

    ghi::create_device_async(init_info, [this](Result<ghi::Device> dev_res) {
      if (!dev_res)
      {
        m_status = -1;
        m_last_error = dev_res.error().describe();
        return;
      }

      const ghi::Device dev = dev_res.unwrap();
#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
      if (auto ures = ghi::utils::initialize(dev); !ures)
      {
        m_status = -1;
        m_last_error = ures.error().describe();
        ghi::destroy_device(dev);
        return;
      }
      m_owns_ghi_utils = true;
#endif

      auto setup_res = setup_resources(dev);
      if (!setup_res)
      {
        m_status = -1;
        m_last_error = setup_res.error().describe();
        return;
      }

      m_status = 1;
    });
  }

  auto Canvas2D::init_sync(const Canvas2DInitInfo &info) -> Result<void>
  {
    m_fb_w = std::max(1u, info.framebuffer_width);
    m_fb_h = std::max(1u, info.framebuffer_height);
    m_status = 0;
    m_owns_device = true;
    m_last_error.destroy();

    const ghi::InitInfo init_info{
        .app_name = info.app_name ? info.app_name : "IAVisCanvas2D",
        .validation_enabled = static_cast<u8>(info.validation_enabled ? 1u : 0u),
        .surface_width = m_fb_w,
        .surface_height = m_fb_h,
        .surface_creation_callback = info.surface_callback,
        .surface_creation_callback_user_data = info.surface_user_data,
    };

    auto dev_res = ghi::create_device(init_info);
    if (!dev_res)
    {
      m_status = -1;
      m_last_error = dev_res.error().describe();
      return fail(dev_res.error());
    }
    const ghi::Device dev = dev_res.unwrap();

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
    if (auto ures = ghi::utils::initialize(dev); !ures)
    {
      m_status = -1;
      m_last_error = ures.error().describe();
      ghi::destroy_device(dev);
      return fail(ures.error());
    }
    m_owns_ghi_utils = true;
#endif

    auto setup_res = setup_resources(dev);
    if (!setup_res)
    {
      m_status = -1;
      m_last_error = setup_res.error().describe();
      return setup_res;
    }

    m_status = 1;
    return {};
  }

  auto Canvas2D::init_with_device(ghi::Device device, u32 fb_w, u32 fb_h) -> Result<void>
  {
    m_fb_w = std::max(1u, fb_w);
    m_fb_h = std::max(1u, fb_h);
    m_owns_device = false;
    m_owns_ghi_utils = false;
    m_last_error.destroy();

    auto setup_res = setup_resources(device);
    if (!setup_res)
    {
      m_status = -1;
      m_last_error = setup_res.error().describe();
      return setup_res;
    }

    m_status = 1;
    return {};
  }

  auto Canvas2D::setup_resources(ghi::Device device) -> Result<void>
  {
    m_device = device;
    m_glyph_capacity = INITIAL_GLYPH_CAPACITY;
    m_overlay_prim_capacity = INITIAL_OVERLAY_PRIM_CAPACITY;
    m_cards_cap = 0;
    m_markers_cap = 0;
    m_beziers_cap = 0;
    m_prims_cap = 0;

    const u64 frame_count = std::max(1u, ghi::get_swapchain_image_count(device));

    // 1. Create uniform, overlay, staging, indirect, visibility, and dummy scene buffers
    const ghi::BufferDesc buffer_descs[] = {
        {
            .size_bytes = sizeof(CameraUniformsGpu),
            .usage = ghi::EBufferUsage::FrameBoundUniform,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_camera",
        },
        {
            .size_bytes = sizeof(OverlayWireUniformsGpu),
            .usage = ghi::EBufferUsage::FrameBoundUniform,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_overlay_wire",
        },
        {
            // One PATCH_STAGING_BYTES slice per frame in flight, so the CPU never overwrites a slice
            // that a submitted frame is still copying from.
            .size_bytes = PATCH_STAGING_BYTES * frame_count,
            .usage = ghi::EBufferUsage::TransferSrc,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_patch_staging",
        },
        {
            .size_bytes = 16u * sizeof(u32),
            .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::Indirect,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_indirect",
        },
        {
            .size_bytes = static_cast<u64>(MAX_GPU_VIS_CARDS) * sizeof(u32),
            .usage = ghi::EBufferUsage::StaticStorage,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_vis_cards",
        },
        {
            .size_bytes = static_cast<u64>(MAX_GPU_VIS_MARKERS) * sizeof(u32),
            .usage = ghi::EBufferUsage::StaticStorage,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_vis_markers",
        },
        {
            .size_bytes = static_cast<u64>(MAX_GPU_VIS_BEZIERS) * sizeof(u32),
            .usage = ghi::EBufferUsage::StaticStorage,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_vis_beziers",
        },
        {
            .size_bytes = static_cast<u64>(MAX_GPU_VIS_PRIMS) * sizeof(u32),
            .usage = ghi::EBufferUsage::StaticStorage,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_vis_prims",
        },
        {
            .size_bytes = static_cast<u64>(MAX_CLUSTERS) * sizeof(Cluster2D),
            .usage = ghi::EBufferUsage::FrameBoundStorage,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_clusters",
        },
        {
            .size_bytes = static_cast<u64>(m_glyph_capacity) * sizeof(GlyphQuad),
            .usage = ghi::EBufferUsage::FrameBoundStorage,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_glyphs",
        },
        {
            .size_bytes = static_cast<u64>(m_overlay_prim_capacity) * sizeof(Primitive2D),
            .usage = ghi::EBufferUsage::FrameBoundStorage,
            .cpu_visible = true,
            .debug_name = "iavis_c2d_overlay_prims",
        },
        {
            .size_bytes = 64u,
            .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::TransferDst,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_cards_dummy",
        },
        {
            .size_bytes = 64u,
            .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::TransferDst,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_markers_dummy",
        },
        {
            .size_bytes = 64u,
            .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::TransferDst,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_beziers_dummy",
        },
        {
            .size_bytes = 64u,
            .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::TransferDst,
            .cpu_visible = false,
            .debug_name = "iavis_c2d_prims_dummy",
        },
    };

    ghi::Buffer *const out_bufs[] = {
        &m_camera_buf,      &m_overlay_wire_buf,  &m_patch_staging_buf, &m_indirect_buf,    &m_vis_cards_buf,
        &m_vis_markers_buf, &m_vis_beziers_buf,   &m_vis_prims_buf,     &m_clusters_buf,    &m_glyphs_buf,
        &m_overlay_prims_buf, &m_cards_buf,       &m_markers_buf,       &m_beziers_buf,     &m_prims_buf,
    };
    AU_TRY_DISCARD(
        ghi::create_buffers(device, Span<const ghi::BufferDesc>(buffer_descs), Span<ghi::Buffer *const>(out_bufs)));

    // 2. Upload SDF Font Atlas (R8Unorm 512x192) & create linear clamp sampler
    {
      const SdfAtlasInfo atlas = get_default_sdf_atlas();
      const ghi::ImageDesc img_desc{
          .width = atlas.width,
          .height = atlas.height,
          .depth = 1u,
          .mip_levels = 1u,
          .format = ghi::EFormat::R8Unorm,
          .array_layers = 1u,
          .type = ghi::ETextureType::_2D,
          .usage = ghi::EImageUsage::Sampled | ghi::EImageUsage::TransferDst,
          .debug_name = "iavis_c2d_sdf_atlas",
      };
      AU_TRY_DISCARD(ghi::create_images(device, ghi::span_from({img_desc}), ghi::span_from({&m_atlas_image})));
      AU_TRY_DISCARD(
          ghi::upload_image_data(device, ghi::span_from({m_atlas_image}), ghi::span_from({atlas.pixels}), false));

      const ghi::SamplerDesc samp_desc{
          .linear_filter = true,
          .repeat_uv = false,
          .debug_name = "iavis_c2d_sdf_sampler",
      };
      AU_TRY_DISCARD(ghi::create_samplers(device, ghi::span_from({samp_desc}), ghi::span_from({&m_atlas_sampler})));
    }

    // 3. Create Binding Layouts
    const ghi::BindingLayoutEntry cull_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::UniformBuffer},
        {.binding = 1, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
        {.binding = 2, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
        {.binding = 3, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
        {.binding = 4, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = false},
        {.binding = 5, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = false},
        {.binding = 6, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = false},
        {.binding = 7, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = false},
        {.binding = 8, .count = 1, .visibility = ghi::EShaderStage::Compute, .type = ghi::EDescriptorType::StorageBuffer, .read_only = false},
    };

    const ghi::BindingLayoutEntry grid_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
    };

    const ghi::BindingLayoutEntry single_storage_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
        {.binding = 1, .count = 1, .visibility = ghi::EShaderStage::Vertex, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
    };

    const ghi::BindingLayoutEntry indexed_storage_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
        {.binding = 1, .count = 1, .visibility = ghi::EShaderStage::Vertex, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
        {.binding = 2, .count = 1, .visibility = ghi::EShaderStage::Vertex, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
    };

    const ghi::BindingLayoutEntry text_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
        {.binding = 1, .count = 1, .visibility = ghi::EShaderStage::Vertex, .type = ghi::EDescriptorType::StorageBuffer, .read_only = true},
        {.binding = 2, .count = 1, .visibility = ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::SampledImage},
        {.binding = 3, .count = 1, .visibility = ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::Sampler},
    };

    const ghi::BindingLayoutEntry overlay_wire_entries[] = {
        {.binding = 0, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
        {.binding = 1, .count = 1, .visibility = ghi::EShaderStage::Vertex | ghi::EShaderStage::Fragment, .type = ghi::EDescriptorType::UniformBuffer},
    };

    const Span<const ghi::BindingLayoutEntry> layout_sets[] = {
        Span<const ghi::BindingLayoutEntry>(cull_entries),
        Span<const ghi::BindingLayoutEntry>(grid_entries),
        Span<const ghi::BindingLayoutEntry>(single_storage_entries),
        Span<const ghi::BindingLayoutEntry>(indexed_storage_entries),
        Span<const ghi::BindingLayoutEntry>(text_entries),
        Span<const ghi::BindingLayoutEntry>(overlay_wire_entries),
    };
    ghi::BindingLayout *const out_layouts[] = {
        &m_cull_layout,           &m_grid_layout, &m_single_storage_layout,
        &m_indexed_storage_layout, &m_text_layout, &m_overlay_wire_layout,
    };
    AU_TRY_DISCARD(ghi::create_binding_layouts(device, Span<const Span<const ghi::BindingLayoutEntry>>(layout_sets),
                                               Span<ghi::BindingLayout *const>(out_layouts)));

    // 4. Create Descriptor Tables (frame-bound to match m_camera_buf)
    AU_TRY_DISCARD(ghi::create_descriptor_tables(device, true, m_cull_layout, ghi::span_from({&m_cull_table})));
    AU_TRY_DISCARD(ghi::create_descriptor_tables(device, true, m_grid_layout, ghi::span_from({&m_grid_table})));
    AU_TRY_DISCARD(ghi::create_descriptor_tables(device, true, m_single_storage_layout,
                                                 ghi::span_from({&m_cluster_table, &m_overlay_prim_table})));
    AU_TRY_DISCARD(ghi::create_descriptor_tables(
        device, true, m_indexed_storage_layout,
        ghi::span_from({&m_bezier_table, &m_card_table, &m_marker_table, &m_prim_table})));
    AU_TRY_DISCARD(ghi::create_descriptor_tables(device, true, m_text_layout, ghi::span_from({&m_text_table})));
    AU_TRY_DISCARD(
        ghi::create_descriptor_tables(device, true, m_overlay_wire_layout, ghi::span_from({&m_overlay_wire_table})));

    // Static table bindings
    const ghi::DescriptorUpdate static_updates[] = {
        {.table = m_grid_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},

        {.table = m_cluster_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_cluster_table, .binding = 1, .array_element = 0, .buffer = m_clusters_buf},

        {.table = m_overlay_prim_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_overlay_prim_table, .binding = 1, .array_element = 0, .buffer = m_overlay_prims_buf},

        {.table = m_text_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_text_table, .binding = 1, .array_element = 0, .buffer = m_glyphs_buf},
        {.table = m_text_table, .binding = 2, .array_element = 0, .image = m_atlas_image},
        {.table = m_text_table, .binding = 3, .array_element = 0, .sampler = m_atlas_sampler},

        {.table = m_overlay_wire_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_overlay_wire_table, .binding = 1, .array_element = 0, .buffer = m_overlay_wire_buf},
    };
    ghi::update_descriptor_tables(device, Span<const ghi::DescriptorUpdate>(static_updates));
    update_scene_descriptor_tables();

    // 5. Create Compute & Graphics Pipelines (WGSL on WebGPU, GLSL 450 on Vulkan)
#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
    {
      const String cull_src = concat_sources(canvas2d_wgsl::COMMON_TYPES_WGSL, canvas2d_wgsl::CULL_COMPUTE_WGSL);
      const StringView sv(cull_src.data(), cull_src.size());

      auto make_compute = [&](const char *entry) -> Result<ghi::Pipeline> {
        AU_TRY_VAR(cs, ghi::create_shader_from_wgsl(device, sv, ghi::EShaderStage::Compute, entry));
        const ghi::ComputePipelineDesc cpd{
            .compute_shader = cs,
            .binding_layouts = Span<const ghi::BindingLayout>(&m_cull_layout, 1),
            .push_constant_ranges = {},
        };
        auto pipe_res = ghi::create_compute_pipeline(device, cpd);
        ghi::destroy_shaders(device, ghi::span_from({cs}));
        return pipe_res;
      };

      AU_TRY(m_reset_indirect_pipe, make_compute("reset_indirect"));
      AU_TRY(m_cull_cards_pipe, make_compute("cull_cards"));
      AU_TRY(m_cull_beziers_pipe, make_compute("cull_beziers"));
      AU_TRY(m_cull_prims_pipe, make_compute("cull_prims"));
      AU_TRY(m_clamp_indirect_pipe, make_compute("clamp_indirect"));
    }

    AU_TRY(m_grid_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::GRID_WGSL, "vs_grid", "fs_grid",
                                                   m_grid_layout, ghi::EBlendMode::Opaque, false));
    AU_TRY(m_cluster_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::CLUSTER_WGSL, "vs_cluster", "fs_cluster",
                                                      m_single_storage_layout, ghi::EBlendMode::Alpha, false));
    AU_TRY(m_bezier_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::BEZIER_WGSL, "vs_bezier", "fs_bezier",
                                                     m_indexed_storage_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_prim_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::PRIMITIVE_WGSL, "vs_primitive",
                                                   "fs_primitive", m_indexed_storage_layout, ghi::EBlendMode::Alpha,
                                                   true));
    AU_TRY(m_card_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::CARD_WGSL, "vs_card", "fs_card",
                                                   m_indexed_storage_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_marker_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::MARKER_WGSL, "vs_marker", "fs_marker",
                                                     m_indexed_storage_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_text_pipe, create_graphics_stage_wgsl(device, canvas2d_wgsl::TEXT_WGSL, "vs_text", "fs_text",
                                                   m_text_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_overlay_wire_pipe,
           create_graphics_stage_wgsl(device, canvas2d_wgsl::OVERLAY_WIRE_WGSL, "vs_overlay_wire", "fs_overlay_wire",
                                      m_overlay_wire_layout, ghi::EBlendMode::Alpha, false));
    AU_TRY(m_overlay_prim_pipe,
           create_graphics_stage_wgsl(device, canvas2d_wgsl::OVERLAY_PRIMITIVE_WGSL, "vs_overlay_primitive",
                                      "fs_overlay_primitive", m_single_storage_layout, ghi::EBlendMode::Alpha, false));
#else
    AU_TRY(m_reset_indirect_pipe, create_compute_stage_glsl(device, canvas2d_glsl::CS_RESET_INDIRECT_GLSL, m_cull_layout));
    AU_TRY(m_cull_cards_pipe, create_compute_stage_glsl(device, canvas2d_glsl::CS_CULL_CARDS_GLSL, m_cull_layout));
    AU_TRY(m_cull_beziers_pipe, create_compute_stage_glsl(device, canvas2d_glsl::CS_CULL_BEZIERS_GLSL, m_cull_layout));
    AU_TRY(m_cull_prims_pipe, create_compute_stage_glsl(device, canvas2d_glsl::CS_CULL_PRIMS_GLSL, m_cull_layout));
    AU_TRY(m_clamp_indirect_pipe, create_compute_stage_glsl(device, canvas2d_glsl::CS_CLAMP_INDIRECT_GLSL, m_cull_layout));

    AU_TRY(m_grid_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_GRID_GLSL, canvas2d_glsl::FS_GRID_GLSL,
                                                   m_grid_layout, ghi::EBlendMode::Opaque, false));
    AU_TRY(m_cluster_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_CLUSTER_GLSL,
                                                      canvas2d_glsl::FS_CLUSTER_GLSL, m_single_storage_layout,
                                                      ghi::EBlendMode::Alpha, false));
    AU_TRY(m_bezier_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_BEZIER_GLSL,
                                                     canvas2d_glsl::FS_BEZIER_GLSL, m_indexed_storage_layout,
                                                     ghi::EBlendMode::Alpha, true));
    AU_TRY(m_prim_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_PRIMITIVE_GLSL,
                                                   canvas2d_glsl::FS_PRIMITIVE_GLSL, m_indexed_storage_layout,
                                                   ghi::EBlendMode::Alpha, true));
    AU_TRY(m_card_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_CARD_GLSL, canvas2d_glsl::FS_CARD_GLSL,
                                                   m_indexed_storage_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_marker_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_MARKER_GLSL,
                                                     canvas2d_glsl::FS_MARKER_GLSL, m_indexed_storage_layout,
                                                     ghi::EBlendMode::Alpha, true));
    AU_TRY(m_text_pipe, create_graphics_stage_glsl(device, canvas2d_glsl::VS_TEXT_GLSL, canvas2d_glsl::FS_TEXT_GLSL,
                                                   m_text_layout, ghi::EBlendMode::Alpha, true));
    AU_TRY(m_overlay_wire_pipe,
           create_graphics_stage_glsl(device, canvas2d_glsl::VS_OVERLAY_WIRE_GLSL, canvas2d_glsl::FS_OVERLAY_WIRE_GLSL,
                                      m_overlay_wire_layout, ghi::EBlendMode::Alpha, false));
    AU_TRY(m_overlay_prim_pipe,
           create_graphics_stage_glsl(device, canvas2d_glsl::VS_OVERLAY_PRIMITIVE_GLSL,
                                      canvas2d_glsl::FS_PRIMITIVE_GLSL, m_single_storage_layout,
                                      ghi::EBlendMode::Alpha, false));
#endif

    return {};
  }

  auto Canvas2D::update_scene_descriptor_tables() -> void
  {
    if (!m_device)
      return;

    const ghi::DescriptorUpdate updates[] = {
        // Compute cull table
        {.table = m_cull_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_cull_table, .binding = 1, .array_element = 0, .buffer = m_cards_buf},
        {.table = m_cull_table, .binding = 2, .array_element = 0, .buffer = m_beziers_buf},
        {.table = m_cull_table, .binding = 3, .array_element = 0, .buffer = m_prims_buf},
        {.table = m_cull_table, .binding = 4, .array_element = 0, .buffer = m_vis_cards_buf},
        {.table = m_cull_table, .binding = 5, .array_element = 0, .buffer = m_vis_markers_buf},
        {.table = m_cull_table, .binding = 6, .array_element = 0, .buffer = m_vis_beziers_buf},
        {.table = m_cull_table, .binding = 7, .array_element = 0, .buffer = m_vis_prims_buf},
        {.table = m_cull_table, .binding = 8, .array_element = 0, .buffer = m_indirect_buf},

        // Bezier draw table
        {.table = m_bezier_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_bezier_table, .binding = 1, .array_element = 0, .buffer = m_beziers_buf},
        {.table = m_bezier_table, .binding = 2, .array_element = 0, .buffer = m_vis_beziers_buf},

        // Card draw table
        {.table = m_card_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_card_table, .binding = 1, .array_element = 0, .buffer = m_cards_buf},
        {.table = m_card_table, .binding = 2, .array_element = 0, .buffer = m_vis_cards_buf},

        // Marker draw table
        {.table = m_marker_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_marker_table, .binding = 1, .array_element = 0, .buffer = m_markers_buf},
        {.table = m_marker_table, .binding = 2, .array_element = 0, .buffer = m_vis_markers_buf},

        // Retained primitive draw table
        {.table = m_prim_table, .binding = 0, .array_element = 0, .buffer = m_camera_buf},
        {.table = m_prim_table, .binding = 1, .array_element = 0, .buffer = m_prims_buf},
        {.table = m_prim_table, .binding = 2, .array_element = 0, .buffer = m_vis_prims_buf},
    };
    ghi::update_descriptor_tables(m_device, Span<const ghi::DescriptorUpdate>(updates));
  }

  auto Canvas2D::upload_static_storage_buffer(ghi::Buffer &target, const void *data, usize used_bytes,
                                              usize alloc_bytes, const char *debug_name) -> Result<void>
  {
    if (target)
    {
      // Submitted frames may still read the old buffer and its descriptor sets.
      ghi::wait_idle(m_device);
      ghi::destroy_buffers(m_device, ghi::span_from({target}));
      target = nullptr;
    }

    const u64 final_alloc = std::max<u64>(64u, (static_cast<u64>(alloc_bytes) + 15u) & ~15ULL);
    const ghi::BufferDesc dst_desc{
        .size_bytes = final_alloc,
        .usage = ghi::EBufferUsage::StaticStorage | ghi::EBufferUsage::TransferDst,
        .cpu_visible = false,
        .debug_name = debug_name,
    };
    AU_TRY_DISCARD(ghi::create_buffers(m_device, ghi::span_from({dst_desc}), ghi::span_from({&target})));

    if (!data || used_bytes == 0)
      return {};

    const u64 copy_bytes = (static_cast<u64>(used_bytes) + 15u) & ~15ULL;
    ghi::Buffer staging{nullptr};
    const ghi::BufferDesc stg_desc{
        .size_bytes = copy_bytes,
        .usage = ghi::EBufferUsage::TransferSrc,
        .cpu_visible = true,
        .debug_name = "iavis_c2d_staging",
    };
    AU_TRY_DISCARD(ghi::create_buffers(m_device, ghi::span_from({stg_desc}), ghi::span_from({&staging})));

    if (void *mapped = ghi::map_buffer(m_device, staging))
    {
      // SAFETY: staging was allocated with copy_bytes >= used_bytes.
      std::memcpy(mapped, data, used_bytes);
      ghi::unmap_buffer(m_device, staging);
    }

    auto copy_res = ghi::execute_single_time_commands(
        m_device, [&](ghi::CommandBuffer cmd) { ghi::cmd_copy_buffer(cmd, staging, target, copy_bytes, 0, 0); });
    ghi::destroy_buffers(m_device, ghi::span_from({staging}));
    return copy_res;
  }

  auto Canvas2D::ensure_glyph_buffer_capacity(u32 required_glyphs) -> Result<void>
  {
    if (required_glyphs <= m_glyph_capacity)
      return {};

    u32 new_cap = std::max(m_glyph_capacity, INITIAL_GLYPH_CAPACITY);
    while (new_cap < required_glyphs && new_cap < MAX_VISIBLE_GLYPHS)
      new_cap = std::min(new_cap * 2u, MAX_VISIBLE_GLYPHS);

    if (m_glyphs_buf)
    {
      // Submitted frames may still read the old buffer and its descriptor sets.
      ghi::wait_idle(m_device);
      ghi::destroy_buffers(m_device, ghi::span_from({m_glyphs_buf}));
      m_glyphs_buf = nullptr;
    }

    const ghi::BufferDesc desc{
        .size_bytes = static_cast<u64>(new_cap) * sizeof(GlyphQuad),
        .usage = ghi::EBufferUsage::FrameBoundStorage,
        .cpu_visible = true,
        .debug_name = "iavis_c2d_glyphs",
    };
    AU_TRY_DISCARD(ghi::create_buffers(m_device, ghi::span_from({desc}), ghi::span_from({&m_glyphs_buf})));
    m_glyph_capacity = new_cap;

    const ghi::DescriptorUpdate upd{
        .table = m_text_table,
        .binding = 1,
        .array_element = 0,
        .buffer = m_glyphs_buf,
    };
    ghi::update_descriptor_tables(m_device, ghi::span_from({upd}));
    return {};
  }

  auto Canvas2D::ensure_overlay_prim_capacity(u32 required_prims) -> Result<void>
  {
    if (required_prims <= m_overlay_prim_capacity)
      return {};

    u32 new_cap = std::max(m_overlay_prim_capacity, INITIAL_OVERLAY_PRIM_CAPACITY);
    while (new_cap < required_prims && new_cap < MAX_OVERLAY_PRIMS)
      new_cap = std::min(new_cap * 2u, MAX_OVERLAY_PRIMS);

    if (m_overlay_prims_buf)
    {
      // Submitted frames may still read the old buffer and its descriptor sets.
      ghi::wait_idle(m_device);
      ghi::destroy_buffers(m_device, ghi::span_from({m_overlay_prims_buf}));
      m_overlay_prims_buf = nullptr;
    }

    const ghi::BufferDesc desc{
        .size_bytes = static_cast<u64>(new_cap) * sizeof(Primitive2D),
        .usage = ghi::EBufferUsage::FrameBoundStorage,
        .cpu_visible = true,
        .debug_name = "iavis_c2d_overlay_prims",
    };
    AU_TRY_DISCARD(ghi::create_buffers(m_device, ghi::span_from({desc}), ghi::span_from({&m_overlay_prims_buf})));
    m_overlay_prim_capacity = new_cap;

    const ghi::DescriptorUpdate upd{
        .table = m_overlay_prim_table,
        .binding = 1,
        .array_element = 0,
        .buffer = m_overlay_prims_buf,
    };
    ghi::update_descriptor_tables(m_device, ghi::span_from({upd}));
    return {};
  }

  auto Canvas2D::sync_scene(const Canvas2DSceneData &scene) -> Result<void>
  {
    if (!m_device || m_status != 1)
      return {};

    const u32 c_cap = compute_capacity_with_headroom(static_cast<u32>(scene.cards.size()), 256u);
    const u32 m_cap = compute_capacity_with_headroom(static_cast<u32>(scene.markers.size()), 1024u);
    const u32 b_cap = compute_capacity_with_headroom(static_cast<u32>(scene.beziers.size()), 512u);
    const u32 p_cap = scene.primitives.empty() ? 2u : compute_capacity_with_headroom(static_cast<u32>(scene.primitives.size()), 256u);

    AU_TRY_DISCARD(upload_static_storage_buffer(m_cards_buf, scene.cards.data(), scene.cards.size() * sizeof(Card2D),
                                                static_cast<usize>(c_cap) * sizeof(Card2D), "iavis_c2d_cards"));
    AU_TRY_DISCARD(upload_static_storage_buffer(m_markers_buf, scene.markers.data(),
                                                scene.markers.size() * sizeof(Marker2D),
                                                static_cast<usize>(m_cap) * sizeof(Marker2D), "iavis_c2d_markers"));
    AU_TRY_DISCARD(upload_static_storage_buffer(m_beziers_buf, scene.beziers.data(),
                                                scene.beziers.size() * sizeof(Bezier2D),
                                                static_cast<usize>(b_cap) * sizeof(Bezier2D), "iavis_c2d_beziers"));
    AU_TRY_DISCARD(upload_static_storage_buffer(m_prims_buf, scene.primitives.data(),
                                                scene.primitives.size() * sizeof(Primitive2D),
                                                static_cast<usize>(p_cap) * sizeof(Primitive2D), "iavis_c2d_prims"));

    m_cards_cap = c_cap;
    m_markers_cap = m_cap;
    m_beziers_cap = b_cap;
    m_prims_cap = p_cap;

    update_scene_descriptor_tables();
    m_uploaded_generation = scene.generation;
    return {};
  }

  auto Canvas2D::prepare_dirty_patches(const Canvas2DSceneData &scene, DirtyPatches2D &dirty,
                                       u64 staging_slot_offset, au::Vec<PendingCopy> &out_copies) -> bool
  {
    out_copies.clear();
    if (!dirty.has_any())
      return true;

    const u64 needed_bytes = dedup_and_measure_patches(dirty);
    if (needed_bytes == 0)
    {
      dirty.clear();
      return true;
    }
    if (needed_bytes > PATCH_STAGING_BYTES)
      return false;

    auto *mapped = static_cast<u8 *>(ghi::map_buffer(m_device, m_patch_staging_buf));
    if (!mapped)
      return false;

    // Write only this frame's slice; earlier frames may still be copying from theirs.
    u8 *const base = mapped + staging_slot_offset;
    u64 cursor = 0;

    for (usize i = 0; i < dirty.cards.size(); ++i)
    {
      const u32 idx = dirty.cards[i];
      if (idx >= scene.cards.size() || idx >= m_cards_cap)
        continue;
      std::memcpy(base + cursor, &scene.cards[idx], sizeof(Card2D));
      out_copies.push_back(PendingCopy{
          .dst = m_cards_buf,
          .src_offset = staging_slot_offset + cursor,
          .dst_offset = static_cast<u64>(idx) * sizeof(Card2D),
          .size = sizeof(Card2D),
      });
      cursor += sizeof(Card2D);
    }

    for (usize i = 0; i < dirty.markers.size(); ++i)
    {
      const u32 idx = dirty.markers[i];
      if (idx >= scene.markers.size() || idx >= m_markers_cap)
        continue;
      std::memcpy(base + cursor, &scene.markers[idx], sizeof(Marker2D));
      out_copies.push_back(PendingCopy{
          .dst = m_markers_buf,
          .src_offset = staging_slot_offset + cursor,
          .dst_offset = static_cast<u64>(idx) * sizeof(Marker2D),
          .size = sizeof(Marker2D),
      });
      cursor += sizeof(Marker2D);
    }

    for (usize i = 0; i < dirty.beziers.size(); ++i)
    {
      const u32 idx = dirty.beziers[i];
      if (idx >= scene.beziers.size() || idx >= m_beziers_cap)
        continue;
      std::memcpy(base + cursor, &scene.beziers[idx], sizeof(Bezier2D));
      out_copies.push_back(PendingCopy{
          .dst = m_beziers_buf,
          .src_offset = staging_slot_offset + cursor,
          .dst_offset = static_cast<u64>(idx) * sizeof(Bezier2D),
          .size = sizeof(Bezier2D),
      });
      cursor += sizeof(Bezier2D);
    }

    for (usize i = 0; i < dirty.primitives.size(); ++i)
    {
      const u32 idx = dirty.primitives[i];
      if (idx >= scene.primitives.size() || idx >= m_prims_cap)
        continue;
      std::memcpy(base + cursor, &scene.primitives[idx], sizeof(Primitive2D));
      out_copies.push_back(PendingCopy{
          .dst = m_prims_buf,
          .src_offset = staging_slot_offset + cursor,
          .dst_offset = static_cast<u64>(idx) * sizeof(Primitive2D),
          .size = sizeof(Primitive2D),
      });
      cursor += sizeof(Primitive2D);
    }

    ghi::unmap_buffer(m_device, m_patch_staging_buf);
    dirty.clear();
    return true;
  }

  auto Canvas2D::resize(u32 fb_w, u32 fb_h) -> void
  {
    m_fb_w = std::max(1u, fb_w);
    m_fb_h = std::max(1u, fb_h);
    if (m_device && m_status == 1)
    {
      if (auto res = ghi::resize_swapchain(m_device, m_fb_w, m_fb_h); !res)
        m_last_error = res.error().describe();
    }
  }

  auto Canvas2D::render_frame(const Canvas2DSceneData &scene, DirtyPatches2D &dirty, const Canvas2DFrameParams &params)
      -> i32
  {
    if (!m_device || m_status != 1)
      return 0;

    m_pending_copies.clear();

    // Everything that can destroy or recreate GPU buffers (full scene sync, capacity growth) runs
    // before begin_frame. Those paths wait for the GPU to go idle first.
    const bool needs_full_sync = (m_uploaded_generation != scene.generation) || (scene.cards.size() > m_cards_cap) ||
                                 (scene.markers.size() > m_markers_cap) || (scene.beziers.size() > m_beziers_cap) ||
                                 (scene.primitives.size() > m_prims_cap);

    bool apply_patches = false;
    if (needs_full_sync)
    {
      if (auto res = sync_scene(scene); !res)
      {
        m_last_error = res.error().describe();
        return 0;
      }
      dirty.clear();
    }
    else if (dirty.has_any())
    {
      if (dedup_and_measure_patches(dirty) > PATCH_STAGING_BYTES)
      {
        if (auto res = sync_scene(scene); !res)
        {
          m_last_error = res.error().describe();
          return 0;
        }
        dirty.clear();
      }
      else
      {
        apply_patches = true;
      }
    }

    const LodLevel lod = params.lod;
    const u32 cluster_cnt = static_cast<u32>(std::min<usize>(params.clusters.size(), MAX_CLUSTERS));
    const u32 glyph_cnt = static_cast<u32>(std::min<usize>(params.glyphs.size(), MAX_VISIBLE_GLYPHS));
    const u32 overlay_prim_cnt = static_cast<u32>(std::min<usize>(params.overlay_primitives.size(), MAX_OVERLAY_PRIMS));

    if (lod == LodLevel::Lod0_Full && glyph_cnt > 0)
    {
      if (auto res = ensure_glyph_buffer_capacity(glyph_cnt); !res)
      {
        m_last_error = res.error().describe();
        return 0;
      }
    }
    if (overlay_prim_cnt > 0)
    {
      if (auto res = ensure_overlay_prim_capacity(overlay_prim_cnt); !res)
      {
        m_last_error = res.error().describe();
        return 0;
      }
    }

    const ghi::CommandBuffer cmd = ghi::begin_frame(m_device);
    if (!cmd)
      return 0; // dirty patches are left untouched and applied on the next frame

    // From here on, write only per-frame data. On Vulkan, begin_frame is what picks this frame's
    // slot (and waits until the GPU is done with it), so these writes cannot touch data that a
    // submitted frame is still reading.
    if (apply_patches)
    {
      const u64 slot_offset = static_cast<u64>(ghi::get_active_frame_index(m_device)) * PATCH_STAGING_BYTES;
      if (!prepare_dirty_patches(scene, dirty, slot_offset, m_pending_copies))
      {
        m_pending_copies.clear();
        m_last_error = "Canvas2D: failed to map the patch staging buffer";
      }
    }

    const Camera2D &cam = params.camera;
    const Aabb2D frustum = cam.visible_bounds(24.0f);

    CameraUniformsGpu u{};
    u.origin_x = static_cast<f32>(cam.origin_x);
    u.origin_y = static_cast<f32>(cam.origin_y);
    u.zoom = cam.zoom;
    u.viewport_w = cam.viewport_w;
    u.viewport_h = cam.viewport_h;
    u.dpr = cam.dpr;
    u.lod_level = static_cast<u32>(lod);
    u.card_count = static_cast<u32>(scene.cards.size());
    u.bezier_count = static_cast<u32>(scene.beziers.size());
    u.selected_card = params.selected_card;
    u.hovered_card = params.hovered_card;
    u.max_vis_cards = MAX_GPU_VIS_CARDS;
    u.max_vis_markers = MAX_GPU_VIS_MARKERS;
    u.max_vis_beziers = MAX_GPU_VIS_BEZIERS;
    u.frustum_min_x = frustum.min_x;
    u.frustum_min_y = frustum.min_y;
    u.frustum_max_x = frustum.max_x;
    u.frustum_max_y = frustum.max_y;
    u.time_sec = params.time_sec;
    u.sdf_px_range = get_default_sdf_atlas().px_range;
    u.selected_bezier = params.selected_bezier;
    u.hovered_marker = params.hovered_marker;
    u.snap_marker = params.snap_marker;
    u.dragging_card = params.dragging_card;
    u.prim_count = static_cast<u32>(scene.primitives.size());
    u.max_vis_prims = MAX_GPU_VIS_PRIMS;
    {
      const ghi::EFormat fmt = ghi::get_swapchain_format(m_device);
      u.output_is_srgb = (fmt == ghi::EFormat::R8G8B8A8Srgb || fmt == ghi::EFormat::B8G8R8A8Srgb) ? 1u : 0u;
    }

    if (void *ptr = ghi::map_frame_bound_buffer(m_device, m_camera_buf))
    {
      std::memcpy(ptr, &u, sizeof(u));
      ghi::unmap_buffer(m_device, m_camera_buf);
    }

    OverlayWireUniformsGpu ow{};
    if (params.overlay_wire.active)
    {
      ow.x0 = params.overlay_wire.x0;
      ow.y0 = params.overlay_wire.y0;
      ow.x1 = params.overlay_wire.x1;
      ow.y1 = params.overlay_wire.y1;
      ow.rgba = params.overlay_wire.rgba;
      ow.is_snapped = params.overlay_wire.snapped ? 1u : 0u;
      ow.is_active = 1u;
    }
    if (void *ptr = ghi::map_frame_bound_buffer(m_device, m_overlay_wire_buf))
    {
      std::memcpy(ptr, &ow, sizeof(ow));
      ghi::unmap_buffer(m_device, m_overlay_wire_buf);
    }

    if (lod == LodLevel::Lod2_Cluster && cluster_cnt > 0)
    {
      if (void *ptr = ghi::map_frame_bound_buffer(m_device, m_clusters_buf))
      {
        std::memcpy(ptr, params.clusters.data(), static_cast<usize>(cluster_cnt) * sizeof(Cluster2D));
        ghi::unmap_buffer(m_device, m_clusters_buf);
      }
    }

    if (lod == LodLevel::Lod0_Full && glyph_cnt > 0)
    {
      if (void *ptr = ghi::map_frame_bound_buffer(m_device, m_glyphs_buf))
      {
        std::memcpy(ptr, params.glyphs.data(), static_cast<usize>(glyph_cnt) * sizeof(GlyphQuad));
        ghi::unmap_buffer(m_device, m_glyphs_buf);
      }
    }

    if (overlay_prim_cnt > 0)
    {
      if (void *ptr = ghi::map_frame_bound_buffer(m_device, m_overlay_prims_buf))
      {
        std::memcpy(ptr, params.overlay_primitives.data(), static_cast<usize>(overlay_prim_cnt) * sizeof(Primitive2D));
        ghi::unmap_buffer(m_device, m_overlay_prims_buf);
      }
    }

    // -------------------------------------------------------------------------
    // Step 0: Apply O(dirty) Partial GPU Buffer Patches (BEFORE compute cull!)
    // -------------------------------------------------------------------------
    for (usize i = 0; i < m_pending_copies.size(); ++i)
    {
      const PendingCopy &c = m_pending_copies[i];
      ghi::cmd_copy_buffer(cmd, m_patch_staging_buf, c.dst, c.size, c.src_offset, c.dst_offset);
    }

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
    if (!m_pending_copies.empty())
    {
      const ghi::BufferBarrier copy_barriers[] = {
          {.buffer = m_cards_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
          {.buffer = m_markers_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
          {.buffer = m_beziers_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
          {.buffer = m_prims_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
      };
      ghi::cmd_pipeline_barrier(cmd, Span<const ghi::BufferBarrier>(copy_barriers), {});
    }
#endif

    // -------------------------------------------------------------------------
    // Step 1: GPU Compute Frustum Culling Passes (LOD 0 & LOD 1)
    // -------------------------------------------------------------------------
    const bool has_retained = (u.card_count > 0 || u.bezier_count > 0 || u.prim_count > 0);
    if (lod != LodLevel::Lod2_Cluster && has_retained)
    {
      // Pass A: Reset indirect draw counts
      ghi::cmd_begin_pipeline(cmd, m_reset_indirect_pipe);
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_reset_indirect_pipe, m_cull_table);
      ghi::cmd_dispatch(cmd, 1u, 1u, 1u);
      ghi::cmd_end_pipeline(cmd, m_reset_indirect_pipe);

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
      {
        const ghi::BufferBarrier reset_b[] = {
            {.buffer = m_indirect_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralWrite},
        };
        ghi::cmd_pipeline_barrier(cmd, Span<const ghi::BufferBarrier>(reset_b), {});
      }
#endif

      // Pass B: Cull cards (+ markers), beziers, and retained primitives
      if (u.card_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_cull_cards_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_cull_cards_pipe, m_cull_table);
        ghi::cmd_dispatch(cmd, (u.card_count + 255u) / 256u, 1u, 1u);
        ghi::cmd_end_pipeline(cmd, m_cull_cards_pipe);
      }
      if (u.bezier_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_cull_beziers_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_cull_beziers_pipe, m_cull_table);
        ghi::cmd_dispatch(cmd, (u.bezier_count + 255u) / 256u, 1u, 1u);
        ghi::cmd_end_pipeline(cmd, m_cull_beziers_pipe);
      }
      if (u.prim_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_cull_prims_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_cull_prims_pipe, m_cull_table);
        ghi::cmd_dispatch(cmd, (u.prim_count + 255u) / 256u, 1u, 1u);
        ghi::cmd_end_pipeline(cmd, m_cull_prims_pipe);
      }

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
      {
        const ghi::BufferBarrier cull_b[] = {
            {.buffer = m_indirect_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralWrite},
        };
        ghi::cmd_pipeline_barrier(cmd, Span<const ghi::BufferBarrier>(cull_b), {});
      }
#endif

      // Pass C: Clamp indirect counts safely to buffer capacities
      ghi::cmd_begin_pipeline(cmd, m_clamp_indirect_pipe);
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_clamp_indirect_pipe, m_cull_table);
      ghi::cmd_dispatch(cmd, 1u, 1u, 1u);
      ghi::cmd_end_pipeline(cmd, m_clamp_indirect_pipe);

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
      {
        const ghi::BufferBarrier draw_b[] = {
            {.buffer = m_indirect_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
            {.buffer = m_vis_cards_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
            {.buffer = m_vis_markers_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
            {.buffer = m_vis_beziers_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
            {.buffer = m_vis_prims_buf, .old_state = ghi::EResourceState::GeneralWrite, .new_state = ghi::EResourceState::GeneralRead},
        };
        ghi::cmd_pipeline_barrier(cmd, Span<const ghi::BufferBarrier>(draw_b), {});
      }
#endif
    }

    // -------------------------------------------------------------------------
    // Step 2: Single Dynamic Rendering Pass with D32Sfloat Depth Ordering
    // -------------------------------------------------------------------------
    u32 sw_w = m_fb_w;
    u32 sw_h = m_fb_h;
    ghi::get_swapchain_extent(m_device, sw_w, sw_h);

    // clear_color is sRGB-encoded like the rest of the palette; an sRGB target wants linear values.
    f32 clear_rgb[3] = {params.clear_color[0], params.clear_color[1], params.clear_color[2]};
    if (u.output_is_srgb != 0u)
    {
      for (f32 &c : clear_rgb)
      {
        c = std::clamp(c, 0.0f, 1.0f);
        c = (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
      }
    }

    const ghi::ColorAttachment color_att{
        .texture = nullptr,
        .resolve_target = nullptr,
        .clear_color = {clear_rgb[0], clear_rgb[1], clear_rgb[2], params.clear_color[3]},
        .load_op_clear = true,
        .store_op_store = true,
    };

    const ghi::DepthAttachment depth_att{
        .texture = nullptr,
        .clear_depth = 1.0f,
        .load_op_clear = true,
        .store_op_store = false,
    };

    const ghi::RenderingInfo render_info{
        .width = sw_w,
        .height = sw_h,
        .color_attachments = Span<const ghi::ColorAttachment>(&color_att, 1),
        .depth_attachment = &depth_att,
    };

    ghi::cmd_begin_rendering(m_device, cmd, render_info);
    ghi::cmd_set_viewport(cmd, 0.0f, 0.0f, static_cast<f32>(sw_w), static_cast<f32>(sw_h));
    ghi::cmd_set_scissor(cmd, 0, 0, static_cast<i32>(sw_w), static_cast<i32>(sw_h));

    // 0. Infinite procedural dot grid
    if (params.draw_grid)
    {
      ghi::cmd_begin_pipeline(cmd, m_grid_pipe);
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_grid_pipe, m_grid_table);
      ghi::cmd_draw(cmd, 3u, 1u, 0u, 0u);
      ghi::cmd_end_pipeline(cmd, m_grid_pipe);
    }

    if (lod == LodLevel::Lod2_Cluster)
    {
      if (cluster_cnt > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_cluster_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_cluster_pipe, m_cluster_table);
        ghi::cmd_draw(cmd, 6u, cluster_cnt, 0u, 0u);
        ghi::cmd_end_pipeline(cmd, m_cluster_pipe);
      }
    }
    else
    {
      if (u.bezier_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_bezier_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_bezier_pipe, m_bezier_table);
        ghi::cmd_draw_indirect(cmd, m_indirect_buf, 8u * sizeof(u32), 1u, 16u);
        ghi::cmd_end_pipeline(cmd, m_bezier_pipe);
      }

      if (u.prim_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_prim_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_prim_pipe, m_prim_table);
        ghi::cmd_draw_indirect(cmd, m_indirect_buf, 12u * sizeof(u32), 1u, 16u);
        ghi::cmd_end_pipeline(cmd, m_prim_pipe);
      }

      if (u.card_count > 0)
      {
        ghi::cmd_begin_pipeline(cmd, m_card_pipe);
        ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_card_pipe, m_card_table);
        ghi::cmd_draw_indirect(cmd, m_indirect_buf, 0u, 1u, 16u);
        ghi::cmd_end_pipeline(cmd, m_card_pipe);
      }

      if (lod == LodLevel::Lod0_Full)
      {
        if (u.card_count > 0)
        {
          ghi::cmd_begin_pipeline(cmd, m_marker_pipe);
          ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_marker_pipe, m_marker_table);
          ghi::cmd_draw_indirect(cmd, m_indirect_buf, 4u * sizeof(u32), 1u, 16u);
          ghi::cmd_end_pipeline(cmd, m_marker_pipe);
        }

        if (glyph_cnt > 0)
        {
          ghi::cmd_begin_pipeline(cmd, m_text_pipe);
          ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_text_pipe, m_text_table);
          ghi::cmd_draw(cmd, 6u, glyph_cnt, 0u, 0u);
          ghi::cmd_end_pipeline(cmd, m_text_pipe);
        }
      }
    }

    // Immediate-mode overlays (rendered on top regardless of LOD)
    if (overlay_prim_cnt > 0)
    {
      ghi::cmd_begin_pipeline(cmd, m_overlay_prim_pipe);
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_overlay_prim_pipe, m_overlay_prim_table);
      ghi::cmd_draw(cmd, 6u, overlay_prim_cnt, 0u, 0u);
      ghi::cmd_end_pipeline(cmd, m_overlay_prim_pipe);
    }

    if (ow.is_active != 0u)
    {
      ghi::cmd_begin_pipeline(cmd, m_overlay_wire_pipe);
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, m_overlay_wire_pipe, m_overlay_wire_table);
      ghi::cmd_draw(cmd, 32u * 6u, 1u, 0u, 0u);
      ghi::cmd_end_pipeline(cmd, m_overlay_wire_pipe);
    }

    ghi::cmd_end_rendering(cmd);
    ghi::end_frame(m_device);
    return 1;
  }

  auto Canvas2D::shutdown() -> void
  {
    if (!m_device)
      return;

    // Nothing below may be destroyed while a submitted frame can still use it.
    ghi::wait_idle(m_device);

    ghi::destroy_pipeline(m_device, m_reset_indirect_pipe);
    ghi::destroy_pipeline(m_device, m_cull_cards_pipe);
    ghi::destroy_pipeline(m_device, m_cull_beziers_pipe);
    ghi::destroy_pipeline(m_device, m_cull_prims_pipe);
    ghi::destroy_pipeline(m_device, m_clamp_indirect_pipe);
    ghi::destroy_pipeline(m_device, m_grid_pipe);
    ghi::destroy_pipeline(m_device, m_cluster_pipe);
    ghi::destroy_pipeline(m_device, m_bezier_pipe);
    ghi::destroy_pipeline(m_device, m_prim_pipe);
    ghi::destroy_pipeline(m_device, m_card_pipe);
    ghi::destroy_pipeline(m_device, m_marker_pipe);
    ghi::destroy_pipeline(m_device, m_text_pipe);
    ghi::destroy_pipeline(m_device, m_overlay_wire_pipe);
    ghi::destroy_pipeline(m_device, m_overlay_prim_pipe);

    ghi::destroy_binding_layouts(m_device, ghi::span_from({m_cull_layout, m_grid_layout, m_single_storage_layout,
                                                           m_indexed_storage_layout, m_text_layout,
                                                           m_overlay_wire_layout}));
    ghi::destroy_samplers(m_device, ghi::span_from({m_atlas_sampler}));
    ghi::destroy_images(m_device, ghi::span_from({m_atlas_image}));
    ghi::destroy_buffers(
        m_device,
        ghi::span_from({m_camera_buf, m_overlay_wire_buf, m_patch_staging_buf, m_indirect_buf, m_vis_cards_buf,
                        m_vis_markers_buf, m_vis_beziers_buf, m_vis_prims_buf, m_clusters_buf, m_glyphs_buf,
                        m_overlay_prims_buf, m_cards_buf, m_markers_buf, m_beziers_buf, m_prims_buf}));

#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
    if (m_owns_ghi_utils)
    {
      ghi::utils::shutdown(m_device);
      m_owns_ghi_utils = false;
    }
#endif

    if (m_owns_device)
    {
      ghi::destroy_device(m_device);
      m_owns_device = false;
    }

    m_device = nullptr;
    m_status = 0;
  }
} // namespace iavis
