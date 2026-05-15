// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the PolyForm Noncommercial License 1.0.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://polyformproject.org/licenses/noncommercial/1.0.0>.

#include <iavis_internal.hpp>

namespace iavis
{
  static constexpr const char *SHADOW_PASS_VERTEX_SHADER = R"(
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
   InstanceData context = instances[gl_InstanceIndex];
   vec4 world_pos = context.model_matrix * vec4(in_position_u.xyz, 1.0);
   gl_Position = per_frame_data.light_space_matrix * world_pos;
}
)";

  static constexpr const char *SHADOW_PASS_FRAGMENT_SHADER = R"(
#version 450
void main() {}
)";

  static constexpr const char *MAIN_PASS_VERTEX_SHADER = R"(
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
   InstanceData context = instances[gl_InstanceIndex];
   vec4 world_pos = context.model_matrix * vec4(in_position_u.xyz, 1.0);
   out_frag_pos = world_pos.xyz;
   mat3 normal_matrix = mat3(context.normal_matrix_col0.xyz, context.normal_matrix_col1.xyz, context.normal_matrix_col2.xyz);
   out_normal = normal_matrix * in_normal_v.xyz;
   out_uv = vec2(in_position_u.w, in_normal_v.w);
   out_material_index = context.material_index;
   out_view_pos = (inverse(per_frame_data.view) * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
   out_light_space_pos = per_frame_data.light_space_matrix * world_pos;
   gl_Position = per_frame_data.projection * per_frame_data.view * world_pos;
}
)";

  static constexpr const char *MAIN_PASS_FRAGMENT_SHADER = R"(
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
        
    float closest_depth = texture(shadow_map, proj_coords.xy).r;
    float current_depth = proj_coords.z;
    
    float bias = per_frame_data.shadow_bias;
    float shadow = current_depth - bias > closest_depth ? 1.0 : 0.0;
    
    return shadow;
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

  auto create_pipelines(Context &context) -> Result<void>
  {
    AU_TRY_DISCARD(ghi::create_buffers(context->device,
                                       {
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(PerFrameUBO),
                                               .usage = ghi::EBufferUsage::FrameBoundUniform,
                                               .cpu_visible = true,
                                           },
                                           ghi::BufferDesc{
                                               .size_bytes = sizeof(InstanceData) * context->max_instances,
                                               .usage = ghi::EBufferUsage::FrameBoundStorage,
                                               .cpu_visible = true,
                                           },
                                       },
                                       {&context->per_frame_ubo, &context->instance_ssbo}));

    AU_TRY_DISCARD(ghi::create_binding_layouts(
        context->device,
        {
            {
                ghi::BindingLayoutEntry{
                    .binding = 0,
                    .count = context->max_textures,
                    .visibility = ghi::EShaderStage::Fragment,
                    .type = ghi::EDescriptorType::CombinedImageSampler,
                },
                ghi::BindingLayoutEntry{
                    .binding = 1,
                    .count = 1,
                    .visibility = ghi::EShaderStage::Fragment,
                    .type = ghi::EDescriptorType::StorageBuffer,
                },
                ghi::BindingLayoutEntry{
                    .binding = 2,
                    .count = 1,
                    .visibility = ghi::EShaderStage::Fragment,
                    .type = ghi::EDescriptorType::CombinedImageSampler,
                },
            },
            {
                ghi::BindingLayoutEntry{
                    .binding = 0,
                    .count = 1,
                    .visibility = static_cast<ghi::EShaderStage>(static_cast<u32>(ghi::EShaderStage::Vertex) |
                                                                 static_cast<u32>(ghi::EShaderStage::Fragment)),
                    .type = ghi::EDescriptorType::UniformBuffer,
                },
                ghi::BindingLayoutEntry{
                    .binding = 1,
                    .count = 1,
                    .visibility = ghi::EShaderStage::Vertex,
                    .type = ghi::EDescriptorType::StorageBuffer,
                },
            },
        },
        {&context->global_ubo_layout, &context->per_frame_ubo_layout}));

    AU_TRY_DISCARD(ghi::create_descriptor_tables(context->device, true, context->per_frame_ubo_layout,
                                                 {&context->per_frame_descriptor_table}));

    AU_TRY_VAR(main_pass_vertex_shader, ghi::utils::create_shader_from_glsl(context->device, MAIN_PASS_VERTEX_SHADER,
                                                                            ghi::EShaderStage::Vertex));
    AU_TRY_VAR(main_pass_fragment_shader, ghi::utils::create_shader_from_glsl(
                                              context->device, MAIN_PASS_FRAGMENT_SHADER, ghi::EShaderStage::Fragment));

    AU_TRY_VAR(main_pass_pipeline,
               ghi::create_graphics_pipeline(
                   context->device,
                   {
                       .vertex_shader = main_pass_vertex_shader,
                       .fragment_shader = main_pass_fragment_shader,

                       .cull_mode = ghi::ECullMode::Back, // Flipped to Back due to Vulkan Y-flip in projection

                       .binding_layouts = {context->global_ubo_layout, context->per_frame_ubo_layout},
                       .vertex_bindings =
                           {
                               {
                                   .binding = 0,
                                   .stride = sizeof(GeometryVertex),
                                   .input_rate = ghi::EInputRate::Vertex,
                               },
                           },
                       .vertex_attributes =
                           {
                               {.location = 0, .binding = 0, .format = ghi::EFormat::R32G32B32A32Float, .offset = 0},
                               {.location = 1,
                                .binding = 0,
                                .format = ghi::EFormat::R32G32B32A32Float,
                                .offset = sizeof(glm::vec4)},
                           },
                   }));
    context->main_pass_pipeline = main_pass_pipeline;

    AU_TRY_VAR(shadow_pass_vertex_shader, ghi::utils::create_shader_from_glsl(
                                              context->device, SHADOW_PASS_VERTEX_SHADER, ghi::EShaderStage::Vertex));
    AU_TRY_VAR(
        shadow_pass_fragment_shader,
        ghi::utils::create_shader_from_glsl(context->device, SHADOW_PASS_FRAGMENT_SHADER, ghi::EShaderStage::Fragment));

    const ghi::EFormat shadow_color_format = ghi::EFormat::R8G8B8A8Unorm;

    AU_TRY_VAR(shadow_pass_pipeline,
               ghi::create_graphics_pipeline(
                   context->device,
                   {
                       .vertex_shader = shadow_pass_vertex_shader,
                       .fragment_shader = shadow_pass_fragment_shader,

                       .depth_target_format = ghi::EFormat::D32Sfloat,
                       .color_target_formats = {&shadow_color_format, 1},
                       .enable_depth_test = true,
                       .cull_mode = ghi::ECullMode::Back, // or Front for peter panning
                       .blend_mode = ghi::EBlendMode::Opaque,

                       .binding_layouts = {context->global_ubo_layout, context->per_frame_ubo_layout},
                       .vertex_bindings =
                           {
                               {
                                   .binding = 0,
                                   .stride = sizeof(GeometryVertex),
                                   .input_rate = ghi::EInputRate::Vertex,
                               },
                           },
                       .vertex_attributes =
                           {
                               {.location = 0, .binding = 0, .format = ghi::EFormat::R32G32B32A32Float, .offset = 0},
                               {.location = 1,
                                .binding = 0,
                                .format = ghi::EFormat::R32G32B32A32Float,
                                .offset = sizeof(glm::vec4)},
                           },
                   }));
    context->shadow_pass_pipeline = shadow_pass_pipeline;

    ghi::destroy_shaders(context->device, {main_pass_vertex_shader, main_pass_fragment_shader,
                                           shadow_pass_vertex_shader, shadow_pass_fragment_shader});

    ghi::ImageDesc shadow_map_desc{.width = 2048,
                                   .height = 2048,
                                   .format = ghi::EFormat::D32Sfloat,
                                   .usage = ghi::EImageUsage::DepthTarget | ghi::EImageUsage::Sampled,
                                   .debug_name = "ShadowMap"};
    AU_TRY_DISCARD(ghi::create_images(context->device, {&shadow_map_desc, 1}, {&context->shadow_map}));

    ghi::ImageDesc shadow_dummy_color_desc{.width = 2048,
                                           .height = 2048,
                                           .format = ghi::EFormat::R8G8B8A8Unorm,
                                           .usage = ghi::EImageUsage::ColorTarget,
                                           .debug_name = "ShadowDummyColor"};
    AU_TRY_DISCARD(ghi::create_images(context->device, {&shadow_dummy_color_desc, 1}, {&context->shadow_dummy_color}));

    ghi::SamplerDesc shadow_sampler_desc{.linear_filter = 1, .repeat_uv = 0, .debug_name = "ShadowSampler"};
    AU_TRY_DISCARD(ghi::create_samplers(context->device, {&shadow_sampler_desc, 1}, {&context->shadow_sampler}));

    ghi::update_descriptor_tables(context->device, {
                                                       {
                                                           .table = context->per_frame_descriptor_table,
                                                           .binding = 0,
                                                           .array_element = 0,

                                                           .buffer = context->per_frame_ubo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
                                                       },
                                                       {
                                                           .table = context->per_frame_descriptor_table,
                                                           .binding = 1,
                                                           .array_element = 0,

                                                           .buffer = context->instance_ssbo,
                                                           .buffer_offset = 0,
                                                           .buffer_range = 0,
                                                       },
                                                   });

    return {};
  }
} // namespace iavis