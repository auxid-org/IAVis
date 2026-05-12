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
  auto add_entity(Scene &scene, Geometry geometry, Material material) -> Result<Entity>
  {
    EntityData result;
    result.geometry_data = &scene->geometries[static_cast<usize>(geometry)];
    result.material = material;
    result.transform_matrix = glm::mat4(1.0f);
    result.normal_matrix = glm::mat3(1.0f);

    u32 index;
    if (!scene->free_entities.empty())
    {
        index = scene->free_entities.back();
        scene->free_entities.pop_back();
        scene->entities[index] = result;
    }
    else
    {
        index = static_cast<u32>(scene->entities.size());
        scene->entities.push_back(result);
    }
    
    scene->entities_dirty = true;

    return static_cast<Entity>(index);
  }

  auto remove_entity(Scene &scene, Entity entity) -> void
  {
    const auto index = static_cast<usize>(entity);
    auto &entities = scene->entities;
    if (index < entities.size() && entities[index].geometry_data != nullptr)
    {
      entities[index].geometry_data = nullptr;
      scene->free_entities.push_back(static_cast<u32>(index));
      scene->entities_dirty = true;
    }
  }

  auto set_entity_transform(Scene &scene, Entity entity, const glm::mat4 &transform_matrix) -> void
  {
    const auto index = static_cast<usize>(entity);
    scene->entities[index].transform_matrix = transform_matrix;
    scene->entities[index].normal_matrix = glm::transpose(glm::inverse(glm::mat3(transform_matrix)));
  }
} // namespace iavis