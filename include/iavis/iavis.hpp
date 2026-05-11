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

#pragma once

#include <iavis/definitions.hpp>

namespace iavis
{
  using Instance = Box<Instance_T, Deleter_Instance_T<HeapAllocator>>;
  using Scene = Box<Scene_T, Deleter_Scene_T<HeapAllocator>>;

  auto create_instance(const InstanceCreateInfo &create_info) -> Result<Instance>;
  auto create_scene(Instance &instance) -> Result<Scene>;

  auto render_scene(Scene &scene) -> void;

  auto get_surface_size(Instance &instance) -> Pair<u32, u32>;
  auto set_surface_size(Instance &instance, u32 width, u32 height) -> Result<void>;

  auto set_background_color(Instance &instance, const Color &color) -> void;
  auto set_view_matrix(Instance &instance, const glm::mat4 &view_matrix) -> void;
  auto set_projection_matrix(Instance &instance, const glm::mat4 &projection_matrix) -> void;

  auto create_geometry(Scene &scene, Span<const GeometryVertex> vertices, Span<const u32> indices)
      -> Result<Geometry>;
  auto get_quad_geometry(Scene &scene) -> Geometry;
  auto get_cube_geometry(Scene &scene) -> Geometry;
  auto get_sphere_geometry(Scene &scene) -> Geometry;
  auto get_cylinder_geometry(Scene &scene) -> Geometry;

  auto create_texture(Scene &scene, u32 width, u32 height, Span<const u8> data) -> Result<Texture>;
  auto create_texture_from_file(Scene &scene, const String &path) -> Result<Texture>;
  inline auto get_default_texture(Scene &scene) -> Texture;
  inline auto get_blank_texture(Scene &scene) -> Texture;

  auto create_material(Scene &scene, Texture diffuse, const Color &color = Color::white()) -> Result<Material>;
  inline auto get_default_material(Scene &scene) -> Material;
  inline auto get_blank_material(Scene &scene) -> Material;

  auto add_entity(Scene &scene, Geometry geometry, Material material) -> Result<Entity>;
  auto remove_entity(Scene &scene, Entity entity) -> void;
  auto set_entity_transform(Scene &scene, Entity entity, const glm::mat4 &transform_matrix) -> void;

  auto get_default_texture(Scene &scene) -> Texture
  {
    return DEFAULT_TEXTURE;
  }

  auto get_blank_texture(Scene &scene) -> Texture
  {
    return BLANK_TEXTURE;
  }

  auto get_default_material(Scene &scene) -> Material
  {
    return DEFAULT_MATERIAL;
  }

  auto get_blank_material(Scene &scene) -> Material
  {
    return BLANK_MATERIAL;
  }
} // namespace iavis

#if !defined(IAVIS_DONT_ALIAS_TO_VIS)
namespace vis = iavis;
#endif
