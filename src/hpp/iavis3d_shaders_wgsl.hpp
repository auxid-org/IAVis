// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// WGSL versions of the 3D main and shadow passes (iavis3d_shaders_glsl.hpp has the GLSL 450 originals).
//
// Differences from the Vulkan path, all forced by core WebGPU:
//   - No bindless texture array: each texture is its own bind group (group 2: texture + sampler)
//     and draws are batched by geometry and diffuse texture.
//   - No combined image samplers; the shadow map is a depth texture read with textureLoad.
//   - Matrices are the same as on Vulkan (projection Y already flipped); the vertex shaders negate
//     clip-space Y to land in WebGPU's Y-up NDC, which gives the same image (and winding) as Vulkan.
//   - WGSL has no inverse(): the camera position comes from the (rigid) view matrix.
//   - OUTPUT_IS_SRGB is prepended at pipeline creation; a non-sRGB swapchain gets the sRGB
//     transfer applied in the fragment shader.

#pragma once

namespace iavis::wgsl3d
{
  using namespace au;

  inline constexpr StringView COMMON_WGSL = R"wgsl(
struct LightData {
  position: vec3<f32>,
  _pad0: f32,
  ambient: vec3<f32>,
  _pad1: f32,
  diffuse: vec3<f32>,
  _pad2: f32,
  specular: vec3<f32>,
  _pad3: f32,
};

struct PerFrame {
  view: mat4x4<f32>,
  projection: mat4x4<f32>,
  light_space_matrix: mat4x4<f32>,
  lights: array<LightData, 4>,
  light_count: u32,
  shadow_mapping_enabled: u32,
  shadow_bias: f32,
  _pad: u32,
};

struct InstanceData {
  model_matrix: mat4x4<f32>,
  normal_matrix_col0: vec4<f32>,
  normal_matrix_col1: vec4<f32>,
  normal_matrix_col2: vec4<f32>,
  material_index: u32,
  _pad0: u32,
  _pad1: u32,
  _pad2: u32,
};

struct Material {
  diffuse_index: u32,
  specular_index: u32,
  ambient_color: u32,
  diffuse_color: u32,
  specular_color: u32,
  shininess: f32,
};

struct VertexIn {
  @location(0) position_u: vec4<f32>,
  @location(1) normal_v: vec4<f32>,
};
)wgsl";

  inline constexpr StringView SHADOW_PASS_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> frame: PerFrame;
@group(0) @binding(1) var<storage, read> instances: array<InstanceData>;

@vertex
fn vs_main(v: VertexIn, @builtin(instance_index) iid: u32) -> @builtin(position) vec4<f32> {
  let inst = instances[iid];
  var pos = frame.light_space_matrix * inst.model_matrix * vec4<f32>(v.position_u.xyz, 1.0);
  pos.y = -pos.y;
  return pos;
}

// The pass has a throwaway color target next to the depth map, so write something to it.
@fragment
fn fs_main() -> @location(0) vec4<f32> {
  return vec4<f32>(0.0);
}
)wgsl";

  inline constexpr StringView MAIN_PASS_WGSL = R"wgsl(
@group(0) @binding(1) var<storage, read> materials: array<Material>;
@group(0) @binding(2) var shadow_map: texture_depth_2d;

@group(1) @binding(0) var<uniform> frame: PerFrame;
@group(1) @binding(1) var<storage, read> instances: array<InstanceData>;

@group(2) @binding(0) var diffuse_tex: texture_2d<f32>;
@group(2) @binding(1) var diffuse_samp: sampler;

struct VertexOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) frag_pos: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) uv: vec2<f32>,
  @location(3) @interpolate(flat) material_index: u32,
  @location(4) view_pos: vec3<f32>,
  @location(5) light_space_pos: vec4<f32>,
};

@vertex
fn vs_main(v: VertexIn, @builtin(instance_index) iid: u32) -> VertexOut {
  let inst = instances[iid];
  let world_pos = inst.model_matrix * vec4<f32>(v.position_u.xyz, 1.0);
  let normal_matrix = mat3x3<f32>(inst.normal_matrix_col0.xyz, inst.normal_matrix_col1.xyz, inst.normal_matrix_col2.xyz);

  // Camera position from a rigid view matrix: -R^T * t.
  let r = mat3x3<f32>(frame.view[0].xyz, frame.view[1].xyz, frame.view[2].xyz);
  let view_pos = -(transpose(r) * frame.view[3].xyz);

  var out: VertexOut;
  out.pos = frame.projection * frame.view * world_pos;
  out.pos.y = -out.pos.y;
  out.frag_pos = world_pos.xyz;
  out.normal = normal_matrix * v.normal_v.xyz;
  out.uv = vec2<f32>(v.position_u.w, v.normal_v.w);
  out.material_index = inst.material_index;
  out.view_pos = view_pos;
  out.light_space_pos = frame.light_space_matrix * world_pos;
  return out;
}

fn unpack_color(packed: u32) -> vec3<f32> {
  return vec3<f32>(f32((packed >> 16u) & 0xFFu), f32((packed >> 8u) & 0xFFu), f32(packed & 0xFFu)) / 255.0;
}

fn calculate_shadow(light_space_pos: vec4<f32>) -> f32 {
  let p = light_space_pos.xyz / light_space_pos.w;
  let uv = p.xy * 0.5 + 0.5;
  if (p.z > 1.0 || uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
    return 0.0;
  }
  let size = vec2<i32>(textureDimensions(shadow_map));
  let texel = clamp(vec2<i32>(uv * vec2<f32>(size)), vec2<i32>(0), size - vec2<i32>(1));
  // The map has depths, which are not linear. The bias is a distance, so compare distances. The numbers are those of
  // LIGHT_NEAR and LIGHT_FAR.
  let depth = textureLoad(shadow_map, texel, 0);
  let closest_distance = 0.1 * 100.0 / (100.0 - depth * (100.0 - 0.1));
  return select(0.0, 1.0, light_space_pos.w - frame.shadow_bias > closest_distance);
}

fn linear_to_srgb(c: vec3<f32>) -> vec3<f32> {
  let lo = c * 12.92;
  let hi = 1.055 * pow(c, vec3<f32>(1.0 / 2.4)) - 0.055;
  return select(hi, lo, c <= vec3<f32>(0.0031308));
}

@fragment
fn fs_main(in: VertexOut) -> @location(0) vec4<f32> {
  let mat = materials[in.material_index];
  let tex_color = textureSample(diffuse_tex, diffuse_samp, in.uv);
  let base_color = unpack_color(mat.diffuse_color) * tex_color.rgb;

  let normal = normalize(in.normal);
  let view_dir = normalize(in.view_pos - in.frag_pos);
  let shininess = select(32.0, mat.shininess, mat.shininess > 0.0);
  var spec_color = unpack_color(mat.specular_color);
  if (all(spec_color == vec3<f32>(0.0))) {
    spec_color = vec3<f32>(1.0); // white specular when unset
  }

  var final_color = vec3<f32>(0.0);
  if (frame.light_count == 0u) {
    final_color = base_color;
  } else {
    var shadow = 0.0;
    if (frame.shadow_mapping_enabled == 1u) {
      shadow = calculate_shadow(in.light_space_pos);
    }
    for (var i = 0u; i < frame.light_count; i = i + 1u) {
      let light = frame.lights[i];
      let ambient = light.ambient * base_color;
      let light_dir = normalize(light.position - in.frag_pos);
      let diffuse = light.diffuse * max(dot(normal, light_dir), 0.0) * base_color;
      let halfway = normalize(light_dir + view_dir);
      let specular = light.specular * pow(max(dot(normal, halfway), 0.0), shininess) * spec_color;
      // Only the first light casts the (directional) shadow.
      let s = select(0.0, shadow, i == 0u);
      final_color = final_color + ambient + (1.0 - s) * (diffuse + specular);
    }
  }

  if (!OUTPUT_IS_SRGB) {
    final_color = linear_to_srgb(clamp(final_color, vec3<f32>(0.0), vec3<f32>(1.0)));
  }
  return vec4<f32>(final_color, tex_color.a);
}
)wgsl";
} // namespace iavis::wgsl3d
