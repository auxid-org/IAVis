// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file iavis-internal.cppm
 * @brief Opaque context/scene handles and internal GPU state (implementation details hidden from the public index).
 * @module iavis.internal
 */

module;

#include <cstring>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

export module iavis.internal;

import auxid;
export import iaghi;
export import iaghi.utils;
import iavis.definitions;

export namespace iavis
{
  using namespace au;

  /** @cond INTERNAL */

  constexpr u32 MAX_TEXTURES = 1000;
  constexpr u32 MAX_MATERIALS = 1000;
  constexpr u32 MAX_INSTANCES = 100000;

  struct GeometryData
  {
    ghi::Buffer vertex_buffer;
    ghi::Buffer index_buffer;
    u32 index_count;
  };

  struct MaterialData
  {
    u32 diffuse_index{};
    u32 specular_index{};
    u32 ambient_color{};
    u32 diffuse_color{};
    u32 specular_color{};
    f32 shininess{};
  };

  struct LightData
  {
    glm::vec3 position;
    f32 _pad0;
    glm::vec3 ambient;
    f32 _pad1;
    glm::vec3 diffuse;
    f32 _pad2;
    glm::vec3 specular;
    f32 _pad3;
  };

  struct EntityData
  {
    const GeometryData *geometry_data{nullptr};
    Material material;
    glm::mat4 transform_matrix{1.0f};
    glm::mat3 normal_matrix{1.0f};
  };

  struct InstanceData
  {
    glm::mat4 model_matrix;
    glm::vec4 normal_matrix_col0;
    glm::vec4 normal_matrix_col1;
    glm::vec4 normal_matrix_col2;
    u32 material_index;
    u32 _pad0[3];
  };

  struct MainPassPushConstantData
  {
    glm::mat4 model_matrix;
    glm::vec3 normal_matrix_col0;
    f32 _pad0;
    glm::vec3 normal_matrix_col1;
    f32 _pad1;
    glm::vec3 normal_matrix_col2;
    f32 _pad2;
    u32 material_index;
  };

  struct PerFrameUBO
  {
    glm::mat4 view;
    glm::mat4 projection;
    glm::mat4 light_space_matrix;
    LightData lights[4];
    u32 light_count;
    u32 shadow_mapping_enabled;
    f32 shadow_bias;
    u32 _pad[1];
  };

  struct Context_T
  {
    ghi::Device device;

    u32 max_textures;
    u32 max_materials;
    u32 max_instances;

    PerFrameUBO per_frame_data;

    ghi::Buffer per_frame_ubo;
    ghi::Buffer instance_ssbo;
    ghi::BindingLayout global_ubo_layout;
    ghi::BindingLayout per_frame_ubo_layout;
    ghi::BindingLayout texture_layout{nullptr}; // WebGPU only: one texture + sampler per bind group
    ghi::DescriptorTable per_frame_descriptor_table;

    ghi::Pipeline main_pass_pipeline;
    ghi::Pipeline shadow_pass_pipeline;
    ghi::Image shadow_map;
    ghi::Image shadow_dummy_color;
    ghi::Sampler shadow_sampler;
    bool shadow_map_needs_init{true};
    f32 clear_color[4]{0.0f, 0.0f, 0.0f, 1.0f};
  };

  struct Scene_T
  {
    Context_T *context;

    Geometry quad_geometry;
    Geometry cube_geometry;
    Geometry sphere_geometry;
    Geometry cylinder_geometry;

    ghi::Buffer material_ssbo;
    ghi::DescriptorTable global_descriptor_table;

    Texture blank_texture{};

    Vec<ghi::Image> textures;
    Vec<ghi::DescriptorTable> texture_tables; // WebGPU only: parallel to `textures`
    Vec<MaterialData> materials;
    Vec<GeometryData> geometries;
    Vec<EntityData> entities;

    Vec<u32> free_textures;
    Vec<u32> free_materials;
    Vec<u32> free_geometries;
    Vec<u32> free_entities;

    bool entities_dirty{true};
    Vec<usize> sorted_entities;

    Vec<u32> dirty_textures;
    Vec<u32> dirty_materials;
  };

  struct ContextDeleter
  {
    mutable au::memory::HeapAllocator alloc{};

    void operator()(Context_T *context) const noexcept;
  };

  struct SceneDeleter
  {
    mutable au::memory::HeapAllocator alloc{};

    void operator()(Scene_T *scene) const noexcept;
  };

  /** @endcond */

  /**
   * @brief Opaque owning handle for a rendering context (Vulkan device, pipelines, per-frame state).
   */
  using Context = au::Box<Context_T, ContextDeleter>;

  /**
   * @brief Opaque owning handle for a scene (geometries, materials, textures, entities).
   */
  using Scene = au::Box<Scene_T, SceneDeleter>;

  /** @cond INTERNAL */

  inline auto ContextDeleter::operator()(Context_T *context) const noexcept -> void
  {
    if (!context)
      return;

    ghi::wait_idle(context->device);

    ghi::destroy_pipeline(context->device, context->main_pass_pipeline);
    ghi::destroy_pipeline(context->device, context->shadow_pass_pipeline);

    if (context->shadow_map)
    {
      const ghi::Image images[] = {context->shadow_map};
      ghi::destroy_images(context->device, images);
    }
    if (context->shadow_dummy_color)
    {
      const ghi::Image images[] = {context->shadow_dummy_color};
      ghi::destroy_images(context->device, images);
    }
    if (context->shadow_sampler)
    {
      const ghi::Sampler samplers[] = {context->shadow_sampler};
      ghi::destroy_samplers(context->device, samplers);
    }

    const ghi::BindingLayout layouts[] = {context->global_ubo_layout, context->per_frame_ubo_layout};
    ghi::destroy_binding_layouts(context->device, layouts);
    if (context->texture_layout)
    {
      const ghi::BindingLayout texture_layouts[] = {context->texture_layout};
      ghi::destroy_binding_layouts(context->device, texture_layouts);
    }

    const ghi::Buffer buffers[] = {context->per_frame_ubo, context->instance_ssbo};
    ghi::destroy_buffers(context->device, buffers);

    ghi::utils::shutdown(context->device);

    ghi::destroy_device(context->device);

    context->~Context_T();
    alloc.free(context, sizeof(Context_T), alignof(Context_T));
  }

  inline auto SceneDeleter::operator()(Scene_T *scene) const noexcept -> void
  {
    if (!scene)
      return;

    ghi::wait_idle(scene->context->device);

    for (const auto &image : scene->textures)
    {
      if (image == ghi::utils::get_default_image())
        continue;

      const ghi::Image images[] = {image};
      ghi::destroy_images(scene->context->device, images);
    }
    scene->textures.clear();

    scene->materials.clear();

    for (const auto &geometry : scene->geometries)
    {
      const ghi::Buffer buffers[] = {geometry.vertex_buffer, geometry.index_buffer};
      ghi::destroy_buffers(scene->context->device, buffers);
    }
    scene->geometries.clear();

    scene->entities.clear();

    const ghi::Buffer material_buffers[] = {scene->material_ssbo};
    ghi::destroy_buffers(scene->context->device, material_buffers);

    scene->~Scene_T();
    alloc.free(scene, sizeof(Scene_T), alignof(Scene_T));
  }

  /** @endcond */

} // namespace iavis
