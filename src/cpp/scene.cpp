// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file scene.cpp
 * @brief Scene creation, frame rendering, and GPU resource updates.
 */

module;

#include <algorithm>
#include <auxid/macros.hpp>
#include <cstring>
#include <utility>

module iavis;

import auxid;
import iamath;
import iavis.internal;

namespace iavis
{
  namespace
  {
    [[nodiscard]] auto entity_texture(const Scene_T &scene, const EntityData &entity) -> u32
    {
      const auto m = static_cast<u32>(entity.material);
      return (m < scene.materials.size()) ? scene.materials[m].diffuse_index : 0u;
    }

    // Draws the first `total` sorted entities as instanced runs of the same geometry, splitting runs
    // on texture changes too when `texture_group` is given (WebGPU binds one texture per group).
    auto draw_batches(ghi::CommandBuffer cmd, Scene_T &scene, u32 total, ghi::Pipeline pipeline, i32 texture_group)
        -> void
    {
      u32 first = 0;
      while (first < total)
      {
        const EntityData &head = scene.entities[scene.sorted_entities[first]];
        const GeometryData *geometry = head.geometry_data;
        const u32 texture = entity_texture(scene, head);
        u32 count = 1;
        while (first + count < total)
        {
          const EntityData &next = scene.entities[scene.sorted_entities[first + count]];
          if (next.geometry_data != geometry || (texture_group >= 0 && entity_texture(scene, next) != texture))
            break;
          ++count;
        }

        if (texture_group >= 0)
        {
          const bool bound = texture < scene.texture_tables.size() && scene.texture_tables[texture];
          const ghi::DescriptorTable table = bound ? scene.texture_tables[texture] : scene.texture_tables[0];
          ghi::cmd_bind_descriptor_table(cmd, static_cast<u32>(texture_group), pipeline, table, Span<const u32>{});
        }
        const ghi::Buffer vertex_buffers[] = {geometry->vertex_buffer};
        const u64 vertex_offsets[] = {0};
        ghi::cmd_bind_vertex_buffers(cmd, 0, vertex_buffers, vertex_offsets);
        ghi::cmd_bind_index_buffer(cmd, geometry->index_buffer, 0, true);
        ghi::cmd_draw_indexed(cmd, geometry->index_count, count, 0, 0, first);
        first += count;
      }
    }
  } // namespace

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
    if (const auto buffer_res = ghi::create_buffers(context->device, material_buffer_descs, material_buffer_outs);
        buffer_res.is_err())
    {
      return fail(std::move(buffer_res.unwrap_err()));
    }

    ghi::DescriptorTable *global_table_outs[] = {&scene->global_descriptor_table};
    if (const auto table_res =
            ghi::create_descriptor_tables(context->device, false, context->global_ubo_layout, global_table_outs);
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
#if !defined(__EMSCRIPTEN__) && !defined(IAVIS_BACKEND_WEBGPU)
            .sampler = context->shadow_sampler, // WebGPU reads the depth map with textureLoad
#endif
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
#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
        // No bindless array on WebGPU: each texture gets its own bind group.
        if (scene->texture_tables.size() <= index)
          scene->texture_tables.resize(static_cast<usize>(index) + 1u, nullptr);
        if (!scene->texture_tables[index])
        {
          ghi::DescriptorTable *outs[] = {&scene->texture_tables[index]};
          if (ghi::create_descriptor_tables(scene->context->device, false, scene->context->texture_layout, outs)
                  .is_err())
            continue;
        }
        updates.push_back(
            {.table = scene->texture_tables[index], .binding = 0, .array_element = 0, .image = scene->textures[index]});
        updates.push_back({.table = scene->texture_tables[index],
                           .binding = 1,
                           .array_element = 0,
                           .sampler = ghi::utils::get_default_sampler(scene->context->device)});
#else
        updates.push_back({
            .table = scene->global_descriptor_table,
            .binding = 0,
            .array_element = index,

            .image = scene->textures[index],
            .sampler = ghi::utils::get_default_sampler(scene->context->device),
        });
#endif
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
        // Group by geometry, then by diffuse texture, so each run is one instanced draw.
        std::sort(scene->sorted_entities.begin(), scene->sorted_entities.end(), [&](usize a, usize b) {
          const EntityData &ea = scene->entities[a];
          const EntityData &eb = scene->entities[b];
          if (ea.geometry_data != eb.geometry_data)
            return ea.geometry_data < eb.geometry_data;
          return entity_texture(*scene, ea) < entity_texture(*scene, eb);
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
        const iamath::mat3 &nm = entity.normal_matrix;
        const auto column = [](const iamath::vec3 &v) -> iamath::vec4 { return {v.x, v.y, v.z, 0.0f}; };
        instance_data.normal_matrix_col0 = column(nm.x);
        instance_data.normal_matrix_col1 = column(nm.y);
        instance_data.normal_matrix_col2 = column(nm.z);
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
#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
      // Per-frame data only (group 0): the shadow map being written must not be bound here.
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 0, scene->context->shadow_pass_pipeline,
                                                 scene->context->per_frame_descriptor_table);
#else
      ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->shadow_pass_pipeline, scene->global_descriptor_table,
                                     Span<const u32>{});
      ghi::cmd_bind_frame_bound_descriptor_table(cmd, 1, scene->context->shadow_pass_pipeline,
                                                 scene->context->per_frame_descriptor_table);
#endif
      draw_batches(cmd, *scene, total_instances, scene->context->shadow_pass_pipeline, -1);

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

#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
    draw_batches(cmd, *scene, total_instances, scene->context->main_pass_pipeline, 2);
#else
    draw_batches(cmd, *scene, total_instances, scene->context->main_pass_pipeline, -1);
#endif

    ghi::cmd_end_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_end_rendering(cmd);

    ghi::end_frame(scene->context->device);
  }
} // namespace iavis
