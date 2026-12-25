// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file entity.cpp
 * @brief Entity add/remove and world transform updates.
 */

module;

#include <auxid/macros.hpp>

module iavis;

import auxid;
import iamath;
import iavis.internal;

namespace iavis
{
  auto add_entity(Scene &scene, Geometry geometry, Material material) -> Result<Entity>
  {
    EntityData result;
    result.geometry_data = &scene->geometries[static_cast<usize>(geometry)];
    result.material = material;
    result.transform_matrix = iamath::mat4();
    result.normal_matrix = iamath::mat3();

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

  // An entity that is flattened to nothing has no normals. It is not seen either, so any will do.
  auto set_entity_transform(Scene &scene, Entity entity, const iamath::mat4 &transform_matrix) -> void
  {
    const auto index = static_cast<usize>(entity);
    scene->entities[index].transform_matrix = transform_matrix;
    scene->entities[index].normal_matrix = iamath::normal_matrix(transform_matrix).value_or(iamath::mat3{});
  }
} // namespace iavis