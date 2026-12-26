// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.


// The shaders of the 3D renderer for Vulkan. iavis3d_shaders_wgsl.hpp has those for WebGPU, and says what is different.
// Included after `import auxid;`.

#pragma once

namespace iavis::glsl3d
{
  using namespace au;

  inline constexpr StringView SHADOW_PASS_VERTEX_SHADER = R"(
#version 450

layout(location = 0) in vec4 in_position_u;
layout(location = 1) in vec4 in_normal_v;

struct LightData {
    vec3 position;
    float _pad0;
    vec3 ambient;
    float _pad1;
    vec3 diffuse;
    float _pad2;
    vec3 specular;
    float _pad3;
};

layout(set = 0, binding = 0) uniform PerFrameUBO_T {
    mat4 view;
    mat4 projection;
    mat4 light_space_matrix;
    LightData lights[4];
    uint light_count;
    uint shadow_mapping_enabled;
    float shadow_bias;
    uint _pad[1];
} per_frame_data;

struct InstanceData {
    mat4 model_matrix;
    vec4 normal_matrix_col0;
    vec4 normal_matrix_col1;
    vec4 normal_matrix_col2;
    uint material_index;
    uint _pad0[3];
};

layout(set = 0, binding = 1) readonly buffer InstanceDataBuffer {
    InstanceData instances[];
};

void main() {
   InstanceData instance = instances[gl_InstanceIndex];
   vec4 world_pos = instance.model_matrix * vec4(in_position_u.xyz, 1.0);
   gl_Position = per_frame_data.light_space_matrix * world_pos;
}
)";

  inline constexpr StringView SHADOW_PASS_FRAGMENT_SHADER = R"(
#version 450
void main() {}
)";

  inline constexpr StringView MAIN_PASS_VERTEX_SHADER = R"(
#version 450

layout(location = 0) in vec4 in_position_u;
layout(location = 1) in vec4 in_normal_v;

layout(location = 0) out vec3 out_frag_pos;
layout(location = 1) out vec3 out_normal;
layout(location = 2) out vec2 out_uv;
layout(location = 3) out flat uint out_material_index;
layout(location = 4) out vec3 out_view_pos;
layout(location = 5) out vec4 out_light_space_pos;

struct LightData {
    vec3 position;
    float _pad0;
    vec3 ambient;
    float _pad1;
    vec3 diffuse;
    float _pad2;
    vec3 specular;
    float _pad3;
};

layout(set = 1, binding = 0) uniform PerFrameUBO_T {
    mat4 view;
    mat4 projection;
    mat4 light_space_matrix;
    LightData lights[4];
    uint light_count;
    uint shadow_mapping_enabled;
    float shadow_bias;
    uint _pad[1];
} per_frame_data;

struct InstanceData {
    mat4 model_matrix;
    vec4 normal_matrix_col0;
    vec4 normal_matrix_col1;
    vec4 normal_matrix_col2;
    uint material_index;
    uint _pad0[3];
};

layout(set = 1, binding = 1) readonly buffer InstanceDataBuffer {
    InstanceData instances[];
};

void main() {
   InstanceData instance = instances[gl_InstanceIndex];
   vec4 world_pos = instance.model_matrix * vec4(in_position_u.xyz, 1.0);
   out_frag_pos = world_pos.xyz;
   mat3 normal_matrix = mat3(instance.normal_matrix_col0.xyz, instance.normal_matrix_col1.xyz, instance.normal_matrix_col2.xyz);
   out_normal = normal_matrix * in_normal_v.xyz;
   out_uv = vec2(in_position_u.w, in_normal_v.w);
   out_material_index = instance.material_index;
   out_view_pos = (inverse(per_frame_data.view) * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
   out_light_space_pos = per_frame_data.light_space_matrix * world_pos;
   gl_Position = per_frame_data.projection * per_frame_data.view * world_pos;
}
)";

  inline constexpr StringView MAIN_PASS_FRAGMENT_SHADER = R"(
#version 450
#extension GL_EXT_nonuniform_qualifier : enable

layout(location = 0) in vec3 in_frag_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in flat uint in_material_index;
layout(location = 4) in vec3 in_view_pos;
layout(location = 5) in vec4 in_light_space_pos;

layout(location = 0) out vec4 out_color;

struct Material {
    uint diffuse_index;
    uint specular_index;
    uint ambient_color;
    uint diffuse_color;
    uint specular_color;
    float shininess;
};

struct LightData {
    vec3 position;
    float _pad0;
    vec3 ambient;
    float _pad1;
    vec3 diffuse;
    float _pad2;
    vec3 specular;
    float _pad3;
};

layout(set = 1, binding = 0) uniform PerFrameUBO_T {
    mat4 view;
    mat4 projection;
    mat4 light_space_matrix;
    LightData lights[4];
    uint light_count;
    uint shadow_mapping_enabled;
    float shadow_bias;
    uint _pad[1];
} per_frame_data;

layout(set = 0, binding = 0) uniform sampler2D global_textures[];

layout(set = 0, binding = 1) readonly buffer MaterialStorageBuffer {
    Material materials[];
};

layout(set = 0, binding = 2) uniform sampler2D shadow_map;

vec3 unpack_color(uint packed) {
    return vec3(
        float((packed >> 16) & 0xFF) / 255.0,
        float((packed >> 8) & 0xFF) / 255.0,
        float(packed & 0xFF) / 255.0
    );
}

float calculate_shadow(vec4 light_space_pos) {
    vec3 proj_coords = light_space_pos.xyz / light_space_pos.w;
    proj_coords.xy = proj_coords.xy * 0.5 + 0.5; // Transform to [0,1] range
    
    // Check if outside shadow map
    if(proj_coords.z > 1.0 || proj_coords.x < 0.0 || proj_coords.x > 1.0 || proj_coords.y < 0.0 || proj_coords.y > 1.0)
        return 0.0;
        
    // The map has depths, which are not linear. The bias is a distance, so compare distances. The numbers are those of
    // LIGHT_NEAR and LIGHT_FAR.
    float depth = texture(shadow_map, proj_coords.xy).r;
    float closest_distance = 0.1 * 100.0 / (100.0 - depth * (100.0 - 0.1));
    return light_space_pos.w - per_frame_data.shadow_bias > closest_distance ? 1.0 : 0.0;
}

void main() {
    vec4 tex_color = texture(global_textures[nonuniformEXT(materials[in_material_index].diffuse_index)], in_uv);
    vec3 base_color = unpack_color(materials[in_material_index].diffuse_color) * tex_color.rgb;
    
    vec3 normal = normalize(in_normal);
    vec3 view_dir = normalize(in_view_pos - in_frag_pos);
    
    vec3 final_color = vec3(0.0);
    float shininess = materials[in_material_index].shininess > 0.0 ? materials[in_material_index].shininess : 32.0;
    vec3 spec_color = unpack_color(materials[in_material_index].specular_color);
    if (spec_color.x == 0.0 && spec_color.y == 0.0 && spec_color.z == 0.0) spec_color = vec3(1.0); // Default to white specular if not set
    
    if (per_frame_data.light_count == 0) {
        final_color = base_color;
    } else {
        float shadow = per_frame_data.shadow_mapping_enabled == 1 ? calculate_shadow(in_light_space_pos) : 0.0;
        
        for (uint i = 0; i < per_frame_data.light_count; ++i) {
            LightData light = per_frame_data.lights[i];
            
            // Ambient
            vec3 ambient = light.ambient * base_color;
            
            // Diffuse
            vec3 light_dir = normalize(light.position - in_frag_pos);
            float diff = max(dot(normal, light_dir), 0.0);
            vec3 diffuse = light.diffuse * diff * base_color;
            
            // Specular
            vec3 halfway_dir = normalize(light_dir + view_dir);
            float spec = pow(max(dot(normal, halfway_dir), 0.0), shininess);
            vec3 specular = light.specular * spec * spec_color;
            
            // Shadow only applies to the first light (directional shadow)
            float current_shadow = (i == 0) ? shadow : 0.0;
            
            final_color += ambient + (1.0 - current_shadow) * (diffuse + specular);
        }
    }
    
    out_color = vec4(final_color, tex_color.a);
}
)";
} // namespace iavis::glsl3d
