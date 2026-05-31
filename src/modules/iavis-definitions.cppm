// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

/**
 * @file iavis-definitions.cppm
 * @brief Public types, handles, and creation parameters for IAVis.
 * @module iavis.definitions
 */

export module iavis.definitions;

import auxid;

export namespace iavis
{
  using namespace au;

  /**
   * @brief Opaque handle to a drawable entity in a scene.
   */
  enum class Entity : au::usize
  {
  };

  /**
   * @brief Opaque handle to a GPU texture owned by a scene.
   */
  enum class Texture : au::usize
  {
  };

  /**
   * @brief Opaque handle to indexed mesh geometry in a scene.
   */
  enum class Geometry : au::usize
  {
  };

  /**
   * @brief Opaque handle to a material (diffuse texture and tint) in a scene.
   */
  enum class Material : au::usize
  {
  };

  /**
   * @brief Creates a Vulkan surface for the given instance.
   *
   * @param vulkan_instance Vulkan instance handle (`VkInstance`).
   * @param user_data Application data (e.g. window pointer) from @ref ContextCreateInfo.
   * @return Opaque surface handle (`VkSurfaceKHR`), or null on failure.
   */
  typedef void *(*SurfaceCreationCallback)(void *vulkan_instance, void *user_data);

  /**
   * @brief Parameters passed to @ref create_context.
   */
  struct ContextCreateInfo
  {
    bool debug_mode;                                      ///< Enable Vulkan validation layers when true.
    u32 surface_width;                                    ///< Initial drawable width in pixels.
    u32 surface_height;                                   ///< Initial drawable height in pixels.
    SurfaceCreationCallback surface_creation_callback;  ///< Required callback to create the swapchain surface.
    void *surface_creation_callback_user_data;            ///< User data forwarded to the surface callback.
    u32 max_textures{1000};                               ///< Maximum textures per scene.
    u32 max_materials{1000};                              ///< Maximum materials per scene.
    u32 max_instances{100000};                            ///< Maximum instanced draw instances per frame.
  };

  /**
   * @brief Linear RGB color with helpers for packing and named presets.
   */
  struct Color
  {
    f32 r{1.0f}; ///< Red channel in [0, 1].
    f32 g{1.0f}; ///< Green channel in [0, 1].
    f32 b{1.0f}; ///< Blue channel in [0, 1].

    /**
     * @brief Packs RGB into a 0xRRGGBB u32 (channels clamped to [0, 1]).
     */
    u32 pack_to_u32() const
    {
      const f32 cr = r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
      const f32 cg = g < 0.0f ? 0.0f : (g > 1.0f ? 1.0f : g);
      const f32 cb = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
      return (static_cast<u32>(cr * 255.0f) << 16) | (static_cast<u32>(cg * 255.0f) << 8) |
             (static_cast<u32>(cb * 255.0f));
    }

    /** @brief White (1, 1, 1). */
    static Color white()
    {
      return {1.0f, 1.0f, 1.0f};
    }

    /** @brief Black (0, 0, 0). */
    static Color black()
    {
      return {0.0f, 0.0f, 0.0f};
    }

    /** @brief Red (1, 0, 0). */
    static Color red()
    {
      return {1.0f, 0.0f, 0.0f};
    }

    /** @brief Green (0, 1, 0). */
    static Color green()
    {
      return {0.0f, 1.0f, 0.0f};
    }

    /** @brief Blue (0, 0, 1). */
    static Color blue()
    {
      return {0.0f, 0.0f, 1.0f};
    }

    /** @brief Yellow (1, 1, 0). */
    static Color yellow()
    {
      return {1.0f, 1.0f, 0.0f};
    }

    /** @brief Cyan (0, 1, 1). */
    static Color cyan()
    {
      return {0.0f, 1.0f, 1.0f};
    }

    /** @brief Magenta (1, 0, 1). */
    static Color magenta()
    {
      return {1.0f, 0.0f, 1.0f};
    }

    /** @brief Gray (divisor 0.5). */
    static Color gray()
    {
      return {0.5f, 0.5f, 0.5f};
    }

    /** @brief Light gray (0.75). */
    static Color light_gray()
    {
      return {0.75f, 0.75f, 0.75f};
    }

    /** @brief Dark gray (0.25). */
    static Color dark_gray()
    {
      return {0.25f, 0.25f, 0.25f};
    }
  };

  /**
   * @brief Vertex layout for custom indexed geometry (position, UV, normal).
   */
  struct GeometryVertex
  {
    f32 position[3]{0.0f, 0.0f, 0.0f}; ///< World-space position (x, y, z).
    f32 u{0.0f};                       ///< Texture coordinate U.
    f32 normal[3]{0.0f, 0.0f, 0.0f};   ///< Vertex normal (x, y, z).
    f32 v{0.0f};                       ///< Texture coordinate V.
  };

  /** @brief Built-in default texture slot (index 0). */
  constexpr Texture DEFAULT_TEXTURE = static_cast<Texture>(0);
  /** @brief Built-in blank/neutral texture slot (index 1). */
  constexpr Texture BLANK_TEXTURE = static_cast<Texture>(1);

  /** @brief Built-in default material slot (index 0). */
  constexpr Material DEFAULT_MATERIAL = static_cast<Material>(0);
  /** @brief Built-in blank/neutral material slot (index 1). */
  constexpr Material BLANK_MATERIAL = static_cast<Material>(1);
} // namespace iavis
