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

#include <iavis_internal.hpp>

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

  auto create_default_textures_and_materials(Scene &scene) -> Result<void>
  {
    scene->textures.push_back(ghi::utils::get_default_image());
    scene->dirty_textures.push_back(0);

    u8 black_pixel[4] = {0, 0, 0, 255};
    AU_TRY_VAR(blank_image, ghi::utils::create_image_from_rgba(scene->context->device, 1, 1, black_pixel));
    scene->textures.push_back(blank_image);
    scene->dirty_textures.push_back(1);

    scene->materials.push_back(MaterialData());
    scene->dirty_materials.push_back(0);

    MaterialData blank_material{};
    blank_material.diffuse_index = 1;
    blank_material.diffuse_color = Color::black().pack_to_u32();
    scene->materials.push_back(blank_material);
    scene->dirty_materials.push_back(1);

    return {};
  }
} // namespace iavis