// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.


// What all scenes of a context share: the shaders and pipelines, the map of the shadows, and the buffers for a picture.

module;

#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

module iavis;

import auxid;
import iaghi;
import iaghi.utils;
import iamath;

#include "../internal/state.hpp"
#if IAVIS_IS_WEBGPU
#include "../hpp/iavis3d_shaders_wgsl.hpp"
#else
#include "../hpp/iavis3d_shaders_glsl.hpp"
#endif

namespace iavis
{
  namespace
  {
    using iaghi::BindingLayoutEntry;
    using iaghi::BindingType;
    using iaghi::Format;
    using iaghi::ShaderStage;

    struct Shaders
    {
      iaghi::Shader main_vertex{};
      iaghi::Shader main_fragment{};
      iaghi::Shader shadow_vertex{};
      iaghi::Shader shadow_fragment{};
    };

#if IAVIS_IS_WEBGPU
    auto create_shaders(iaghi::Device &device) -> Result<Shaders>
    {
      const Format format = device.screen_format();
      const bool is_srgb = format == Format::R8G8B8A8Srgb || format == Format::B8G8R8A8Srgb;
      const String main_code = String::format("const OUTPUT_IS_SRGB: bool = {};\n{}{}", is_srgb, wgsl3d::COMMON_WGSL,
                                              wgsl3d::MAIN_PASS_WGSL);
      const String shadow_code = String::format("{}{}", wgsl3d::COMMON_WGSL, wgsl3d::SHADOW_PASS_WGSL);
      Shaders shaders;
      shaders.main_vertex = AU_TRY(device.create_shader_from_wgsl(main_code, ShaderStage::Vertex, "vs_main"));
      shaders.main_fragment = AU_TRY(device.create_shader_from_wgsl(main_code, ShaderStage::Fragment, "fs_main"));
      shaders.shadow_vertex = AU_TRY(device.create_shader_from_wgsl(shadow_code, ShaderStage::Vertex, "vs_main"));
      shaders.shadow_fragment = AU_TRY(device.create_shader_from_wgsl(shadow_code, ShaderStage::Fragment, "fs_main"));
      return shaders;
    }
#else
    auto create_shaders(iaghi::Device &device) -> Result<Shaders>
    {
      using iaghi::utils::create_shader_from_glsl;
      Shaders shaders;
      shaders.main_vertex =
          AU_TRY(create_shader_from_glsl(device, glsl3d::MAIN_PASS_VERTEX_SHADER, ShaderStage::Vertex));
      shaders.main_fragment =
          AU_TRY(create_shader_from_glsl(device, glsl3d::MAIN_PASS_FRAGMENT_SHADER, ShaderStage::Fragment));
      shaders.shadow_vertex =
          AU_TRY(create_shader_from_glsl(device, glsl3d::SHADOW_PASS_VERTEX_SHADER, ShaderStage::Vertex));
      shaders.shadow_fragment =
          AU_TRY(create_shader_from_glsl(device, glsl3d::SHADOW_PASS_FRAGMENT_SHADER, ShaderStage::Fragment));
      return shaders;
    }
#endif

    auto create_layouts(iaghi::Device &device, const Limits &limits, Renderer &renderer) -> Result<void>
    {
      const BindingLayoutEntry frame_entries[] = {
          {.binding = 0, .stages = ShaderStage::Vertex | ShaderStage::Fragment, .type = BindingType::UniformBuffer},
          {.binding = 1, .stages = ShaderStage::Vertex, .type = BindingType::StorageBuffer, .is_read_only = true},
      };
      renderer.frame_layout = AU_TRY(device.create_binding_layout(frame_entries));

      constexpr BindingLayoutEntry MATERIALS{.binding = 1, .type = BindingType::StorageBuffer, .is_read_only = true};
#if IAVIS_IS_WEBGPU
      AU_UNUSED(limits);
      const BindingLayoutEntry scene_entries[] = {
          MATERIALS, {.binding = 2, .type = BindingType::SampledImage, .is_depth_image = true}};
      const BindingLayoutEntry texture_entries[] = {{.binding = 0, .type = BindingType::SampledImage},
                                                    {.binding = 1, .type = BindingType::Sampler}};
      renderer.texture_layout = AU_TRY(device.create_binding_layout(texture_entries));
#else
      const BindingLayoutEntry scene_entries[] = {
          {.binding = 0,
           .count = limits.texture_count,
           .type = BindingType::CombinedImageSampler,
           .is_bindless = true},
          MATERIALS,
          {.binding = 2, .type = BindingType::CombinedImageSampler},
      };
#endif
      renderer.scene_layout = AU_TRY(device.create_binding_layout(scene_entries));
      return {};
    }

    auto create_pipelines(iaghi::Device &device, Renderer &renderer) -> Result<void>
    {
      const Shaders shaders = AU_TRY(create_shaders(device));
      const iaghi::VertexBinding vertex_bindings[] = {{.binding = 0, .stride = sizeof(GeometryVertex)}};
      const iaghi::VertexAttribute vertex_attributes[] = {
          {.location = 0, .binding = 0, .format = Format::R32G32B32A32Float, .offset = 0},
          {.location = 1, .binding = 0, .format = Format::R32G32B32A32Float, .offset = sizeof(iamath::vec4)},
      };

#if IAVIS_IS_WEBGPU
      const iaghi::BindingLayout main_layouts[] = {renderer.scene_layout, renderer.frame_layout,
                                                   renderer.texture_layout};
#else
      const iaghi::BindingLayout main_layouts[] = {renderer.scene_layout, renderer.frame_layout};
#endif
      renderer.main_pipeline = AU_TRY(device.create_graphics_pipeline({
          .vertex_shader = shaders.main_vertex,
          .fragment_shader = shaders.main_fragment,
          .binding_layouts = main_layouts,
          .vertex_bindings = vertex_bindings,
          .vertex_attributes = vertex_attributes,
      }));

      // It writes the map of the shadows, so it must not read the scene, which has the map.
      const Format shadow_formats[] = {Format::R8G8B8A8Unorm};
      const iaghi::BindingLayout shadow_layouts[] = {renderer.frame_layout};
      renderer.shadow_pipeline = AU_TRY(device.create_graphics_pipeline({
          .vertex_shader = shaders.shadow_vertex,
          .fragment_shader = shaders.shadow_fragment,
          .color_formats = shadow_formats,
          .depth_format = Format::D32Sfloat,
          .blend_mode = iaghi::BlendMode::Opaque,
          .binding_layouts = shadow_layouts,
          .vertex_bindings = vertex_bindings,
          .vertex_attributes = vertex_attributes,
      }));

      for (const iaghi::Shader shader :
           {shaders.main_vertex, shaders.main_fragment, shaders.shadow_vertex, shaders.shadow_fragment})
        device.destroy_shader(shader);
      return {};
    }

    auto create_images(iaghi::Device &device, Renderer &renderer) -> Result<void>
    {
      renderer.shadow_map = AU_TRY(device.create_image({
          .width = SHADOW_MAP_SIZE,
          .height = SHADOW_MAP_SIZE,
          .format = Format::D32Sfloat,
          .usage = iaghi::ImageUsage::DepthTarget | iaghi::ImageUsage::Sampled,
          .name = "shadow map",
      }));
      renderer.shadow_color = AU_TRY(device.create_image({
          .width = SHADOW_MAP_SIZE,
          .height = SHADOW_MAP_SIZE,
          .format = Format::R8G8B8A8Unorm,
          .usage = iaghi::ImageUsage::ColorTarget,
          .name = "shadow color",
      }));
      renderer.texture_sampler = AU_TRY(device.create_sampler());
      renderer.shadow_sampler = AU_TRY(device.create_sampler({.is_repeating = false, .name = "shadow sampler"}));
      return {};
    }

    auto create_buffers(iaghi::Device &device, const Limits &limits, Renderer &renderer) -> Result<void>
    {
      renderer.frame_buffer = AU_TRY(device.create_buffer({
          .size = sizeof(FrameData),
          .usage = iaghi::BufferUsage::FrameBoundUniform,
          .is_cpu_visible = true,
          .name = "frame",
      }));
      renderer.instance_buffer = AU_TRY(device.create_buffer({
          .size = static_cast<u64>(limits.entity_count) * sizeof(InstanceData),
          .usage = iaghi::BufferUsage::FrameBoundStorage,
          .is_cpu_visible = true,
          .name = "instances",
      }));
      renderer.frame_table =
          AU_TRY(device.create_descriptor_table(renderer.frame_layout, {.is_frame_bound = true}));
      const iaghi::DescriptorUpdate updates[] = {{.binding = 0, .buffer = renderer.frame_buffer},
                                                 {.binding = 1, .buffer = renderer.instance_buffer}};
      return device.update_descriptor_table(renderer.frame_table, updates);
    }
  } // namespace

  auto create_renderer(iaghi::Device &device, const Limits &limits) -> Result<Renderer>
  {
    Renderer renderer;
    AU_TRY_DISCARD(create_layouts(device, limits, renderer));
    AU_TRY_DISCARD(create_pipelines(device, renderer));
    AU_TRY_DISCARD(create_images(device, renderer));
    AU_TRY_DISCARD(create_buffers(device, limits, renderer));
    return renderer;
  }
} // namespace iavis
