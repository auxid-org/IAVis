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

#include <auxid/auxid.hpp>
#include <auxid/containers/pair.hpp>

#include <glm/glm.hpp>

namespace iavis
{
  using namespace au;

  // -----------------------------------------------------------------------------
  // Types
  // -----------------------------------------------------------------------------

  typedef struct Instance_T *Instance;
  typedef struct Entity_T *Entity;

  enum class Texture : usize {};
  enum class Geometry : usize {};
  enum class Material : usize {};

  // -----------------------------------------------------------------------------
  // Enums
  // -----------------------------------------------------------------------------

  // -----------------------------------------------------------------------------
  // Callbacks
  // -----------------------------------------------------------------------------

  typedef void *(*SurfaceCreationCallback)(void *vulkan_instance, void *user_data);

  // -----------------------------------------------------------------------------
  // Structs
  // -----------------------------------------------------------------------------

  typedef struct InstanceCreateInfo
  {
    bool debug_mode;
    u32 surface_width;
    u32 surface_height;
    SurfaceCreationCallback surface_creation_callback;
    void *surface_creation_callback_user_data;
  } InitInfo;

  struct Color
  {
    f32 r{1.0f}, g{1.0f}, b{1.0f};

    u32 pack_to_u32() const
    {
      const f32 cr = r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
      const f32 cg = g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
      const f32 cb = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
      return (static_cast<u32>(cr * 255.0f) << 16) | (static_cast<u32>(cg * 255.0f) << 8) |
             (static_cast<u32>(cb * 255.0f));
    }

    static Color white()
    {
      return {1.0f, 1.0f, 1.0f};
    }

    static Color black()
    {
      return {0.0f, 0.0f, 0.0f};
    }

    static Color red()
    {
      return {1.0f, 0.0f, 0.0f};
    }

    static Color green()
    {
      return {0.0f, 1.0f, 0.0f};
    }

    static Color blue()
    {
      return {0.0f, 0.0f, 1.0f};
    }

    static Color yellow()
    {
      return {1.0f, 1.0f, 0.0f};
    }

    static Color cyan()
    {
      return {0.0f, 1.0f, 1.0f};
    }

    static Color magenta()
    {
      return {1.0f, 0.0f, 1.0f};
    }

    static Color gray()
    {
      return {0.5f, 0.5f, 0.5f};
    }

    static Color light_gray()
    {
      return {0.75f, 0.75f, 0.75f};
    }

    static Color dark_gray()
    {
      return {0.25f, 0.25f, 0.25f};
    }
  };

  struct GeometryVertex
  {
    f32 position[3]{0.0f, 0.0f, 0.0f};
    f32 u{0.0f};
    f32 normal[3]{0.0f, 0.0f, 0.0f};
    f32 v{0.0f};
  };

  // -----------------------------------------------------------------------------
  // API
  // -----------------------------------------------------------------------------

  constexpr Texture DEFAULT_TEXTURE = static_cast<Texture>(0);
  constexpr Texture BLANK_TEXTURE = static_cast<Texture>(1);

  constexpr Material DEFAULT_MATERIAL = static_cast<Material>(0);
  constexpr Material BLANK_MATERIAL = static_cast<Material>(1);

  auto create_instance(const InstanceCreateInfo &create_info) -> Result<Instance>;
  auto destroy_instance(Instance instance) -> void;

  auto update_instance(Instance instance) -> void;

  auto get_surface_size(Instance instance) -> Pair<u32, u32>;
  auto set_surface_size(Instance instance, u32 width, u32 height) -> Result<void>;

  auto set_background_color(Instance instance, const Color &color) -> void;
  auto set_view_matrix(Instance instance, const glm::mat4 &view_matrix) -> void;
  auto set_projection_matrix(Instance instance, const glm::mat4 &projection_matrix) -> void;

  auto create_geometry(Instance instance, Span<const GeometryVertex> vertices, Span<const u32> indices)
      -> Result<Geometry>;
  auto get_quad_geometry(Instance instance) -> Geometry;
  auto get_cube_geometry(Instance instance) -> Geometry;
  auto get_sphere_geometry(Instance instance) -> Geometry;
  auto get_cylinder_geometry(Instance instance) -> Geometry;

  auto create_texture(Instance instance, u32 width, u32 height, Span<const u8> data) -> Result<Texture>;
  auto create_texture_from_file(Instance instance, const String &path) -> Result<Texture>;
  inline auto get_default_texture(Instance instance) -> Texture;
  inline auto get_blank_texture(Instance instance) -> Texture;

  auto create_material(Instance instance, Texture diffuse, const Color &color = Color::white()) -> Result<Material>;
  inline auto get_default_material(Instance instance) -> Material;
  inline auto get_blank_material(Instance instance) -> Material;

  auto add_entity(Instance instance, Geometry geometry, Material material) -> Result<Entity>;
  auto remove_entity(Instance instance, Entity entity) -> void;
  auto set_entity_transform(Instance instance, Entity entity, const glm::mat4 &transform_matrix) -> void;

  auto get_default_texture(Instance instance) -> Texture
  {
    return DEFAULT_TEXTURE;
  }

  auto get_blank_texture(Instance instance) -> Texture
  {
    return BLANK_TEXTURE;
  }

  auto get_default_material(Instance instance) -> Material
  {
    return DEFAULT_MATERIAL;
  }

  auto get_blank_material(Instance instance) -> Material
  {
    return BLANK_MATERIAL;
  }
} // namespace iavis

#if !defined(IAVIS_DONT_ALIAS_TO_VIS)
namespace vis = iavis;
#endif
