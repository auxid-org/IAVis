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
#include <algorithm>

namespace iavis
{
  auto create_pipelines(Context &context) -> Result<void>;
  auto create_default_geometries(Scene &scene) -> Result<void>;
  auto create_default_textures_and_materials(Scene &scene) -> Result<void>;

  auto update_resources(Scene &scene) -> void;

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
                       }));
    context->device = device;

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

    ghi::destroy_binding_layouts(context->device, {context->global_ubo_layout, context->per_frame_ubo_layout});
    ghi::destroy_buffers(context->device, {context->global_ubo, context->per_frame_ubo, context->instance_ssbo});

    ghi::utils::shutdown(context->device);

    ghi::destroy_device(context->device);

    context->~Context_T();
    allocator->free(context, sizeof(Context_T), alignof(Context_T));
  }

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
                                               .size_bytes = sizeof(MaterialData) * MAX_MATERIALS,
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
                                                           .binding = 0,
                                                           .array_element = 0,

                                                           .buffer = context->global_ubo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
                                                       },
                                                       {
                                                           .table = scene->global_descriptor_table,
                                                           .binding = 2,
                                                           .array_element = 0,

                                                           .buffer = scene->material_ssbo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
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
            .binding = 1,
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
    ghi::cmd_set_viewport(cmd, 0, 0, w, h);
    ghi::cmd_set_scissor(cmd, 0, 0, w, h);

    ghi::cmd_begin_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::cmd_bind_descriptor_table(cmd, 0, scene->context->main_pass_pipeline, scene->global_descriptor_table, {});
    ghi::cmd_bind_frame_bound_descriptor_table(cmd, 1, scene->context->main_pass_pipeline,
                                               scene->context->per_frame_descriptor_table);

    if (!scene->entities.empty())
    {
      Vec<usize> sorted_indices;
      sorted_indices.reserve(scene->entities.size());
      for (usize i = 0; i < scene->entities.size(); ++i)
      {
        if (scene->entities[i].geometry_data != nullptr)
        {
          sorted_indices.push_back(i);
        }
      }

      if (!sorted_indices.empty())
      {
        std::sort(sorted_indices.begin(), sorted_indices.end(), [&](usize a, usize b) {
          return scene->entities[a].geometry_data < scene->entities[b].geometry_data;
        });

        const auto instance_ptr = static_cast<InstanceData *>(
            ghi::map_frame_bound_buffer(scene->context->device, scene->context->instance_ssbo));

        u32 current_instance_count = 0;
        u32 first_instance = 0;
        const GeometryData *current_geometry = scene->entities[sorted_indices[0]].geometry_data;

        for (usize i = 0; i < sorted_indices.size(); ++i)
        {
          const auto &entity = scene->entities[sorted_indices[i]];

          if (entity.geometry_data != current_geometry || first_instance + current_instance_count >= MAX_INSTANCES)
          {
            ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
            ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
            ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);

            first_instance += current_instance_count;
            current_instance_count = 0;
            current_geometry = entity.geometry_data;
          }

          if (first_instance + current_instance_count >= MAX_INSTANCES)
            break; // Note: We silently drop instances above MAX_INSTANCES

          auto &instance_data = instance_ptr[first_instance + current_instance_count];
          instance_data.model_matrix = entity.transform_matrix;
          glm::mat3 nm = entity.normal_matrix;
          instance_data.normal_matrix_col0 = glm::vec4(nm[0], 0.0f);
          instance_data.normal_matrix_col1 = glm::vec4(nm[1], 0.0f);
          instance_data.normal_matrix_col2 = glm::vec4(nm[2], 0.0f);
          instance_data.material_index = static_cast<u32>(entity.material);

          current_instance_count++;
        }

        if (current_instance_count > 0)
        {
          ghi::cmd_bind_vertex_buffers(cmd, 0, {current_geometry->vertex_buffer}, {0});
          ghi::cmd_bind_index_buffer(cmd, current_geometry->index_buffer, 0, true);
          ghi::cmd_draw_indexed(cmd, current_geometry->index_count, current_instance_count, 0, 0, first_instance);
        }

        ghi::unmap_buffer(scene->context->device, scene->context->instance_ssbo);
      }
    }

    ghi::cmd_end_pipeline(cmd, scene->context->main_pass_pipeline);

    ghi::end_frame(scene->context->device);
  }

  auto get_surface_size(Context &context) -> Pair<u32, u32>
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
    ghi::set_clear_color(context->device, color.r, color.g, color.b, 1.0f);
  }

  auto set_view_matrix(Context &context, const glm::mat4 &view_matrix) -> void
  {
    context->per_frame_data.view = view_matrix;
  }

  auto set_projection_matrix(Context &context, const glm::mat4 &projection_matrix) -> void
  {
    ghi::wait_idle(context->device);

    context->per_scene_data.projection = projection_matrix;

    const auto ptr = ghi::map_buffer(context->device, context->global_ubo);
    memcpy(ptr, &context->per_scene_data, sizeof(PerSceneDataUBO));
    ghi::unmap_buffer(context->device, context->global_ubo);
  }

  auto set_light(Context &context, u32 index, const glm::vec3 &position, const glm::vec3 &ambient,
                 const glm::vec3 &diffuse, const glm::vec3 &specular) -> void
  {
    if (index >= 4)
      return;
    ghi::wait_idle(context->device);

    context->per_scene_data.lights[index].position = position;
    context->per_scene_data.lights[index].ambient = ambient;
    context->per_scene_data.lights[index].diffuse = diffuse;
    context->per_scene_data.lights[index].specular = specular;

    const auto ptr = ghi::map_buffer(context->device, context->global_ubo);
    memcpy(ptr, &context->per_scene_data, sizeof(PerSceneDataUBO));
    ghi::unmap_buffer(context->device, context->global_ubo);
  }

  auto set_light_count(Context &context, u32 count) -> void
  {
    if (count > 4)
      count = 4;
    ghi::wait_idle(context->device);

    context->per_scene_data.light_count = count;

    const auto ptr = ghi::map_buffer(context->device, context->global_ubo);
    memcpy(ptr, &context->per_scene_data, sizeof(PerSceneDataUBO));
    ghi::unmap_buffer(context->device, context->global_ubo);
  }

  auto create_geometry(Scene &scene, Span<const GeometryVertex> vertices, Span<const u32> indices) -> Result<Geometry>
  {
    AU_TRY_VAR(vertex_buffer,
               ghi::utils::create_device_local_buffer(scene->context->device, ghi::EBufferUsage::Vertex,
                                                      vertices.size_bytes(), vertices.data(), vertices.size_bytes()));
    AU_TRY_VAR(index_buffer,
               ghi::utils::create_device_local_buffer(scene->context->device, ghi::EBufferUsage::Index,
                                                      indices.size_bytes(), indices.data(), indices.size_bytes()));

    const auto result = GeometryData{vertex_buffer, index_buffer, static_cast<u32>(indices.size())};

    scene->geometries.push_back(result);

    return static_cast<Geometry>(scene->geometries.size() - 1);
  }

  auto create_texture_from_file(Scene &scene, const String &path, bool generate_mipmaps) -> Result<Texture>
  {
    if (scene->textures.size() >= MAX_TEXTURES)
      return fail("max texture count reached");

    AU_TRY_VAR(image, ghi::utils::create_image_from_file(scene->context->device, path.c_str(),
                                                         ghi::EFormat::R8G8B8A8Srgb, generate_mipmaps));
    const u32 index = static_cast<u32>(scene->textures.size());
    scene->textures.push_back(image);
    scene->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto get_quad_geometry(Scene &scene) -> Geometry
  {
    return scene->quad_geometry;
  }

  auto get_cube_geometry(Scene &scene) -> Geometry
  {
    return scene->cube_geometry;
  }

  auto get_sphere_geometry(Scene &scene) -> Geometry
  {
    return scene->sphere_geometry;
  }

  auto get_cylinder_geometry(Scene &scene) -> Geometry
  {
    return scene->cylinder_geometry;
  }

  auto create_texture(Scene &scene, u32 width, u32 height, Span<const u8> data, bool generate_mipmaps)
      -> Result<Texture>
  {
    if (scene->textures.size() >= MAX_TEXTURES)
      return fail("max texture count reached");

    AU_TRY_VAR(image, ghi::utils::create_image_from_rgba(scene->context->device, width, height, data.data(),
                                                         ghi::EFormat::R8G8B8A8Srgb, generate_mipmaps));
    const u32 index = static_cast<u32>(scene->textures.size());
    scene->textures.push_back(image);
    scene->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto create_material(Scene &scene, Texture diffuse, const Color &color) -> Result<Material>
  {
    if (scene->materials.size() >= MAX_MATERIALS)
      return fail("max material count reached");

    auto result = MaterialData();

    result.diffuse_index = static_cast<u32>(diffuse);
    result.diffuse_color = color.pack_to_u32();

    const u32 index = static_cast<u32>(scene->materials.size());
    scene->materials.push_back(result);
    scene->dirty_materials.push_back(index);

    return static_cast<Material>(index);
  }

  auto add_entity(Scene &scene, Geometry geometry, Material material) -> Result<Entity>
  {
    EntityData result;
    result.geometry_data = &scene->geometries[static_cast<usize>(geometry)];
    result.material = material;
    result.transform_matrix = glm::mat4(1.0f);
    result.normal_matrix = glm::mat3(1.0f);

    scene->entities.push_back(result);

    return static_cast<Entity>(scene->entities.size() - 1);
  }

  auto remove_entity(Scene &scene, Entity entity) -> void
  {
    const auto index = static_cast<usize>(entity);
    auto &entities = scene->entities;
    if (index < entities.size())
    {
      // Instead of swap-and-pop which invalidates handles, we just set geometry_data to nullptr
      // This is a simple sparse-array approach that preserves other entity indices.
      entities[index].geometry_data = nullptr;
    }
  }

  auto set_entity_transform(Scene &scene, Entity entity, const glm::mat4 &transform_matrix) -> void
  {
    const auto index = static_cast<usize>(entity);
    scene->entities[index].transform_matrix = transform_matrix;
    scene->entities[index].normal_matrix = glm::transpose(glm::inverse(glm::mat3(transform_matrix)));
  }
} // namespace iavis

namespace iavis
{
  const Vec<GeometryVertex> QUAD_VERTICES = {
      {{-1.0f, -1.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
      {{1.0f, -1.0f}, 1.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
      {{1.0f, 1.0f}, 1.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
      {{-1.0f, 1.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
  };

  const Vec<u32> QUAD_INDICES = {0, 1, 2, 0, 2, 3};

  const Vec<GeometryVertex> CUBE_VERTICES = {{{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
                                             {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
                                             {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
                                             {{0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 0.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 0.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
                                             {{0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{-0.5f, -0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{0.5f, -0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{0.5f, 0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 1.0f}};

  const Vec<u32> CUBE_INDICES = {0,  2,  1,  2,  0,  3,  4,  6,  5,  6,  4,  7,  8,  10, 9,  10, 8,  11,
                                 12, 14, 13, 14, 12, 15, 16, 18, 17, 18, 16, 19, 20, 22, 21, 22, 20, 23};

  void generate_cylinder(f32 radius, f32 height, u32 sector_count, Vec<GeometryVertex> &out_vertices,
                         Vec<u32> &out_indices)
  {
    out_vertices.clear();
    out_indices.clear();

    const f32 half_height = height / 2.0f;
    const f32 sector_step = 2.0f * glm::pi<f32>() / sector_count;

    for (u32 i = 0; i <= sector_count; ++i)
    {
      const f32 sector_angle = i * sector_step;
      const f32 x = radius * cos(sector_angle);
      const f32 z = radius * sin(sector_angle);
      const f32 u = static_cast<f32>(i) / sector_count;

      const f32 nx = cos(sector_angle);
      const f32 nz = sin(sector_angle);
      out_vertices.push_back({{x, -half_height, z}, u, {nx, 0.0f, nz}, 1.0f});
      out_vertices.push_back({{x, half_height, z}, u, {nx, 0.0f, nz}, 0.0f});
    }

    for (u32 i = 0; i < sector_count; ++i)
    {
      u32 k1 = i * 2;
      u32 k2 = k1 + 1;
      u32 k3 = k1 + 2;
      u32 k4 = k1 + 3;

      out_indices.push_back(k1);
      out_indices.push_back(k3);
      out_indices.push_back(k2);
      out_indices.push_back(k3);
      out_indices.push_back(k4);
      out_indices.push_back(k2);
    }
  }

  void generate_sphere(f32 radius, u32 sector_count, u32 stack_count, Vec<GeometryVertex> &out_vertices,
                       Vec<u32> &out_indices)
  {
    out_vertices.clear();
    out_indices.clear();

    const f32 sector_step = 2.0f * glm::pi<f32>() / sector_count;
    const f32 stack_step = glm::pi<f32>() / stack_count;

    for (u32 i = 0; i <= stack_count; ++i)
    {
      const f32 stack_angle = glm::pi<f32>() / 2.0f - i * stack_step;
      const f32 xy = radius * cos(stack_angle);
      const f32 y = radius * sin(stack_angle);

      for (u32 j = 0; j <= sector_count; ++j)
      {
        const f32 sector_angle = j * sector_step;
        const f32 x = xy * cos(sector_angle);
        const f32 z = xy * sin(sector_angle);
        const f32 u = static_cast<f32>(j) / sector_count;
        const f32 v = static_cast<f32>(i) / stack_count;
        const f32 nx = x / radius;
        const f32 ny = y / radius;
        const f32 nz = z / radius;
        out_vertices.push_back({{x, y, z}, u, {nx, ny, nz}, 1.0f - v});
      }
    }

    for (u32 i = 0; i < stack_count; ++i)
    {
      u32 k1 = i * (sector_count + 1);
      u32 k2 = k1 + sector_count + 1;

      for (u32 j = 0; j < sector_count; ++j, ++k1, ++k2)
      {
        if (i != 0)
        {
          out_indices.push_back(k1);
          out_indices.push_back(k2);
          out_indices.push_back(k1 + 1);
        }
        if (i != (stack_count - 1))
        {
          out_indices.push_back(k1 + 1);
          out_indices.push_back(k2);
          out_indices.push_back(k2 + 1);
        }
      }
    }
  }

  auto create_default_geometries(Scene &scene) -> Result<void>
  {
    AU_TRY_VAR(quad_geometry, create_geometry(scene, QUAD_VERTICES, QUAD_INDICES));
    scene->quad_geometry = quad_geometry;
    AU_TRY_VAR(cube_geometry, create_geometry(scene, CUBE_VERTICES, CUBE_INDICES));
    scene->cube_geometry = cube_geometry;
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_sphere(1.0f, 16, 16, vertices, indices);
      AU_TRY_VAR(sphere_geometry, create_geometry(scene, vertices, indices));
      scene->sphere_geometry = sphere_geometry;
    }
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_cylinder(1.0f, 1.0f, 16, vertices, indices);
      AU_TRY_VAR(cylinder_geometry, create_geometry(scene, vertices, indices));
      scene->cylinder_geometry = cylinder_geometry;
    }

    return {};
  }

  auto create_default_textures_and_materials(Scene &scene) -> Result<void>
  {
    scene->textures.push_back(ghi::utils::get_default_image());
    scene->dirty_textures.push_back(0);

    u8 black_pixel[4] = {0, 0, 0, 255};
    AU_TRY_VAR(blank_image, ghi::utils::create_image_from_rgba(scene->context->device, 1, 1, black_pixel));
    scene->textures.push_back(blank_image);
    scene->dirty_textures.push_back(1);

    scene->materials.push_back(MaterialData());
    scene->dirty_materials.push_back(0);

    MaterialData blank_material{};
    blank_material.diffuse_index = 1;
    blank_material.diffuse_color = Color::black().pack_to_u32();
    scene->materials.push_back(blank_material);
    scene->dirty_materials.push_back(1);

    return {};
  }
} // namespace iavis

namespace iavis
{
  static constexpr const char *MAIN_PASS_VERTEX_SHADER = R"(
#version 450

layout(location = 0) in vec4 in_position_u;
layout(location = 1) in vec4 in_normal_v;

layout(location = 0) out vec3 out_frag_pos;
layout(location = 1) out vec3 out_normal;
layout(location = 2) out vec2 out_uv;
layout(location = 3) out flat uint out_material_index;
layout(location = 4) out vec3 out_view_pos;

struct LightData {
    vec3 position;
    float _pad0;
    vec3 ambient;
    float _pad1;
    vec3 diffuse;
    float _pad2;
    vec3 specular;
    float _pad3;
};

layout(set = 0, binding = 0) uniform PerSceneDataUBO_T {
    mat4 projection;
    LightData lights[4];
    uint light_count;
    uint _pad[3];
} per_scene_data;

layout(set = 1, binding = 0) uniform PerFrameUBO_T {
    mat4 view;
} per_frame_data;

struct InstanceData {
    mat4 model_matrix;
    vec4 normal_matrix_col0;
    vec4 normal_matrix_col1;
    vec4 normal_matrix_col2;
    uint material_index;
    uint _pad0[3];
};

layout(set = 1, binding = 1) readonly buffer InstanceDataBuffer {
    InstanceData instances[];
};

void main() {
   InstanceData context = instances[gl_InstanceIndex];
   vec4 world_pos = context.model_matrix * vec4(in_position_u.xyz, 1.0);
   out_frag_pos = world_pos.xyz;
   mat3 normal_matrix = mat3(context.normal_matrix_col0.xyz, context.normal_matrix_col1.xyz, context.normal_matrix_col2.xyz);
   out_normal = normal_matrix * in_normal_v.xyz;
   out_uv = vec2(in_position_u.w, in_normal_v.w);
   out_material_index = context.material_index;
   out_view_pos = (inverse(per_frame_data.view) * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
   gl_Position = per_scene_data.projection * per_frame_data.view * world_pos;
}
)";

  static constexpr const char *MAIN_PASS_FRAGMENT_SHADER = R"(
#version 450
#extension GL_EXT_nonuniform_qualifier : enable

layout(location = 0) in vec3 in_frag_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in flat uint in_material_index;
layout(location = 4) in vec3 in_view_pos;

layout(location = 0) out vec4 out_color;

struct Material {
    uint diffuse_index;
    uint specular_index;
    uint ambient_color;
    uint diffuse_color;
    uint specular_color;
    float shininess;
};

struct LightData {
    vec3 position;
    float _pad0;
    vec3 ambient;
    float _pad1;
    vec3 diffuse;
    float _pad2;
    vec3 specular;
    float _pad3;
};

layout(set = 0, binding = 0) uniform PerSceneDataUBO_T {
    mat4 projection;
    LightData lights[4];
    uint light_count;
    uint _pad[3];
} per_scene_data;

layout(set = 0, binding = 1) uniform sampler2D global_textures[];

layout(set = 0, binding = 2) readonly buffer MaterialStorageBuffer {
    Material materials[];
};

vec3 unpack_color(uint packed) {
    return vec3(
        float((packed >> 16) & 0xFF) / 255.0,
        float((packed >> 8) & 0xFF) / 255.0,
        float(packed & 0xFF) / 255.0
    );
}

void main() {
    vec4 tex_color = texture(global_textures[nonuniformEXT(materials[in_material_index].diffuse_index)], in_uv);
    vec3 base_color = unpack_color(materials[in_material_index].diffuse_color) * tex_color.rgb;
    
    vec3 normal = normalize(in_normal);
    vec3 view_dir = normalize(in_view_pos - in_frag_pos);
    
    vec3 final_color = vec3(0.0);
    float shininess = materials[in_material_index].shininess > 0.0 ? materials[in_material_index].shininess : 32.0;
    vec3 spec_color = unpack_color(materials[in_material_index].specular_color);
    if (spec_color.x == 0.0 && spec_color.y == 0.0 && spec_color.z == 0.0) spec_color = vec3(1.0); // Default to white specular if not set
    
    if (per_scene_data.light_count == 0) {
        final_color = base_color;
    } else {
        for (uint i = 0; i < per_scene_data.light_count; ++i) {
            LightData light = per_scene_data.lights[i];
            
            // Ambient
            vec3 ambient = light.ambient * base_color;
            
            // Diffuse
            vec3 light_dir = normalize(light.position - in_frag_pos);
            float diff = max(dot(normal, light_dir), 0.0);
            vec3 diffuse = light.diffuse * diff * base_color;
            
            // Specular
            vec3 halfway_dir = normalize(light_dir + view_dir);
            float spec = pow(max(dot(normal, halfway_dir), 0.0), shininess);
            vec3 specular = light.specular * spec * spec_color;
            
            final_color += ambient + diffuse + specular;
        }
    }
    
    out_color = vec4(final_color, tex_color.a);
}
)";

  auto create_pipelines(Context &context) -> Result<void>
  {
    AU_TRY_DISCARD(ghi::create_buffers(context->device,
                                       {
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(PerSceneDataUBO),
                                               .usage = ghi::EBufferUsage::StaticUniform,
                                               .cpu_visible = true,
                                           },
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(PerFrameUBO),
                                               .usage = ghi::EBufferUsage::FrameBoundUniform,
                                               .cpu_visible = true,
                                           },
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(InstanceData) * MAX_INSTANCES,
                                               .usage = ghi::EBufferUsage::FrameBoundStorage,
                                               .cpu_visible = true,
                                           },
                                       },
                                       {&context->global_ubo, &context->per_frame_ubo, &context->instance_ssbo}));

    AU_TRY_DISCARD(ghi::create_binding_layouts(
        context->device,
        {
            {
                ghi::BindingLayoutEntry{
                    .binding = 0,
                    .count = 1,
                    .visibility = static_cast<ghi::EShaderStage>(static_cast<u32>(ghi::EShaderStage::Vertex) |
                                                                 static_cast<u32>(ghi::EShaderStage::Fragment)),
                    .type = ghi::EDescriptorType::UniformBuffer,
                },
                ghi::BindingLayoutEntry{
                    .binding = 1,
                    .count = MAX_TEXTURES,
                    .visibility = ghi::EShaderStage::Fragment,
                    .type = ghi::EDescriptorType::CombinedImageSampler,
                },
                ghi::BindingLayoutEntry{
                    .binding = 2,
                    .count = 1,
                    .visibility = ghi::EShaderStage::Fragment,
                    .type = ghi::EDescriptorType::StorageBuffer,
                },
            },
            {
                ghi::BindingLayoutEntry{
                    .binding = 0,
                    .count = 1,
                    .visibility = static_cast<ghi::EShaderStage>(static_cast<u32>(ghi::EShaderStage::Vertex) |
                                                                 static_cast<u32>(ghi::EShaderStage::Fragment)),
                    .type = ghi::EDescriptorType::UniformBuffer,
                },
                ghi::BindingLayoutEntry{
                    .binding = 1,
                    .count = 1,
                    .visibility = ghi::EShaderStage::Vertex,
                    .type = ghi::EDescriptorType::StorageBuffer,
                },
            },
        },
        {&context->global_ubo_layout, &context->per_frame_ubo_layout}));

    AU_TRY_DISCARD(ghi::create_descriptor_tables(context->device, true, context->per_frame_ubo_layout,
                                                 {&context->per_frame_descriptor_table}));

    AU_TRY_VAR(main_pass_vertex_shader, ghi::utils::create_shader_from_glsl(context->device, MAIN_PASS_VERTEX_SHADER,
                                                                            ghi::EShaderStage::Vertex));
    AU_TRY_VAR(main_pass_fragment_shader, ghi::utils::create_shader_from_glsl(
                                              context->device, MAIN_PASS_FRAGMENT_SHADER, ghi::EShaderStage::Fragment));

    AU_TRY_VAR(main_pass_pipeline,
               ghi::create_graphics_pipeline(
                   context->device,
                   {
                       .vertex_shader = main_pass_vertex_shader,
                       .fragment_shader = main_pass_fragment_shader,

                       .cull_mode = ghi::ECullMode::Back,

                       .binding_layouts = {context->global_ubo_layout, context->per_frame_ubo_layout},
                       .vertex_bindings =
                           {
                               {
                                   .binding = 0,
                                   .stride = sizeof(GeometryVertex),
                                   .input_rate = ghi::EInputRate::Vertex,
                               },
                           },
                       .vertex_attributes =
                           {
                               {.location = 0, .binding = 0, .format = ghi::EFormat::R32G32B32A32Float, .offset = 0},
                               {.location = 1,
                                .binding = 0,
                                .format = ghi::EFormat::R32G32B32A32Float,
                                .offset = sizeof(glm::vec4)},
                           },
                   }));
    context->main_pass_pipeline = main_pass_pipeline;

    ghi::destroy_shaders(context->device, {main_pass_vertex_shader, main_pass_fragment_shader});

    ghi::update_descriptor_tables(context->device, {
                                                       {
                                                           .table = context->per_frame_descriptor_table,
                                                           .binding = 0,
                                                           .array_element = 0,

                                                           .buffer = context->per_frame_ubo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
                                                       },
                                                       {
                                                           .table = context->per_frame_descriptor_table,
                                                           .binding = 1,
                                                           .array_element = 0,

                                                           .buffer = context->instance_ssbo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
                                                       },
                                                   });

    return {};
  }
} // namespace iavis