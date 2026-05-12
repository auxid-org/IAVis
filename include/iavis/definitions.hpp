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

#include <auxid/auxid.hpp>
#include <auxid/containers/pair.hpp>
#include <auxid/memory/box.hpp>

#include <glm/glm.hpp>

namespace iavis
{
  using namespace au;
  using namespace au::memory;

  struct Context_T;
  struct Scene_T;

  auto __internal_destroy_context(HeapAllocator *allocator, Context_T *context) -> void;
  auto __internal_destroy_scene(HeapAllocator *allocator, Scene_T *scene) -> void;

  AU_DECLARE_CUSTOM_DELETER(Context_T, __internal_destroy_context);
  AU_DECLARE_CUSTOM_DELETER(Scene_T, __internal_destroy_scene);

  // -----------------------------------------------------------------------------
  // Enums
  // -----------------------------------------------------------------------------

  enum class Entity : au::usize
  {
  };
  enum class Texture : au::usize
  {
  };
  enum class Geometry : au::usize
  {
  };
  enum class Material : au::usize
  {
  };

  // -----------------------------------------------------------------------------
  // Callbacks
  // -----------------------------------------------------------------------------

  typedef void *(*SurfaceCreationCallback)(void *vulkan_instance, void *user_data);

  // -----------------------------------------------------------------------------
  // Structs
  // -----------------------------------------------------------------------------

  struct ContextCreateInfo
  {
    bool debug_mode;
    u32 surface_width;
    u32 surface_height;
    SurfaceCreationCallback surface_creation_callback;
    void *surface_creation_callback_user_data;
    u32 max_textures{1000};
    u32 max_materials{1000};
    u32 max_instances{100000};
  };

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

  constexpr Texture DEFAULT_TEXTURE = static_cast<Texture>(0);
  constexpr Texture BLANK_TEXTURE = static_cast<Texture>(1);

  constexpr Material DEFAULT_MATERIAL = static_cast<Material>(0);
  constexpr Material BLANK_MATERIAL = static_cast<Material>(1);
} // namespace iavis