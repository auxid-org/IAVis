// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

export module iavis.definitions;

import auxid;

export namespace iavis
{
  using namespace au;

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
