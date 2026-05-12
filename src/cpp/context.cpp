// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft PVT LTD (contact@iasoft.dev)
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include <iavis_internal.hpp>

namespace iavis
{
  auto create_context(const ContextCreateInfo &create_info) -> Result<Context>
  {
    HeapAllocator alloc;
    void *mem = alloc.alloc(sizeof(Context_T), alignof(Context_T));
    if (!mem)
      return fail("failed to allocate context");

    const auto context = new (mem) Context_T();

    auto result = Box<Context_T, Deleter_Context_T<HeapAllocator>>(context, Deleter_Context_T<HeapAllocator>());

    AU_TRY_VAR(device, ghi::create_device({
                           .app_name = "IAVis",
                           .validation_enabled = create_info.debug_mode,
                           .surface_width = create_info.surface_width,
                           .surface_height = create_info.surface_height,
                           .surface_creation_callback = create_info.surface_creation_callback,
                           .surface_creation_callback_user_data = create_info.surface_creation_callback_user_data,
                           .max_sampled_images = create_info.max_textures + 10,
                       }));
    context->device = device;
    context->max_textures = create_info.max_textures;
    context->max_materials = create_info.max_materials;
    context->max_instances = create_info.max_instances;

    context->per_frame_data.shadow_bias = 0.005f;

    AU_TRY_DISCARD(ghi::utils::initialize(context->device));

    AU_TRY_DISCARD(create_pipelines(result));

    set_projection_matrix(result, glm::mat4(1.0f));
    set_view_matrix(result, glm::mat4(1.0f));

    return result;
  }

  auto __internal_destroy_context(HeapAllocator *allocator, Context_T *context) -> void
  {
    ghi::wait_idle(context->device);

    ghi::destroy_pipeline(context->device, context->main_pass_pipeline);
    ghi::destroy_pipeline(context->device, context->shadow_pass_pipeline);

    if (context->shadow_map)
      ghi::destroy_images(context->device, {context->shadow_map});
    if (context->shadow_dummy_color)
      ghi::destroy_images(context->device, {context->shadow_dummy_color});
    if (context->shadow_sampler)
      ghi::destroy_samplers(context->device, {context->shadow_sampler});

    ghi::destroy_binding_layouts(context->device, {context->global_ubo_layout, context->per_frame_ubo_layout});
    ghi::destroy_buffers(context->device, {context->per_frame_ubo, context->instance_ssbo});

    ghi::utils::shutdown(context->device);

    ghi::destroy_device(context->device);

    context->~Context_T();
    allocator->free(context, sizeof(Context_T), alignof(Context_T));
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

  auto set_view_matrix(Context &context, const glm::mat4 &view_matrix) -> void
  {
    context->per_frame_data.view = view_matrix;
  }

  auto set_projection_matrix(Context &context, const glm::mat4 &projection_matrix) -> void
  {
    context->per_frame_data.projection = projection_matrix;
    context->per_frame_data.projection[1][1] *= -1; // Vulkan Y-flip
  }

  auto set_light(Context &context, u32 index, const glm::vec3 &position, const glm::vec3 &target, const glm::vec3 &ambient,
                 const glm::vec3 &diffuse, const glm::vec3 &specular) -> void
  {
    if (index >= 4)
      return;

    context->per_frame_data.lights[index].position = position;
    context->per_frame_data.lights[index].ambient = ambient;
    context->per_frame_data.lights[index].diffuse = diffuse;
    context->per_frame_data.lights[index].specular = specular;

    if (index == 0)
    {
        // Simple shadow mapping configuration for the first light
        glm::mat4 light_projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
        light_projection[1][1] *= -1; // Vulkan Y-flip
        glm::mat4 light_view = glm::lookAt(position, target, glm::vec3(0.0f, 1.0f, 0.0f));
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