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
          ghi::destroy_images(scene->context->device, {scene->textures[index]});
          scene->textures[index] = nullptr;
          scene->free_textures.push_back(index);
      }
  }
} // namespace iavis