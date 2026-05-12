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

#pragma once

#include <auxid/containers/vec.hpp>
#include <auxid/containers/hash_map.hpp>

#include <iaghi/iaghi.hpp>
#include <iaghi/utils.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <iavis/iavis.hpp>

namespace iavis
{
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
    ghi::DescriptorTable per_frame_descriptor_table;

    ghi::Pipeline main_pass_pipeline;
    ghi::Pipeline shadow_pass_pipeline;
    ghi::Image shadow_map;
    ghi::Image shadow_dummy_color;
    ghi::Sampler shadow_sampler;
    bool shadow_map_needs_init{true};
    f32 clear_color[4]{0.0f, 0.0f, 0.0f, 1.0f};
  };

  auto create_pipelines(Context &context) -> Result<void>;
  auto create_default_geometries(Scene &scene) -> Result<void>;
  auto create_default_textures_and_materials(Scene &scene) -> Result<void>;
  auto update_resources(Scene &scene) -> void;
} // namespace iavis