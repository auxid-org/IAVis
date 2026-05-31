// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

/**
 * @file texture.cpp
 * @brief Texture creation from memory or files, and removal.
 */

module;

#include <auxid/macros.hpp>
#include <utility>

module iavis;

import auxid;
import iavis.internal;

namespace iavis
{
  auto create_texture_from_file(Scene &scene, const String &path, bool generate_mipmaps) -> Result<Texture>
  {
    AU_TRY_VAR(image, ghi::utils::create_image_from_file(scene->context->device, path.c_str(),
                                                         ghi::EFormat::R8G8B8A8Srgb, generate_mipmaps));

    u32 index;
    if (!scene->free_textures.empty())
    {
      index = scene->free_textures.back();
      scene->free_textures.pop_back();
      scene->textures[index] = image;
    }
    else
    {
      if (scene->textures.size() >= scene->context->max_textures)
        return fail("max texture count reached");

      index = static_cast<u32>(scene->textures.size());
      scene->textures.push_back(image);
    }

    scene->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto create_texture(Scene &scene, u32 width, u32 height, Span<const u8> data, bool generate_mipmaps)
      -> Result<Texture>
  {
    AU_TRY_VAR(image, ghi::utils::create_image_from_rgba(scene->context->device, width, height, data.data(),
                                                         ghi::EFormat::R8G8B8A8Srgb, generate_mipmaps));

    u32 index;
    if (!scene->free_textures.empty())
    {
      index = scene->free_textures.back();
      scene->free_textures.pop_back();
      scene->textures[index] = image;
    }
    else
    {
      if (scene->textures.size() >= scene->context->max_textures)
        return fail("max texture count reached");

      index = static_cast<u32>(scene->textures.size());
      scene->textures.push_back(image);
    }

    scene->dirty_textures.push_back(index);
    return static_cast<Texture>(index);
  }

  auto remove_texture(Scene &scene, Texture texture) -> void
  {
    const auto index = static_cast<u32>(texture);
    if (index < scene->textures.size() && scene->textures[index] != nullptr)
    {
      ghi::wait_idle(scene->context->device);
      const ghi::Image images[] = {scene->textures[index]};
      ghi::destroy_images(scene->context->device, images);
      scene->textures[index] = nullptr;
      scene->free_textures.push_back(index);
    }
  }
} // namespace iavis