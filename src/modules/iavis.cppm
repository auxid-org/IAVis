// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

module;

#include <functional>

export module iavis;

import auxid;
import iamath;

export import iavis.definitions;
export import iavis.internal;

/**
 * @file iavis.cppm
 * @brief IAVis public module interface — context, scene, rendering, resources, entities.
 * @module iavis
 */

export namespace iavis
{
  /**
   * @brief Creates a rendering context from the supplied creation parameters.
   * @param create_info Configuration for the context (surface, debug mode, callbacks).
   * @return The new context on success, or an error result on failure.
   */
  auto create_context(const ContextCreateInfo &create_info) -> Result<Context>;

  /**
   * @brief Creates a rendering context, finishing once the GPU device is ready.
   *
   * Required on WebGPU in the browser, where the adapter and device arrive asynchronously; on
   * Vulkan it completes before returning. @p on_complete runs exactly once.
   * @param create_info Configuration for the context (copied; pointers in it must stay valid).
   * @param on_complete Receives the new context or the error.
   */
  auto create_context_async(const ContextCreateInfo &create_info, std::function<void(Result<Context>)> on_complete)
      -> void;

  /**
   * @brief Creates a scene owned by the given context.
   * @param context Context that will own GPU resources for the scene.
   * @return The new scene on success, or an error result on failure.
   */
  auto create_scene(Context &context) -> Result<Scene>;

  /**
   * @brief Renders the current frame for the given scene.
   * @param scene Scene to draw.
   * @return Nothing.
   */
  auto render_scene(Scene &scene) -> void;

  /**
   * @brief Returns the drawable surface width and height for the context.
   * @param context Active rendering context.
   * @return Pair of surface width and height in pixels.
   */
  auto get_surface_size(const Context &context) -> Pair<u32, u32>;

  /**
   * @brief Resizes the rendering surface to the requested dimensions.
   * @param context Context whose surface should be resized.
   * @param width New surface width in pixels.
   * @param height New surface height in pixels.
   * @return Success or an error result if resizing fails.
   */
  auto set_surface_size(Context &context, u32 width, u32 height) -> Result<void>;

  /**
   * @brief Copies the current swapchain/backbuffer image into a CPU buffer (e.g. for readback).
   * @param context Context whose backbuffer is read.
   * @param out_data Destination span; must be large enough for the surface format and dimensions.
   * @return Success or an error result if the copy fails.
   */
  auto copy_backbuffer_to_cpu(Context &context, Span<u8> out_data) -> Result<void>;

  /**
   * @brief Sets the clear / background color used before drawing each frame.
   * @param context Active rendering context.
   * @param color RGB clear color.
   * @return Nothing.
   */
  auto set_background_color(Context &context, const Color &color) -> void;

  /**
   * @brief Sets the view matrix used for rendering (camera transform).
   * @param context Active rendering context.
   * @param view_matrix 4x4 view matrix.
   * @return Nothing.
   */
  auto set_view_matrix(Context &context, const iamath::mat4 &view_matrix) -> void;

  /**
   * @brief Sets the projection matrix used for rendering.
   * @param context Active rendering context.
   * @param projection_matrix 4x4 projection matrix.
   * @return Nothing.
   */
  auto set_projection_matrix(Context &context, const iamath::mat4 &projection_matrix) -> void;

  /**
   * @brief Sets a light in the scene.
   * @param context Active rendering context.
   * @param index Light index (0 to 3).
   * @param position Position of the light in world space.
   * @param target Target position the light is pointing at (used for shadow mapping).
   * @param ambient Ambient color/intensity of the light.
   * @param diffuse Diffuse color/intensity of the light.
   * @param specular Specular color/intensity of the light.
   * @return Nothing.
   */
  auto set_light(Context &context, u32 index, const iamath::vec3 &position, const iamath::vec3 &target,
                 const iamath::vec3 &ambient, const iamath::vec3 &diffuse, const iamath::vec3 &specular) -> void;

  /**
   * @brief Sets the shadow bias used for shadow mapping.
   * @param context Active rendering context.
   * @param bias Shadow bias value (default is 0.005).
   * @return Nothing.
   */
  auto set_shadow_bias(Context &context, f32 bias) -> void;

  /**
   * @brief Sets the active light count.
   * @param context Active rendering context.
   * @param count Number of active lights.
   * @return Nothing.
   */
  auto set_light_count(Context &context, u32 count) -> void;

  /**
   * @brief Enables or disables shadow mapping in the scene.
   * @param context Active rendering context.
   * @param enabled Whether to enable shadow mapping.
   * @return Nothing.
   */
  auto set_shadow_mapping_enabled(Context &context, bool enabled) -> void;

  /**
   * @brief Uploads indexed triangle geometry to GPU resources in the scene.
   * @param scene Scene that will own the geometry.
   * @param vertices Vertex buffer data.
   * @param indices Index buffer (triangle list).
   * @return Handle to the created geometry on success, or an error result on failure.
   */
  auto create_geometry(Scene &scene, Span<const GeometryVertex> vertices, Span<const u32> indices) -> Result<Geometry>;

  /**
   * @brief Removes a geometry from the scene and releases associated resources.
   * @param scene Scene that owns the geometry.
   * @param geometry Geometry to remove.
   * @return Nothing.
   */
  auto remove_geometry(Scene &scene, Geometry geometry) -> void;

  /**
   * @brief Returns the built-in quad mesh for the scene (cached per scene).
   * @param scene Scene that owns or caches primitive geometry.
   * @return Geometry handle for a unit quad.
   */
  auto get_quad_geometry(Scene &scene) -> Geometry;

  /**
   * @brief Returns the built-in cube mesh for the scene (cached per scene).
   * @param scene Scene that owns or caches primitive geometry.
   * @return Geometry handle for a cube.
   */
  auto get_cube_geometry(Scene &scene) -> Geometry;

  /**
   * @brief Returns the built-in sphere mesh for the scene (cached per scene).
   * @param scene Scene that owns or caches primitive geometry.
   * @return Geometry handle for a sphere.
   */
  auto get_sphere_geometry(Scene &scene) -> Geometry;

  /**
   * @brief Returns the built-in cylinder mesh for the scene (cached per scene).
   * @param scene Scene that owns or caches primitive geometry.
   * @return Geometry handle for a cylinder.
   */
  auto get_cylinder_geometry(Scene &scene) -> Geometry;

  /**
   * @brief Creates a texture from raw RGBA8 (or format implied by implementation) pixel data.
   * @param scene Scene that will own the texture.
   * @param width Texture width in texels.
   * @param height Texture height in texels.
   * @param data Pixel bytes; size must match width, height, and format.
   * @param generate_mipmaps Whether to generate mipmaps for the texture.
   * @return Handle to the created texture on success, or an error result on failure.
   */
  auto create_texture(Scene &scene, u32 width, u32 height, Span<const u8> data, bool generate_mipmaps = true)
      -> Result<Texture>;

  /**
   * @brief Loads a texture from an image file on disk.
   * @param scene Scene that will own the texture.
   * @param path Filesystem path to the image file.
   * @param generate_mipmaps Whether to generate mipmaps for the texture.
   * @return Handle to the loaded texture on success, or an error result on failure.
   */
  auto create_texture_from_file(Scene &scene, const String &path, bool generate_mipmaps = true) -> Result<Texture>;

  /**
   * @brief Returns the library default texture handle for the scene.
   * @param scene Scene used to resolve cached built-in resources.
   * @return Default texture handle.
   */
  inline auto get_default_texture(Scene &scene) -> Texture
  {
    return DEFAULT_TEXTURE;
  }

  /**
   * @brief Returns the blank / neutral texture handle for the scene.
   * @param scene Scene used to resolve cached built-in resources.
   * @return Blank texture handle.
   */
  inline auto get_blank_texture(Scene &scene) -> Texture
  {
    return BLANK_TEXTURE;
  }

  /**
   * @brief Removes a texture from the scene and releases associated resources.
   * @param scene Scene that owns the texture.
   * @param texture Texture to remove.
   * @return Nothing.
   */
  auto remove_texture(Scene &scene, Texture texture) -> void;

  /**
   * @brief Creates a material combining a diffuse texture and tint color.
   * @param scene Scene that will own the material.
   * @param diffuse Diffuse texture to sample.
   * @param color Optional tint multiplied with the texture (defaults to white).
   * @return Handle to the created material on success, or an error result on failure.
   */
  auto create_material(Scene &scene, Texture diffuse, const Color &color = Color::white()) -> Result<Material>;

  /**
   * @brief Returns the library default material handle for the scene.
   * @param scene Scene used to resolve cached built-in resources.
   * @return Default material handle.
   */
  inline auto get_default_material(Scene &scene) -> Material
  {
    return DEFAULT_MATERIAL;
  }

  /**
   * @brief Returns the blank / neutral material handle for the scene.
   * @param scene Scene used to resolve cached built-in resources.
   * @return Blank material handle.
   */
  inline auto get_blank_material(Scene &scene) -> Material
  {
    return BLANK_MATERIAL;
  }

  /**
   * @brief Removes a material from the scene.
   * @param scene Scene that owns the material.
   * @param material Material to remove.
   * @return Nothing.
   */
  auto remove_material(Scene &scene, Material material) -> void;

  /**
   * @brief Adds a drawable entity with the given mesh and material.
   * @param scene Scene that will own the entity.
   * @param geometry Geometry to draw.
   * @param material Material to apply when drawing.
   * @return Entity handle on success, or an error result on failure.
   */
  auto add_entity(Scene &scene, Geometry geometry, Material material) -> Result<Entity>;

  /**
   * @brief Removes an entity from the scene and releases associated resources as applicable.
   * @param scene Scene that owns the entity.
   * @param entity Entity to remove.
   * @return Nothing.
   */
  auto remove_entity(Scene &scene, Entity entity) -> void;

  /**
   * @brief Sets the world transform matrix for an entity.
   * @param scene Scene that owns the entity.
   * @param entity Entity whose transform is updated.
   * @param transform_matrix 4x4 model matrix (world transform).
   * @return Nothing.
   */
  auto set_entity_transform(Scene &scene, Entity entity, const iamath::mat4 &transform_matrix) -> void;
} // namespace iavis

#if !defined(IAVIS_DONT_ALIAS_TO_VIS)
namespace vis = iavis;
#endif

/** @cond INTERNAL */
namespace iavis
{
  auto create_pipelines(Context &context) -> Result<void>;
  auto create_default_geometries(Scene &scene) -> Result<void>;
  auto create_default_textures_and_materials(Scene &scene) -> Result<void>;
  auto update_resources(Scene &scene) -> void;
}
/** @endcond */
