// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file material.cpp
 * @brief Material creation, defaults, and removal.
 */

module;

#include <auxid/macros.hpp>
#include <utility>

module iavis;

import auxid;
import iavis.internal;

namespace iavis
{
  auto create_material(Scene &scene, Texture diffuse, const Color &color) -> Result<Material>
  {
    auto result = MaterialData();
    result.diffuse_index = static_cast<u32>(diffuse);
    result.diffuse_color = color.pack_to_u32();

    u32 index;
    if (!scene->free_materials.empty())
    {
      index = scene->free_materials.back();
      scene->free_materials.pop_back();
      scene->materials[index] = result;
    }
    else
    {
      if (scene->materials.size() >= scene->context->max_materials)
        return fail("max material count reached");

      index = static_cast<u32>(scene->materials.size());
      scene->materials.push_back(result);
    }

    scene->dirty_materials.push_back(index);

    return static_cast<Material>(index);
  }

  auto remove_material(Scene &scene, Material material) -> void
  {
    const auto index = static_cast<u32>(material);
    if (index < scene->materials.size())
    {
      scene->free_materials.push_back(index);
    }
  }

  /** @cond INTERNAL */
  auto create_default_textures_and_materials(Scene &scene) -> Result<void>
  {
    scene->textures.push_back(ghi::utils::get_default_image(scene->context->device));
    scene->dirty_textures.push_back(0);

    u8 black_pixel[4] = {0, 0, 0, 255};
    AU_TRY_VAR(blank_image, ghi::utils::create_image_from_rgba(scene->context->device, 1, 1, black_pixel));
    scene->textures.push_back(blank_image);
    scene->dirty_textures.push_back(1);

    MaterialData default_material{};
    default_material.diffuse_color = Color::white().pack_to_u32();
    scene->materials.push_back(default_material);
    scene->dirty_materials.push_back(0);

    MaterialData blank_material{};
    blank_material.diffuse_index = 1;
    blank_material.diffuse_color = Color::black().pack_to_u32();
    scene->materials.push_back(blank_material);
    scene->dirty_materials.push_back(1);

    return {};
  }
  /** @endcond */
} // namespace iavis