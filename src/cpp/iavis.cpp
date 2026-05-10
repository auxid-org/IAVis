// IAVis: IA Real-Time Visualization Library
// Copyright (C) 2026 IAS (ias@iasoft.dev)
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
  auto create_pipelines(Instance instance) -> Result<void>;
  auto create_default_geometries(Instance instance) -> Result<void>;
  auto create_default_textures_and_materials(Instance instance) -> Result<void>;

  auto update_resources(Instance instance) -> void;

  auto create_instance(const InstanceCreateInfo &create_info) -> Result<Instance>
  {
    const auto instance = new InstanceData();

    instance->device = AU_TRY(ghi::create_device({
        .app_name = "IAVis",
        .validation_enabled = create_info.debug_mode,
        .surface_width = create_info.surface_width,
        .surface_height = create_info.surface_height,
        .surface_creation_callback = create_info.surface_creation_callback,
        .surface_creation_callback_user_data = create_info.surface_creation_callback_user_data,
    }));

    AU_TRY_DISCARD(ghi::utils::initialize(instance->device));

    const auto result = reinterpret_cast<Instance>(instance);

    AU_TRY_DISCARD(create_pipelines(result));
    AU_TRY_DISCARD(create_default_geometries(result));
    AU_TRY_DISCARD(create_default_textures_and_materials(result));

    set_projection_matrix(result, glm::mat4(1.0f));
    set_view_matrix(result, glm::mat4(1.0f));

    return result;
  }

  auto destroy_instance(Instance instance) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    ghi::wait_idle(instance_data->device);

    for (const auto &image : instance_data->textures)
    {
      if (image == ghi::utils::get_default_image())
        continue;

      ghi::destroy_images(instance_data->device, {image});
    }
    instance_data->textures.clear();

    instance_data->materials.clear();

    for (const auto &geometry : instance_data->geometries)
      ghi::destroy_buffers(instance_data->device, {geometry.vertex_buffer, geometry.index_buffer});
    instance_data->geometries.clear();

    ghi::destroy_pipeline(instance_data->device, instance_data->main_pass_pipeline);

    ghi::destroy_binding_layouts(instance_data->device,
                                 {instance_data->global_ubo_layout, instance_data->per_frame_ubo_layout});
    ghi::destroy_buffers(instance_data->device,
                         {instance_data->global_ubo, instance_data->per_frame_ubo, instance_data->material_ssbo});

    ghi::utils::shutdown(instance_data->device);

    ghi::destroy_device(instance_data->device);

    delete instance_data;
  }

  auto update_resources(Instance instance) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    if AU_UNLIKELY (!instance_data->dirty_textures.empty())
    {
      Vec<ghi::DescriptorUpdate> updates;
      for (const auto index : instance_data->dirty_textures)
      {
        updates.push_back({
            .table = instance_data->global_descriptor_table,
            .binding = 1,
            .array_element = index,

            .image = instance_data->textures[index],
            .sampler = ghi::utils::get_default_sampler(),
        });
      }

      ghi::update_descriptor_tables(instance_data->device, updates);

      instance_data->dirty_textures.clear();
    }

    if AU_UNLIKELY (!instance_data->dirty_materials.empty())
    {
      const auto ptr =
          static_cast<MaterialData *>(ghi::map_buffer(instance_data->device, instance_data->material_ssbo));

      for (const auto index : instance_data->dirty_materials)
      {
        memcpy(ptr + index, &instance_data->materials[index], sizeof(MaterialData));
      }

      ghi::unmap_buffer(instance_data->device, instance_data->material_ssbo);

      instance_data->dirty_materials.clear();
    }
  }

  auto update_instance(Instance instance) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    update_resources(instance);

    MainPassPushConstantData pc{
        .model_matrix = glm::mat4(1.0f),
    };

    const auto cmd = ghi::begin_frame(instance_data->device);

    const auto ptr = ghi::map_frame_bound_buffer(instance_data->device, instance_data->per_frame_ubo);
    memcpy(ptr, &instance_data->per_frame_data, sizeof(PerFrameUBO));
    ghi::unmap_buffer(instance_data->device, instance_data->per_frame_ubo);

    u32 w, h;
    ghi::get_swapchain_extent(instance_data->device, w, h);
    ghi::cmd_set_viewport(cmd, 0, 0, w, h);
    ghi::cmd_set_scissor(cmd, 0, 0, w, h);

    ghi::cmd_begin_pipeline(cmd, instance_data->main_pass_pipeline);

    ghi::cmd_bind_descriptor_table(cmd, 0, instance_data->main_pass_pipeline, instance_data->global_descriptor_table,
                                   {});
    ghi::cmd_bind_frame_bound_descriptor_table(cmd, 1, instance_data->main_pass_pipeline,
                                               instance_data->per_frame_descriptor_table);

    for (const auto &entity : instance_data->entities)
    {
      pc.model_matrix = entity->transform_matrix;
      glm::mat3 nm = glm::transpose(glm::inverse(glm::mat3(entity->transform_matrix)));
      pc.normal_matrix_col0 = nm[0];
      pc.normal_matrix_col1 = nm[1];
      pc.normal_matrix_col2 = nm[2];
      pc.material_index = static_cast<u32>(entity->material);
      ghi::cmd_push_constants(cmd, instance_data->main_pass_pipeline, 0, sizeof(pc), &pc);

      const auto &geom = *entity->geometry_data;
      ghi::cmd_bind_vertex_buffers(cmd, 0, {geom.vertex_buffer}, {0});
      ghi::cmd_bind_index_buffer(cmd, geom.index_buffer, 0, true);
      ghi::cmd_draw_indexed(cmd, geom.index_count, 1, 0, 0, 0);
    }

    ghi::cmd_end_pipeline(cmd, instance_data->main_pass_pipeline);

    ghi::end_frame(instance_data->device);
  }

  auto get_surface_size(Instance instance) -> Pair<u32, u32>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    u32 w, h;
    ghi::get_swapchain_extent(instance_data->device, w, h);

    return Pair<u32, u32>{w, h};
  }

  auto set_surface_size(Instance instance, u32 width, u32 height) -> Result<void>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    return ghi::resize_swapchain(instance_data->device, width, height);
  }

  auto set_background_color(Instance instance, const Color &color) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    ghi::set_clear_color(instance_data->device, color.r, color.g, color.b, 1.0f);
  }

  auto set_view_matrix(Instance instance, const glm::mat4 &view_matrix) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    instance_data->per_frame_data.view = view_matrix;
  }

  auto set_projection_matrix(Instance instance, const glm::mat4 &projection_matrix) -> void
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    instance_data->global_data.projection = projection_matrix;

    const auto ptr = ghi::map_buffer(instance_data->device, instance_data->global_ubo);
    memcpy(ptr, &instance_data->global_data, sizeof(GlobalDataUBO));
    ghi::unmap_buffer(instance_data->device, instance_data->global_ubo);
  }

  auto create_geometry(Instance instance, Span<const GeometryVertex> vertices, Span<const u32> indices)
      -> Result<Geometry>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    const auto vertex_buffer =
        AU_TRY(ghi::utils::create_device_local_buffer(instance_data->device, ghi::EBufferUsage::Vertex,
                                                      vertices.size_bytes(), vertices.data(), vertices.size_bytes()));
    const auto index_buffer = AU_TRY(ghi::utils::create_device_local_buffer(
        instance_data->device, ghi::EBufferUsage::Index, indices.size_bytes(), indices.data(), indices.size_bytes()));

    const auto result = GeometryData{vertex_buffer, index_buffer, static_cast<u32>(indices.size())};

    instance_data->geometries.push_back(result);

    return static_cast<Geometry>(instance_data->geometries.size() - 1);
  }

  auto create_texture_from_file(Instance instance, const String &path) -> Result<Texture>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    if (instance_data->textures.size() >= MAX_TEXTURES)
      return fail("max texture count reached");

    const auto image = AU_TRY(ghi::utils::create_image_from_file(instance_data->device, path.c_str()));
    const u32 index = static_cast<u32>(instance_data->textures.size());
    instance_data->textures.push_back(image);
    instance_data->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto get_quad_geometry(Instance instance) -> Geometry
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    return instance_data->quad_geometry;
  }

  auto get_cube_geometry(Instance instance) -> Geometry
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    return instance_data->cube_geometry;
  }

  auto get_sphere_geometry(Instance instance) -> Geometry
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    return instance_data->sphere_geometry;
  }

  auto get_cylinder_geometry(Instance instance) -> Geometry
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    return instance_data->cylinder_geometry;
  }

  auto create_texture(Instance instance, u32 width, u32 height, Span<const u8> data) -> Result<Texture>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    if (instance_data->textures.size() >= MAX_TEXTURES)
      return fail("max texture count reached");

    const auto image = AU_TRY(ghi::utils::create_image_from_rgba(instance_data->device, width, height, data.data()));
    const u32 index = static_cast<u32>(instance_data->textures.size());
    instance_data->textures.push_back(image);
    instance_data->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto create_material(Instance instance, Texture diffuse, const Color &color) -> Result<Material>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);
    if (instance_data->materials.size() >= MAX_MATERIALS)
      return fail("max material count reached");

    auto result = MaterialData();

    result.diffuse_texture = static_cast<u32>(diffuse);
    result.diffuse_color = color.pack_to_u32();

    const u32 index = static_cast<u32>(instance_data->materials.size());
    instance_data->materials.push_back(result);
    instance_data->dirty_materials.push_back(index);

    return static_cast<Material>(index);
  }

  auto add_entity(Instance instance, Geometry geometry, Material material) -> Result<Entity>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    const auto result = new EntityData();

    result->geometry_data = &instance_data->geometries[static_cast<usize>(geometry)];
    result->material = material;

    reinterpret_cast<InstanceData *>(instance)->entities.push_back(result);

    return reinterpret_cast<Entity>(result);
  }

  auto remove_entity(Instance instance, Entity entity) -> void
  {
    AU_UNUSED(instance);
    const auto entity_data = reinterpret_cast<EntityData *>(entity);
    auto &entities = reinterpret_cast<InstanceData *>(instance)->entities;
    for (size_t i = 0; i < entities.size(); ++i)
    {
      if (entities[i] == entity_data)
      {
        entities[i] = entities.back();
        entities.pop_back();
        break;
      }
    }
    delete entity_data;
  }

  auto set_entity_transform(Instance instance, Entity entity, const glm::mat4 &transform_matrix) -> void
  {
    AU_UNUSED(instance);
    const auto entity_data = reinterpret_cast<EntityData *>(entity);
    entity_data->transform_matrix = transform_matrix;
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

  const Vec<GeometryVertex> CUBE_VERTICES = {
      {{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f},  {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
      {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 1.0f},    {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
      {{0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 0.0f},  {{-0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 0.0f},
      {{-0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 1.0f},  {{0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
      {{-0.5f, -0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 0.0f}, {{-0.5f, -0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 0.0f},
      {{-0.5f, 0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},   {{-0.5f, 0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},
      {{0.5f, -0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 0.0f},   {{0.5f, -0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 0.0f},
      {{0.5f, 0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 1.0f},   {{0.5f, 0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 1.0f},
      {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 0.0f},   {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 0.0f},
      {{0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 1.0f},   {{-0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 1.0f},
      {{-0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0.0f}, {{0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 0.0f},
      {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 1.0f},   {{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 1.0f}};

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

  auto create_default_geometries(Instance instance) -> Result<void>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    instance_data->quad_geometry = AU_TRY(create_geometry(instance, QUAD_VERTICES, QUAD_INDICES));
    instance_data->cube_geometry = AU_TRY(create_geometry(instance, CUBE_VERTICES, CUBE_INDICES));
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_sphere(1.0f, 16, 16, vertices, indices);
      instance_data->sphere_geometry = AU_TRY(create_geometry(instance, vertices, indices));
    }
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_cylinder(1.0f, 1.0f, 16, vertices, indices);
      instance_data->cylinder_geometry = AU_TRY(create_geometry(instance, vertices, indices));
    }

    return {};
  }

  auto create_default_textures_and_materials(Instance instance) -> Result<void>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    instance_data->textures.push_back(ghi::utils::get_default_image());
    instance_data->dirty_textures.push_back(0);

    u8 black_pixel[4] = {0, 0, 0, 255};
    const auto blank_image = AU_TRY(ghi::utils::create_image_from_rgba(instance_data->device, 1, 1, black_pixel));
    instance_data->textures.push_back(blank_image);
    instance_data->dirty_textures.push_back(1);

    instance_data->materials.push_back(MaterialData());
    instance_data->dirty_materials.push_back(0);

    MaterialData blank_material{};
    blank_material.diffuse_texture = 1;
    blank_material.diffuse_color = Color::black().pack_to_u32();
    instance_data->materials.push_back(blank_material);
    instance_data->dirty_materials.push_back(1);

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

layout(set = 0, binding = 0) uniform GlobalDataUBO_T {
    mat4 projection;
} global_data;

layout(set = 1, binding = 0) uniform PerFrameUBO_T {
    mat4 view;
} per_frame_data;

layout(push_constant, std430) uniform PushConstants {
    mat4 model_matrix;
    mat3 normal_matrix;
    uint material_index;
} pc;

void main() {
   vec4 world_pos = pc.model_matrix * vec4(in_position_u.xyz, 1.0);
   out_frag_pos = world_pos.xyz;
   out_normal = pc.normal_matrix * in_normal_v.xyz;
   out_uv = vec2(in_position_u.w, in_normal_v.w);
   gl_Position = global_data.projection * per_frame_data.view * world_pos;
}
)";

  static constexpr const char *MAIN_PASS_FRAGMENT_SHADER = R"(
#version 450
#extension GL_EXT_nonuniform_qualifier : enable

layout(location = 0) in vec3 in_frag_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

struct Material {
    uint diffuse_index;
    uint specular_index;
    uint ambient_color;
    uint diffuse_color;
    uint specular_color;
    float shininess;
};

//layout(set = 2, binding = 0) uniform LightUBO {
//    vec3 position;
//    float _pad0;
//    vec3 ambient;
//    float _pad1;
//    vec3 diffuse;
//    float _pad2;
//    vec3 specular;
//    float _pad3;
//} light;

layout(set = 0, binding = 1) uniform sampler2D global_textures[];

layout(set = 0, binding = 2) readonly buffer MaterialStorageBuffer {
    Material materials[];
};

layout(push_constant, std430) uniform PushConstants {
    mat4 model_matrix;
    mat3 normal_matrix;
    uint material_index;
} pc;

vec3 unpack_color(uint packed) {
    return vec3(
        float((packed >> 16) & 0xFF) / 255.0,
        float((packed >> 8) & 0xFF) / 255.0,
        float(packed & 0xFF) / 255.0
    );
}

void main() {
    out_color = texture(global_textures[materials[pc.material_index].diffuse_index], in_uv);
}
)";

  auto create_pipelines(Instance instance) -> Result<void>
  {
    const auto instance_data = reinterpret_cast<InstanceData *>(instance);

    AU_TRY_DISCARD(ghi::create_buffers(
        instance_data->device,
        {
            ghi::BufferDesc{
                .size_bytes = sizeof(GlobalDataUBO),
                .usage = ghi::EBufferUsage::StaticUniform,
                .cpu_visible = true,
            },
            ghi::BufferDesc{
                .size_bytes = sizeof(PerFrameUBO),
                .usage = ghi::EBufferUsage::FrameBoundUniform,
                .cpu_visible = true,
            },
            ghi::BufferDesc{
                .size_bytes = sizeof(MaterialData) * MAX_MATERIALS,
                .usage = ghi::EBufferUsage::StaticStorage,
                .cpu_visible = true,
            },
        },
        {&instance_data->global_ubo, &instance_data->per_frame_ubo, &instance_data->material_ssbo}));

    AU_TRY_DISCARD(
        ghi::create_binding_layouts(instance_data->device,
                                    {
                                        {
                                            ghi::BindingLayoutEntry{
                                                .binding = 0,
                                                .count = 1,
                                                .visibility = ghi::EShaderStage::Vertex,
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
                                                .visibility = ghi::EShaderStage::Vertex,
                                                .type = ghi::EDescriptorType::UniformBuffer,
                                            },
                                        },
                                    },
                                    {&instance_data->global_ubo_layout, &instance_data->per_frame_ubo_layout}));

    AU_TRY_DISCARD(ghi::create_descriptor_tables(instance_data->device, false, instance_data->global_ubo_layout,
                                                 {&instance_data->global_descriptor_table}));
    AU_TRY_DISCARD(ghi::create_descriptor_tables(instance_data->device, true, instance_data->per_frame_ubo_layout,
                                                 {&instance_data->per_frame_descriptor_table}));

    const auto main_pass_vertex_shader = AU_TRY(
        ghi::utils::create_shader_from_glsl(instance_data->device, MAIN_PASS_VERTEX_SHADER, ghi::EShaderStage::Vertex));
    const auto main_pass_fragment_shader = AU_TRY(ghi::utils::create_shader_from_glsl(
        instance_data->device, MAIN_PASS_FRAGMENT_SHADER, ghi::EShaderStage::Fragment));

    instance_data->main_pass_pipeline = AU_TRY(ghi::create_graphics_pipeline(
        instance_data->device,
        {
            .vertex_shader = main_pass_vertex_shader,
            .fragment_shader = main_pass_fragment_shader,

            .cull_mode = ghi::ECullMode::Back,

            .binding_layouts = {instance_data->global_ubo_layout, instance_data->per_frame_ubo_layout},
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
            .push_constant_ranges =
                {
                    {
                        .offset = 0,
                        .size = sizeof(MainPassPushConstantData),
                        .stages = static_cast<ghi::EShaderStage>(static_cast<u32>(ghi::EShaderStage::Vertex) |
                                                                 static_cast<u32>(ghi::EShaderStage::Fragment)),
                    },
                },
        }));

    ghi::destroy_shaders(instance_data->device, {main_pass_vertex_shader, main_pass_fragment_shader});

    ghi::update_descriptor_tables(instance_data->device, {
                                                             {
                                                                 .table = instance_data->global_descriptor_table,
                                                                 .binding = 0,
                                                                 .array_element = 0,

                                                                 .buffer = instance_data->global_ubo,
                                                                 .buffer_offset = 0,
                                                                 .buffer_range = 0,
                                                             },
                                                             {
                                                                 .table = instance_data->global_descriptor_table,
                                                                 .binding = 2,
                                                                 .array_element = 0,

                                                                 .buffer = instance_data->material_ssbo,
                                                                 .buffer_offset = 0,
                                                                 .buffer_range = 0,
                                                             },
                                                             {
                                                                 .table = instance_data->per_frame_descriptor_table,
                                                                 .binding = 0,
                                                                 .array_element = 0,

                                                                 .buffer = instance_data->per_frame_ubo,
                                                                 .buffer_offset = 0,
                                                                 .buffer_range = 0,
                                                             },
                                                         });

    return {};
  }
} // namespace iavis