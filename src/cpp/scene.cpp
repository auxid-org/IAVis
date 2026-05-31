// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

/**
 * @file scene.cpp
 * @brief Scene creation, frame rendering, and GPU resource updates.
 */

module;

#include <algorithm>
#include <auxid/macros.hpp>
#include <cstring>
#include <utility>

#include <glm/glm.hpp>

module iavis;

import auxid;
import iavis.internal;

namespace iavis
{
  auto create_scene(Context &context) -> Result<Scene>
  {
    au::memory::HeapAllocator alloc;
    void *mem = alloc.try_alloc(sizeof(Scene_T), alignof(Scene_T));
    if (!mem)
      return fail("failed to allocate scene");

    const auto scene = new (mem) Scene_T();
    scene->context = context.get();

    SceneDeleter deleter{.alloc = alloc};
    auto result = Box<Scene_T, SceneDeleter>(scene, deleter);

    const ghi::BufferDesc material_buffer_desc{
        .size_bytes = sizeof(MaterialData) * context->max_materials,
        .usage = ghi::EBufferUsage::StaticStorage,
        .cpu_visible = true,
    };
    const ghi::BufferDesc material_buffer_descs[] = {material_buffer_desc};
    ghi::Buffer *material_buffer_outs[] = {&scene->material_ssbo};
    if (const auto buffer_res =
            ghi::create_buffers(context->device, material_buffer_descs, material_buffer_outs);
        buffer_res.is_err())
    {
      return fail(std::move(buffer_res.unwrap_err()));
    }

    ghi::DescriptorTable *global_table_outs[] = {&scene->global_descriptor_table};
    if (const auto table_res = ghi::create_descriptor_tables(context->device, false, context->global_ubo_layout,
                                                           global_table_outs);
        table_res.is_err())
    {
      return fail(std::move(table_res.unwrap_err()));
    }

    const ghi::DescriptorUpdate global_updates[] = {
        {
            .table = scene->global_descriptor_table,
            .binding = 1,
            .array_element = 0,

            .buffer = scene->material_ssbo,
            .buffer_offset = 0,
            .buffer_range = 0,
        },
        {
            .table = scene->global_descriptor_table,
            .binding = 2,
            .array_element = 0,

            .image = context->shadow_map,
            .sampler = context->shadow_sampler,
        },
    };
    ghi::update_descriptor_tables(context->device, global_updates);

    if (const auto geom_res = create_default_geometries(result); geom_res.is_err())
      return fail(std::move(geom_res.unwrap_err()));

    if (const auto tex_res = create_default_textures_and_materials(result); tex_res.is_err())
      return fail(std::move(tex_res.unwrap_err()));

    return result;
  }

  /** @cond INTERNAL */
  auto update_resources(Scene &scene) -> void
  {
    if AU_UNLIKELY (!scene->dirty_textures.empty())
    {
      Vec<ghi::DescriptorUpdate> updates;
      for (const auto index : scene->dirty_textures)
      {
        updates.push_back({
            .table = scene->global_descriptor_table,
            .binding = 0,
            .array_element = index,

            .image = scene->textures[index],
            .sampler = ghi::utils::get_default_sampler(),
        });
      }

      ghi::update_descriptor_tables(scene->context->device, Span<const ghi::DescriptorUpdate>(updates));

      scene->dirty_textures.clear();
    }

    if AU_UNLIKELY (!scene->dirty_materials.empty())
    {
      const auto ptr = static_cast<MaterialData *>(ghi::map_buffer(scene->context->device, scene->material_ssbo));

      for (const auto index : scene->dirty_materials)
      {
        memcpy(ptr + index, &scene->materials[index], sizeof(MaterialData));
      }

      ghi::unmap_buffer(scene->context->device, scene->material_ssbo);

      scene->dirty_materials.clear();
    }
  }
  /** @endcond */

  auto render_scene(Scene &scene) -> void
  {
    const auto cmd = ghi::begin_frame(scene->context->device);

    update_resources(scene);

    const auto ptr = ghi::map_frame_bound_buffer(scene->context->device, scene->context->per_frame_ubo);
    memcpy(ptr, &scene->context->per_frame_data, sizeof(PerFrameUBO));
    ghi::unmap_buffer(scene->context->device, scene->context->per_frame_ubo);

    u32 w, h;
    ghi::get_swapchain_extent(scene->context->device, w, h);

    u32 total_instances = 0;

    if (scene->entities_dirty)
    {
      scene->sorted_entities.clear();
      scene->sorted_entities.reserve(scene->entities.size());
      for (usize i = 0; i < scene->entities.size(); ++i)
      {
        if (scene->entities[i].geometry_data != nullptr)
        {
          scene->sorted_entities.push_back(i);
        }
      }

      if (!scene->sorted_entities.empty())
      {
        std::sort(scene->sorted_entities.begin(), scene->sorted_entities.end(), [&](usize a, usize b) {
          return scene->entities[a].geometry_data < scene->entities[b].geometry_data;
        });
      }

      scene->entities_dirty = false;
    }

    if (!scene->sorted_entities.empty())
    {
      const auto instance_ptr = static_cast<InstanceData *>(
          ghi::map_frame_bound_buffer(scene->context->device, scene->context->instance_ssbo));

      for (usize i = 0; i < scene->sorted_entities.size(); ++i)
      {
        if (total_instances >= scene->context->max_instances)
          break;

        const auto &entity = scene->entities[scene->sorted_entities[i]];
        auto &instance_data = instance_ptr[total_instances];
        instance_data.model_matrix = entity.transform_matrix;
        glm::mat3 nm = entity.normal_matrix;
        instance_data.normal_matrix_col0 = glm::vec4(nm[0], 0.0f);
        instance_data.normal_matrix_col1 = glm::vec4(nm[1], 0.0f);
        instance_data.normal_matrix_col2 = glm::vec4(nm[2], 0.0f);
        instance_data.material_index = static_cast<u32>(entity.material);

        total_instances++;
      }

      ghi::unmap_buffer(scene->context->device, scene->context->instance_ssbo);
    }

    if (scene->context->per_frame_data.shadow_mapping_enabled)
    {
      ghi::ImageBarrier shadow_barriers[] = {
          {
              .image = scene->context->shadow_map,
              .old_state = scene->context->shadow_map_needs_init ? ghi::EResourceState::Undefined
                                                                 : ghi::EResourceState::GeneralRead,
              .new_state = ghi::EResourceState::DepthTarget,
          },
          {
              .image = scene->context->shadow_dummy_color,
              .old_state = scene->context->shadow_map_needs_init ? ghi::EResourceState::Undefined
                                                                 : ghi::EResourceState::ColorTarget,
              .new_state = ghi::EResourceState::ColorTarget,
          }};
      scene->context->shadow_map_needs_init = false;
      ghi::cmd_pipeline_barrier(cmd, {}, shadow_barriers);

      ghi::ColorAttachment shadow_color_attachment{};
      shadow_color_attachment.texture = scene->context->shadow_dummy_color;
      shadow_color_attachment.load_op_clear = 0;
      shadow_color_attachment.store_op_store = 0;

      ghi::DepthAttachment shadow_depth_attachment{};
      shadow_depth_attachment.texture = scene->context->shadow_map;
      shadow_depth_attachment.clear_depth = 1.0f;
      shadow_depth_attachment.load_op_clear = 1;
      shadow_depth_attachment.store_op_store = 1;

      const ghi::ColorAttachment shadow_colors[] = {shadow_color_attachment};
      ghi::RenderingInfo shadow_rendering_info{.width = 2048,
                                               .height = 2048,
                                               .color_attachments = shadow_colors,
                                               .depth_attachment = &shadow_depth_attachment};

      ghi::cmd_begin_rendering(scene->context->device, cmd, shadow_rendering_info);
      ghi::cmd_set_viewport(cmd, 0, 0, 2048.0f, 2048.0f);
      ghi::cmd_set_scissor(cmd, 0, 0, 2048, 2048);

      ghi::cmd_begin_pipeline(cmd, scene->context->shadow_pass_pipeline);
      ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->shadow_pass_pipeline, scene->global_descriptor_table,
                                     Span<const u32>{});
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 1, scene->context->shadow_pass_pipeline,
                                                 scene->context->per_frame_descriptor_table);

      if (total_instances > 0)
      {
        u32 current_instance_count = 0;
        u32 first_instance = 0;
        const GeometryData *current_geometry = scene->entities[scene->sorted_entities[0]].geometry_data;

        for (usize i = 0; i < total_instances; ++i)
        {
          const auto &entity = scene->entities[scene->sorted_entities[i]];
          if (entity.geometry_data != current_geometry)
          {
            {
              const ghi::Buffer vertex_buffers[] = {current_geometry->vertex_buffer};
              const u64 vertex_offsets[] = {0};
              ghi::cmd_bind_vertex_buffers(cmd, 0, vertex_buffers, vertex_offsets);
            }
            ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
            ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);

            first_instance += current_instance_count;
            current_instance_count = 0;
            current_geometry = entity.geometry_data;
          }
          current_instance_count++;
        }

        if (current_instance_count > 0)
        {
          {
            const ghi::Buffer vertex_buffers[] = {current_geometry->vertex_buffer};
            const u64 vertex_offsets[] = {0};
            ghi::cmd_bind_vertex_buffers(cmd, 0, vertex_buffers, vertex_offsets);
          }
          ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
          ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);
        }
      }

      ghi::cmd_end_pipeline(cmd, scene->context->shadow_pass_pipeline);
      ghi::cmd_end_rendering(cmd);

      ghi::ImageBarrier to_read_barrier{
          .image = scene->context->shadow_map,
          .old_state = ghi::EResourceState::DepthTarget,
          .new_state = ghi::EResourceState::GeneralRead,
      };
      {
        const ghi::ImageBarrier barriers[] = {to_read_barrier};
        ghi::cmd_pipeline_barrier(cmd, {}, barriers);
      }
    }
    else if (scene->context->shadow_map_needs_init)
    {
      ghi::ImageBarrier shadow_barriers[] = {{
                                                 .image = scene->context->shadow_map,
                                                 .old_state = ghi::EResourceState::Undefined,
                                                 .new_state = ghi::EResourceState::GeneralRead,
                                             },
                                             {
                                                 .image = scene->context->shadow_dummy_color,
                                                 .old_state = ghi::EResourceState::Undefined,
                                                 .new_state = ghi::EResourceState::ColorTarget,
                                             }};
      scene->context->shadow_map_needs_init = false;
      ghi::cmd_pipeline_barrier(cmd, {}, shadow_barriers);
    }

    ghi::ColorAttachment color_attachment{};
    color_attachment.texture = nullptr;
    color_attachment.resolve_target = nullptr;
    color_attachment.clear_color[0] = scene->context->clear_color[0];
    color_attachment.clear_color[1] = scene->context->clear_color[1];
    color_attachment.clear_color[2] = scene->context->clear_color[2];
    color_attachment.clear_color[3] = scene->context->clear_color[3];
    color_attachment.load_op_clear = 1;
    color_attachment.store_op_store = 1;

    ghi::DepthAttachment depth_attachment{};
    depth_attachment.texture = nullptr;
    depth_attachment.clear_depth = 1.0f;
    depth_attachment.load_op_clear = 1;
    depth_attachment.store_op_store = 1;

    const ghi::ColorAttachment main_colors[] = {color_attachment};
    ghi::RenderingInfo rendering_info{
        .width = w, .height = h, .color_attachments = main_colors, .depth_attachment = &depth_attachment};

    ghi::cmd_begin_rendering(scene->context->device, cmd, rendering_info);

    ghi::cmd_set_viewport(cmd, 0, 0, (f32) w, (f32) h);
    ghi::cmd_set_scissor(cmd, 0, 0, w, h);

    ghi::cmd_begin_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->main_pass_pipeline, scene->global_descriptor_table,
                                   Span<const u32>{});
    ghi::cmd_bind_frame_bound_descriptor_table(cmd, 1, scene->context->main_pass_pipeline,
                                               scene->context->per_frame_descriptor_table);

    if (total_instances > 0)
    {
      u32 current_instance_count = 0;
      u32 first_instance = 0;
      const GeometryData *current_geometry = scene->entities[scene->sorted_entities[0]].geometry_data;

      for (usize i = 0; i < total_instances; ++i)
      {
        const auto &entity = scene->entities[scene->sorted_entities[i]];
        if (entity.geometry_data != current_geometry)
        {
          {
            const ghi::Buffer vertex_buffers[] = {current_geometry->vertex_buffer};
            const u64 vertex_offsets[] = {0};
            ghi::cmd_bind_vertex_buffers(cmd, 0, vertex_buffers, vertex_offsets);
          }
          ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
          ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);

          first_instance += current_instance_count;
          current_instance_count = 0;
          current_geometry = entity.geometry_data;
        }
        current_instance_count++;
      }

      if (current_instance_count > 0)
      {
        const ghi::Buffer vertex_buffers[] = {current_geometry->vertex_buffer};
        const u64 vertex_offsets[] = {0};
        ghi::cmd_bind_vertex_buffers(cmd, 0, vertex_buffers, vertex_offsets);
        ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
        ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);
      }
    }

    ghi::cmd_end_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_end_rendering(cmd);

    ghi::end_frame(scene->context->device);
  }
} // namespace iavis
