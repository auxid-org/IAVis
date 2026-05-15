// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

#include <iavis_internal.hpp>
#include <algorithm>

namespace iavis
{
  auto __internal_destroy_scene(HeapAllocator *allocator, Scene_T *scene) -> void
  {
    ghi::wait_idle(scene->context->device);

    for (const auto &image : scene->textures)
    {
      if (image == ghi::utils::get_default_image())
        continue;

      ghi::destroy_images(scene->context->device, {image});
    }
    scene->textures.clear();

    scene->materials.clear();

    for (const auto &geometry : scene->geometries)
      ghi::destroy_buffers(scene->context->device, {geometry.vertex_buffer, geometry.index_buffer});
    scene->geometries.clear();

    scene->entities.clear();

    ghi::destroy_buffers(scene->context->device, {scene->material_ssbo});

    scene->~Scene_T();
    allocator->free(scene, sizeof(Scene_T), alignof(Scene_T));
  }

  auto create_scene(Context &context) -> Result<Scene>
  {
    HeapAllocator alloc;
    void *mem = alloc.alloc(sizeof(Scene_T), alignof(Scene_T));
    if (!mem)
      return fail("failed to allocate scene");

    const auto scene = new (mem) Scene_T();
    scene->context = context.get();

    auto result = Box<Scene_T, Deleter_Scene_T<HeapAllocator>>(scene, Deleter_Scene_T<HeapAllocator>());

    AU_TRY_DISCARD(ghi::create_buffers(context->device,
                                       {
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(MaterialData) * context->max_materials,
                                               .usage = ghi::EBufferUsage::StaticStorage,
                                               .cpu_visible = true,
                                           },
                                       },
                                       {&scene->material_ssbo}));

    AU_TRY_DISCARD(ghi::create_descriptor_tables(context->device, false, context->global_ubo_layout,
                                                 {&scene->global_descriptor_table}));

    ghi::update_descriptor_tables(context->device, {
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
                                                   });

    AU_TRY_DISCARD(create_default_geometries(result));
    AU_TRY_DISCARD(create_default_textures_and_materials(result));

    return result;
  }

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

      ghi::update_descriptor_tables(scene->context->device, updates);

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

  auto render_scene(Scene &scene) -> void
  {
    const auto cmd = ghi::begin_frame(scene->context->device);

    update_resources(scene);

    const auto ptr = ghi::map_frame_bound_buffer(scene->context->device, scene->context->per_frame_ubo);
    memcpy(ptr, &scene->context->per_frame_data, sizeof(PerFrameUBO));
    ghi::unmap_buffer(scene->context->device, scene->context->per_frame_ubo);

    u32 w, h;
    ghi::get_swapchain_extent(scene->context->device, w, h);

    // Populate instance data once for both passes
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

    // --- SHADOW PASS ---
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
      ghi::cmd_pipeline_barrier(cmd, {}, {shadow_barriers, 2});

      ghi::ColorAttachment shadow_color_attachment{};
      shadow_color_attachment.texture = scene->context->shadow_dummy_color;
      shadow_color_attachment.load_op_clear = 0;
      shadow_color_attachment.store_op_store = 0;

      ghi::DepthAttachment shadow_depth_attachment{};
      shadow_depth_attachment.texture = scene->context->shadow_map;
      shadow_depth_attachment.clear_depth = 1.0f;
      shadow_depth_attachment.load_op_clear = 1;
      shadow_depth_attachment.store_op_store = 1;

      ghi::RenderingInfo shadow_rendering_info{.width = 2048,
                                               .height = 2048,
                                               .color_attachments = {&shadow_color_attachment, 1},
                                               .depth_attachment = &shadow_depth_attachment};

      ghi::cmd_begin_rendering(scene->context->device, cmd, shadow_rendering_info);
      ghi::cmd_set_viewport(cmd, 0, 0, 2048.0f, 2048.0f);
      ghi::cmd_set_scissor(cmd, 0, 0, 2048, 2048);

      ghi::cmd_begin_pipeline(cmd, scene->context->shadow_pass_pipeline);
      ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->shadow_pass_pipeline, scene->global_descriptor_table, {});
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
            ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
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
          ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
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
      ghi::cmd_pipeline_barrier(cmd, {}, {&to_read_barrier, 1});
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
      ghi::cmd_pipeline_barrier(cmd, {}, {shadow_barriers, 2});
    }

    // --- MAIN PASS ---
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

    ghi::RenderingInfo rendering_info{
        .width = w, .height = h, .color_attachments = {&color_attachment, 1}, .depth_attachment = &depth_attachment};

    ghi::cmd_begin_rendering(scene->context->device, cmd, rendering_info);

    ghi::cmd_set_viewport(cmd, 0, 0, (f32) w, (f32) h);
    ghi::cmd_set_scissor(cmd, 0, 0, w, h);

    ghi::cmd_begin_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->main_pass_pipeline, scene->global_descriptor_table, {});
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
          ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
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
        ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
        ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
        ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);
      }
    }

    ghi::cmd_end_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_end_rendering(cmd);

    ghi::end_frame(scene->context->device);
  }
} // namespace iavis