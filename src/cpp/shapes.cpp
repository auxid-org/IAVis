// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.


// The geometries that every scene has.

module;

#include <cmath>
#include <memory>
#include <numbers>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

module iavis;

import auxid;
import iaghi;
import iamath;

#include "../internal/state.hpp"

namespace iavis
{
  namespace
  {
    using iamath::vec3;

    constexpr f32 PI = std::numbers::pi_v<f32>;

    // Two triangles, with the corners in counterclockwise order.
    auto add_face(Shape &shape, const vec3 &center, const vec3 &right, const vec3 &up, const vec3 &normal) -> void
    {
      const u32 first = static_cast<u32>(shape.vertices.size());
      shape.vertices.push_back({center - right - up, 0.0f, normal, 0.0f});
      shape.vertices.push_back({center + right - up, 1.0f, normal, 0.0f});
      shape.vertices.push_back({center + right + up, 1.0f, normal, 1.0f});
      shape.vertices.push_back({center - right + up, 0.0f, normal, 1.0f});
      for (const u32 corner : {0u, 1u, 2u, 2u, 3u, 0u})
        shape.indices.push_back(first + corner);
    }
  } // namespace

  auto make_quad() -> Shape
  {
    Shape shape;
    add_face(shape, vec3(), vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, 0, 1));
    return shape;
  }

  auto make_cube() -> Shape
  {
    constexpr f32 H = 0.5f;
    Shape shape;
    add_face(shape, vec3(0, 0, H), vec3(H, 0, 0), vec3(0, H, 0), vec3(0, 0, 1));
    add_face(shape, vec3(0, 0, -H), vec3(-H, 0, 0), vec3(0, H, 0), vec3(0, 0, -1));
    add_face(shape, vec3(-H, 0, 0), vec3(0, 0, H), vec3(0, H, 0), vec3(-1, 0, 0));
    add_face(shape, vec3(H, 0, 0), vec3(0, 0, -H), vec3(0, H, 0), vec3(1, 0, 0));
    add_face(shape, vec3(0, H, 0), vec3(H, 0, 0), vec3(0, 0, -H), vec3(0, 1, 0));
    add_face(shape, vec3(0, -H, 0), vec3(H, 0, 0), vec3(0, 0, H), vec3(0, -1, 0));
    return shape;
  }

  // Around the y axis, with the radius 1 and the height 1, and without lids.
  auto make_cylinder(u32 sector_count) -> Shape
  {
    Shape shape;
    for (u32 i = 0; i <= sector_count; ++i)
    {
      const f32 u = static_cast<f32>(i) / static_cast<f32>(sector_count);
      const vec3 normal(std::cos(u * 2.0f * PI), 0.0f, std::sin(u * 2.0f * PI));
      shape.vertices.push_back({normal - vec3(0.0f, 0.5f, 0.0f), u, normal, 1.0f});
      shape.vertices.push_back({normal + vec3(0.0f, 0.5f, 0.0f), u, normal, 0.0f});
    }
    for (u32 i = 0; i < sector_count; ++i)
    {
      const u32 bottom = i * 2;
      for (const u32 corner : {0u, 1u, 2u, 2u, 1u, 3u})
        shape.indices.push_back(bottom + corner);
    }
    return shape;
  }

  // With the radius 1. The stacks go from the top to the bottom.
  auto make_sphere(u32 sector_count, u32 stack_count) -> Shape
  {
    Shape shape;
    for (u32 i = 0; i <= stack_count; ++i)
    {
      const f32 v = static_cast<f32>(i) / static_cast<f32>(stack_count);
      const f32 height = std::cos(v * PI);
      const f32 radius = std::sin(v * PI);
      for (u32 j = 0; j <= sector_count; ++j)
      {
        const f32 u = static_cast<f32>(j) / static_cast<f32>(sector_count);
        const vec3 normal(radius * std::cos(u * 2.0f * PI), height, radius * std::sin(u * 2.0f * PI));
        shape.vertices.push_back({normal, u, normal, 1.0f - v});
      }
    }
    for (u32 i = 0; i < stack_count; ++i)
    {
      for (u32 j = 0; j < sector_count; ++j)
      {
        const u32 above = i * (sector_count + 1) + j;
        const u32 below = above + sector_count + 1;
        // At the top and at the bottom, one of the two triangles has no area.
        if (i != 0)
        {
          for (const u32 index : {above, above + 1, below})
            shape.indices.push_back(index);
        }
        if (i != stack_count - 1)
        {
          for (const u32 index : {above + 1, below + 1, below})
            shape.indices.push_back(index);
        }
      }
    }
    return shape;
  }
} // namespace iavis
