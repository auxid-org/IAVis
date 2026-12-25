// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file context.cpp
 * @brief Context creation, surface sizing, camera matrices, lights, and backbuffer readback.
 */

module;

#include <auxid/macros.hpp>
#include <functional>
#include <utility>

module iavis;

import auxid;
import iamath;
import iavis.internal;

namespace iavis
{
  namespace
  {
    auto allocate_context() -> Context_T *
    {
      au::memory::HeapAllocator alloc;
      void *mem = alloc.try_alloc(sizeof(Context_T), alignof(Context_T));
      return mem ? new (mem) Context_T() : nullptr;
    }

    // For a context whose device was never created (the deleter would wait on a null device).
    auto free_context(Context_T *context) -> void
    {
      au::memory::HeapAllocator alloc;
      context->~Context_T();
      alloc.free(context, sizeof(Context_T), alignof(Context_T));
    }

    auto device_init_info(const ContextCreateInfo &create_info) -> ghi::InitInfo
    {
      return {
          .app_name = "IAVis",
          .validation_enabled = create_info.debug_mode,
          .surface_width = create_info.surface_width,
          .surface_height = create_info.surface_height,
          .surface_creation_callback = create_info.surface_creation_callback,
          .surface_creation_callback_user_data = create_info.surface_creation_callback_user_data,
          .max_sampled_images = create_info.max_textures + 10,
      };
    }

    // Everything after the device exists; shared by the sync and async paths.
    auto finish_context(Context_T *context, const ContextCreateInfo &create_info, ghi::Device device) -> Result<Context>
    {
      ContextDeleter deleter{};
      context->device = device;
      context->max_textures = create_info.max_textures;
      context->max_materials = create_info.max_materials;
      context->max_instances = create_info.max_instances;

      context->per_frame_data.shadow_bias = 0.005f;

      if (const auto init_res = ghi::utils::initialize(context->device); init_res.is_err())
      {
        deleter(context);
        return fail(std::move(init_res.unwrap_err()));
      }

      auto result = Box<Context_T, ContextDeleter>(context, deleter);

      if (const auto pipeline_res = create_pipelines(result); pipeline_res.is_err())
      {
        return fail(std::move(pipeline_res.unwrap_err()));
      }

      set_projection_matrix(result, iamath::mat4());
      set_view_matrix(result, iamath::mat4());

      return result;
    }
  } // namespace

  auto create_context(const ContextCreateInfo &create_info) -> Result<Context>
  {
    Context_T *context = allocate_context();
    if (!context)
      return fail("failed to allocate context");

    auto device_res = ghi::create_device(device_init_info(create_info));
    if (device_res.is_err())
    {
      free_context(context);
      return fail(std::move(device_res.unwrap_err()));
    }
    return finish_context(context, create_info, device_res.unwrap());
  }

  auto create_context_async(const ContextCreateInfo &create_info, std::function<void(Result<Context>)> on_complete)
      -> void
  {
    Context_T *context = allocate_context();
    if (!context)
    {
      on_complete(fail("failed to allocate context"));
      return;
    }

    ghi::create_device_async(
        device_init_info(create_info),
        [context, create_info, on_complete = std::move(on_complete)](Result<ghi::Device> device_res) {
          if (device_res.is_err())
          {
            free_context(context);
            on_complete(fail(std::move(device_res.unwrap_err())));
            return;
          }
          on_complete(finish_context(context, create_info, device_res.unwrap()));
        });
  }

  auto get_surface_size(const Context &context) -> Pair<u32, u32>
  {
    u32 w, h;
    ghi::get_swapchain_extent(context->device, w, h);

    return Pair<u32, u32>{w, h};
  }

  auto set_surface_size(Context &context, u32 width, u32 height) -> Result<void>
  {
    return ghi::resize_swapchain(context->device, width, height);
  }

  auto copy_backbuffer_to_cpu(Context &context, Span<u8> out_data) -> Result<void>
  {
    return ghi::copy_backbuffer_to_cpu(context->device, out_data);
  }

  auto set_background_color(Context &context, const Color &color) -> void
  {
    context->clear_color[0] = color.r;
    context->clear_color[1] = color.g;
    context->clear_color[2] = color.b;
    context->clear_color[3] = 1.0f;
  }

  auto set_view_matrix(Context &context, const iamath::mat4 &view_matrix) -> void
  {
    context->per_frame_data.view = view_matrix;
  }

  auto set_projection_matrix(Context &context, const iamath::mat4 &projection_matrix) -> void
  {
    context->per_frame_data.projection = projection_matrix;
    context->per_frame_data.projection.y.y *= -1; // Vulkan Y-flip
  }

  auto set_light(Context &context, u32 index, const iamath::vec3 &position, const iamath::vec3 &target,
                 const iamath::vec3 &ambient, const iamath::vec3 &diffuse, const iamath::vec3 &specular) -> void
  {
    if (index >= 4)
      return;

    context->per_frame_data.lights[index].position = position;
    context->per_frame_data.lights[index].ambient = ambient;
    context->per_frame_data.lights[index].diffuse = diffuse;
    context->per_frame_data.lights[index].specular = specular;

    if (index == 0)
    {
      iamath::mat4 light_projection =
          iamath::perspective(iamath::Angle::from_degrees(90.0f), 1.0f, 0.1f, 100.0f, iamath::DepthRange::ZeroToOne)
              .value_or(iamath::mat4{});
      light_projection.y.y *= -1; // Vulkan Y-flip

      // A light that shines straight up or down needs another direction for the top of its picture.
      const Option<iamath::mat4> upright = iamath::look_at(position, target, iamath::vec3(0.0f, 1.0f, 0.0f));
      const iamath::mat4 light_view =
          upright.is_some()
              ? *upright
              : iamath::look_at(position, target, iamath::vec3(0.0f, 0.0f, 1.0f)).value_or(iamath::mat4{});
      context->per_frame_data.light_space_matrix = light_projection * light_view;
    }
  }

  auto set_light_count(Context &context, u32 count) -> void
  {
    if (count > 4)
      count = 4;

    context->per_frame_data.light_count = count;
  }

  auto set_shadow_mapping_enabled(Context &context, bool enabled) -> void
  {
    context->per_frame_data.shadow_mapping_enabled = enabled ? 1 : 0;
  }

  auto set_shadow_bias(Context &context, f32 bias) -> void
  {
    context->per_frame_data.shadow_bias = bias;
  }
} // namespace iavis
