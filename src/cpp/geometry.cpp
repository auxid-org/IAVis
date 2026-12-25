// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file geometry.cpp
 * @brief Custom geometry upload and built-in primitive meshes.
 */

module;

#include <auxid/macros.hpp>

#include <cmath>
#include <numbers>
#include <utility>

module iavis;

import auxid;
import iavis.internal;

namespace iavis
{
  auto create_geometry(Scene &scene, Span<const GeometryVertex> vertices, Span<const u32> indices) -> Result<Geometry>
  {
    const usize vertex_bytes = vertices.size() * sizeof(GeometryVertex);
    const usize index_bytes = indices.size() * sizeof(u32);

    AU_TRY_VAR(vertex_buffer, ghi::utils::create_device_local_buffer(scene->context->device, ghi::EBufferUsage::Vertex,
                                                                     vertex_bytes, vertices.data(), vertex_bytes));
    AU_TRY_VAR(index_buffer, ghi::utils::create_device_local_buffer(scene->context->device, ghi::EBufferUsage::Index,
                                                                    index_bytes, indices.data(), index_bytes));

    const auto result = GeometryData{vertex_buffer, index_buffer, static_cast<u32>(indices.size())};

    u32 index;
    if (!scene->free_geometries.empty())
    {
      index = scene->free_geometries.back();
      scene->free_geometries.pop_back();
      scene->geometries[index] = result;
    }
    else
    {
      index = static_cast<u32>(scene->geometries.size());
      scene->geometries.push_back(result);
    }

    return static_cast<Geometry>(index);
  }

  auto remove_geometry(Scene &scene, Geometry geometry) -> void
  {
    const auto index = static_cast<u32>(geometry);
    if (index < scene->geometries.size() && scene->geometries[index].vertex_buffer != nullptr)
    {
      ghi::wait_idle(scene->context->device);
      const ghi::Buffer buffers[] = {scene->geometries[index].vertex_buffer, scene->geometries[index].index_buffer};
      ghi::destroy_buffers(scene->context->device, buffers);
      scene->geometries[index].vertex_buffer = nullptr;
      scene->geometries[index].index_buffer = nullptr;
      scene->free_geometries.push_back(index);

      // Mark entities as dirty so sorting handles the removed geometry
      scene->entities_dirty = true;
    }
  }

  auto get_quad_geometry(Scene &scene) -> Geometry
  {
    return scene->quad_geometry;
  }

  auto get_cube_geometry(Scene &scene) -> Geometry
  {
    return scene->cube_geometry;
  }

  auto get_sphere_geometry(Scene &scene) -> Geometry
  {
    return scene->sphere_geometry;
  }

  auto get_cylinder_geometry(Scene &scene) -> Geometry
  {
    return scene->cylinder_geometry;
  }

  const Vec<GeometryVertex> QUAD_VERTICES = {
      {{-1.0f, -1.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
      {{1.0f, -1.0f}, 1.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
      {{1.0f, 1.0f}, 1.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
      {{-1.0f, 1.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
  };

  const Vec<u32> QUAD_INDICES = {0, 2, 1, 0, 3, 2};

  const Vec<GeometryVertex> CUBE_VERTICES = {{{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
                                             {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 0.0f},
                                             {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 0.0f, 1.0f}, 1.0f},
                                             {{0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 0.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 0.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
                                             {{0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{-0.5f, -0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 1.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 0.0f, {-1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{0.5f, -0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, -0.5f}, 1.0f, {1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{0.5f, 0.5f, 0.5f}, 0.0f, {1.0f, 0.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, 0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, 0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 0.0f},
                                             {{0.5f, 0.5f, -0.5f}, 1.0f, {0.0f, 1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, 0.5f, -0.5f}, 0.0f, {0.0f, 1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, -0.5f, -0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, -0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 0.0f},
                                             {{0.5f, -0.5f, 0.5f}, 1.0f, {0.0f, -1.0f, 0.0f}, 1.0f},
                                             {{-0.5f, -0.5f, 0.5f}, 0.0f, {0.0f, -1.0f, 0.0f}, 1.0f}};

  const Vec<u32> CUBE_INDICES = {0,  1,  2,  2,  3,  0,  4,  5,  6,  6,  7,  4,  8,  9,  10, 10, 11, 8,
                                 12, 13, 14, 14, 15, 12, 16, 17, 18, 18, 19, 16, 20, 21, 22, 22, 23, 20};

  /** @cond INTERNAL */
  void generate_cylinder(f32 radius, f32 height, u32 sector_count, Vec<GeometryVertex> &out_vertices,
                         Vec<u32> &out_indices)
  {
    out_vertices.clear();
    out_indices.clear();

    const f32 half_height = height / 2.0f;
    const f32 sector_step = 2.0f * std::numbers::pi_v<f32> / sector_count;

    for (u32 i = 0; i <= sector_count; ++i)
    {
      const f32 sector_angle = i * sector_step;
      const f32 x = radius * std::cos(sector_angle);
      const f32 z = radius * std::sin(sector_angle);
      const f32 u = static_cast<f32>(i) / sector_count;

      const f32 nx = std::cos(sector_angle);
      const f32 nz = std::sin(sector_angle);
      out_vertices.push_back({{x, -half_height, z}, u, {nx, 0.0f, nz}, 1.0f});
      out_vertices.push_back({{x, half_height, z}, u, {nx, 0.0f, nz}, 0.0f});
    }

    for (u32 i = 0; i < sector_count; ++i)
    {
      u32 k1 = i * 2;
      u32 k2 = k1 + 1;
      u32 k3 = k1 + 2;
      u32 k4 = k1 + 3;

      out_indices.push_back(k1);
      out_indices.push_back(k2);
      out_indices.push_back(k3);
      out_indices.push_back(k3);
      out_indices.push_back(k2);
      out_indices.push_back(k4);
    }
  }

  void generate_sphere(f32 radius, u32 sector_count, u32 stack_count, Vec<GeometryVertex> &out_vertices,
                       Vec<u32> &out_indices)
  {
    out_vertices.clear();
    out_indices.clear();

    const f32 sector_step = 2.0f * std::numbers::pi_v<f32> / sector_count;
    const f32 stack_step = std::numbers::pi_v<f32> / stack_count;

    for (u32 i = 0; i <= stack_count; ++i)
    {
      const f32 stack_angle = std::numbers::pi_v<f32> / 2.0f - i * stack_step;
      const f32 xy = radius * std::cos(stack_angle);
      const f32 y = radius * std::sin(stack_angle);

      for (u32 j = 0; j <= sector_count; ++j)
      {
        const f32 sector_angle = j * sector_step;
        const f32 x = xy * std::cos(sector_angle);
        const f32 z = xy * std::sin(sector_angle);
        const f32 u = static_cast<f32>(j) / sector_count;
        const f32 v = static_cast<f32>(i) / stack_count;
        const f32 nx = x / radius;
        const f32 ny = y / radius;
        const f32 nz = z / radius;
        out_vertices.push_back({{x, y, z}, u, {nx, ny, nz}, 1.0f - v});
      }
    }

    for (u32 i = 0; i < stack_count; ++i)
    {
      u32 k1 = i * (sector_count + 1);
      u32 k2 = k1 + sector_count + 1;

      for (u32 j = 0; j < sector_count; ++j, ++k1, ++k2)
      {
        if (i != 0)
        {
          out_indices.push_back(k1);
          out_indices.push_back(k1 + 1);
          out_indices.push_back(k2);
        }
        if (i != (stack_count - 1))
        {
          out_indices.push_back(k1 + 1);
          out_indices.push_back(k2 + 1);
          out_indices.push_back(k2);
        }
      }
    }
  }

  auto create_default_geometries(Scene &scene) -> Result<void>
  {
    AU_TRY_VAR(quad_geometry, create_geometry(scene, QUAD_VERTICES, QUAD_INDICES));
    scene->quad_geometry = quad_geometry;
    AU_TRY_VAR(cube_geometry, create_geometry(scene, CUBE_VERTICES, CUBE_INDICES));
    scene->cube_geometry = cube_geometry;
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_sphere(1.0f, 16, 16, vertices, indices);
      AU_TRY_VAR(sphere_geometry, create_geometry(scene, vertices, indices));
      scene->sphere_geometry = sphere_geometry;
    }
    {
      Vec<GeometryVertex> vertices;
      Vec<u32> indices;
      generate_cylinder(1.0f, 1.0f, 16, vertices, indices);
      AU_TRY_VAR(cylinder_geometry, create_geometry(scene, vertices, indices));
      scene->cylinder_geometry = cylinder_geometry;
    }

    return {};
  }

  /** @endcond */
} // namespace iavis