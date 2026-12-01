// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#pragma once

// Complete Vulkan GLSL 450 shader equivalents of canvas2d_shaders_wgsl.hpp
// compiled at runtime via IAGHI's ghi::utils::create_shader_from_glsl().
namespace iavis::canvas2d_glsl
{

inline constexpr const char *COMMON_TYPES_GLSL = R"glsl(
#version 450

layout(set = 0, binding = 0) uniform CameraUniforms {
  float origin_x;
  float origin_y;
  float zoom;
  float viewport_w;
  float viewport_h;
  float dpr;
  uint lod_level;
  uint card_count;
  uint bezier_count;
  uint selected_card;
  uint hovered_card;
  uint max_vis_cards;
  uint max_vis_markers;
  uint max_vis_beziers;
  float frustum_min_x;
  float frustum_min_y;
  float frustum_max_x;
  float frustum_max_y;
  float time_sec;
  float sdf_px_range;
  uint selected_bezier;
  uint hovered_marker;
  uint snap_marker;
  uint dragging_card;
  uint prim_count;
  uint max_vis_prims;
  uint output_is_srgb;
  uint pad1;
} cam;

struct Card2D {
  float x, y, w, h;
  uint header_rgba, flags, marker_start, marker_count;
};

struct Marker2D {
  float world_x, world_y;
  uint rgba, marker_flags;
};

struct Bezier2D {
  float x0, y0, x1, y1;
  uint rgba, src_card, dst_card, flags;
};

struct Primitive2D {
  float x, y, w, h;
  uint fill_rgba, border_rgba, params, z_order;
};

struct Cluster2D {
  float min_x, min_y, max_x, max_y;
  uint avg_rgba, item_count;
  float density;
  uint pad;
};

struct GlyphQuad {
  float x, y, w, h;
  uint uv_min, uv_max, rgba, owner_id;
};

vec4 unpack_rgba(uint packed) {
  return vec4(
    float(packed & 0xFFu) / 255.0,
    float((packed >> 8u) & 0xFFu) / 255.0,
    float((packed >> 16u) & 0xFFu) / 255.0,
    float((packed >> 24u) & 0xFFu) / 255.0
  );
}

// Vulkan clip-space Y points downward (+Y down, matching CSS screen coordinates!)
vec2 world_to_ndc(float wx, float wy) {
  float sx = (wx - cam.origin_x) * cam.zoom;
  float sy = (wy - cam.origin_y) * cam.zoom;
  return vec2((sx / cam.viewport_w) * 2.0 - 1.0, (sy / cam.viewport_h) * 2.0 - 1.0);
}

float card_depth_step() {
  uint total = max(cam.card_count, cam.prim_count);
  return 0.46 / float(max(total + 2u, 1000u));
}

float card_surface_z(uint card_idx) {
  if (card_idx == 0xFFFFFFFFu) return 0.015;
  bool is_top = (card_idx == cam.selected_card) || (card_idx == cam.dragging_card);
  uint total = max(cam.card_count, cam.prim_count);
  float rank = is_top ? float(total + 1u) : float(card_idx);
  return 0.49 - rank * card_depth_step();
}

float card_detail_z(uint card_idx) {
  if (card_idx == 0xFFFFFFFFu) return 0.010;
  return card_surface_z(card_idx) - 0.35 * card_depth_step();
}

float bezier_z(uint edge_idx, bool is_priority) {
  if (is_priority) return 0.525;
  float total = float(max(cam.bezier_count + 2u, 1000u));
  return 0.94 - (float(edge_idx) / total) * 0.40;
}

// The palette is authored as sRGB-encoded colours. When the render target is an sRGB format the GPU
// encodes on write, so decode first or everything comes out washed out.
vec3 srgb_to_linear(vec3 c) {
  vec3 lo = c / 12.92;
  vec3 hi = pow((c + vec3(0.055)) / 1.055, vec3(2.4));
  return mix(hi, lo, lessThanEqual(c, vec3(0.04045)));
}

vec4 encode_output(vec4 c) {
  if (cam.output_is_srgb != 0u) return vec4(srgb_to_linear(clamp(c.rgb, vec3(0.0), vec3(1.0))), c.a);
  return c;
}

float sd_rounded_box(vec2 p, vec2 b, float r) {
  float cr = min(r, min(b.x, b.y));
  vec2 q = abs(p) - b + vec2(cr);
  return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - cr;
}

float sd_segment(vec2 p, vec2 a, vec2 b) {
  vec2 pa = p - a;
  vec2 ba = b - a;
  float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
  return length(pa - ba * h);
}
)glsl";

inline constexpr const char *CULL_BINDINGS_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer CardBuf { Card2D cards[]; };
layout(std430, set = 0, binding = 2) readonly buffer BezierBuf { Bezier2D beziers[]; };
layout(std430, set = 0, binding = 3) readonly buffer PrimBuf { Primitive2D prims[]; };
layout(std430, set = 0, binding = 4) buffer VisCardBuf { uint vis_cards[]; };
layout(std430, set = 0, binding = 5) buffer VisMarkerBuf { uint vis_markers[]; };
layout(std430, set = 0, binding = 6) buffer VisBezierBuf { uint vis_beziers[]; };
layout(std430, set = 0, binding = 7) buffer VisPrimBuf { uint vis_prims[]; };
layout(std430, set = 0, binding = 8) buffer IndirectBuf { uint indirect[16]; };
)glsl";

inline constexpr const char *CS_RESET_INDIRECT_GLSL = R"glsl(
layout(local_size_x = 1) in;
void main() {
  indirect[0] = 6u; indirect[1] = 0u; indirect[2] = 0u; indirect[3] = 0u;
  indirect[4] = 6u; indirect[5] = 0u; indirect[6] = 0u; indirect[7] = 0u;
  indirect[8] = (cam.lod_level == 0u) ? 144u : 6u;
  indirect[9] = 0u; indirect[10] = 0u; indirect[11] = 0u;
  indirect[12] = 6u; indirect[13] = 0u; indirect[14] = 0u; indirect[15] = 0u;
}
)glsl";

inline constexpr const char *CS_CULL_CARDS_GLSL = R"glsl(
layout(local_size_x = 256) in;
void main() {
  if (cam.lod_level >= 2u) return;
  uint idx = gl_GlobalInvocationID.x;
  if (idx >= cam.card_count) return;
  Card2D c = cards[idx];
  if ((c.flags & 16u) != 0u) return;
  if (c.x + c.w < cam.frustum_min_x || c.x > cam.frustum_max_x ||
      c.y + c.h < cam.frustum_min_y || c.y > cam.frustum_max_y) return;

  uint slot = atomicAdd(indirect[1], 1u);
  if (slot < cam.max_vis_cards) vis_cards[slot] = idx;

  if (cam.lod_level == 0u && c.marker_count > 0u) {
    uint mbase = atomicAdd(indirect[5], c.marker_count);
    for (uint k = 0u; k < c.marker_count; ++k) {
      uint mslot = mbase + k;
      if (mslot < cam.max_vis_markers) vis_markers[mslot] = c.marker_start + k;
    }
  }
}
)glsl";

inline constexpr const char *CS_CULL_BEZIERS_GLSL = R"glsl(
layout(local_size_x = 256) in;
void main() {
  if (cam.lod_level >= 2u) return;
  uint idx = gl_GlobalInvocationID.x;
  if (idx >= cam.bezier_count) return;
  Bezier2D e = beziers[idx];
  if ((e.flags & 2u) != 0u) return;

  float dx = max(abs(e.x1 - e.x0) * 0.5, 40.0);
  float min_x = min(min(e.x0, e.x1), min(e.x0 + dx, e.x1 - dx)) - 4.0;
  float max_x = max(max(e.x0, e.x1), max(e.x0 + dx, e.x1 - dx)) + 4.0;
  float min_y = min(e.y0, e.y1) - 4.0;
  float max_y = max(e.y0, e.y1) + 4.0;

  if (max_x < cam.frustum_min_x || min_x > cam.frustum_max_x ||
      max_y < cam.frustum_min_y || min_y > cam.frustum_max_y) return;
  if (cam.lod_level == 1u && max(max_x - min_x, max_y - min_y) * cam.zoom < 3.0) return;

  uint slot = atomicAdd(indirect[9], 1u);
  if (slot < cam.max_vis_beziers) vis_beziers[slot] = idx;
}
)glsl";

inline constexpr const char *CS_CULL_PRIMS_GLSL = R"glsl(
layout(local_size_x = 256) in;
void main() {
  if (cam.lod_level >= 2u) return;
  uint idx = gl_GlobalInvocationID.x;
  if (idx >= cam.prim_count) return;
  Primitive2D p = prims[idx];
  if ((p.params & (1u << 20u)) != 0u) return;

  uint kind = p.params & 0xFu;
  float min_x = p.x, min_y = p.y, max_x = p.x + p.w, max_y = p.y + p.h;
  if (kind == 5u) {
    min_x = min(p.x, p.w) - 8.0; max_x = max(p.x, p.w) + 8.0;
    min_y = min(p.y, p.h) - 8.0; max_y = max(p.y, p.h) + 8.0;
  }
  if (max_x < cam.frustum_min_x || min_x > cam.frustum_max_x ||
      max_y < cam.frustum_min_y || min_y > cam.frustum_max_y) return;

  uint slot = atomicAdd(indirect[13], 1u);
  if (slot < cam.max_vis_prims) vis_prims[slot] = idx;
}
)glsl";

inline constexpr const char *CS_CLAMP_INDIRECT_GLSL = R"glsl(
layout(local_size_x = 1) in;
void main() {
  if (indirect[1] > cam.max_vis_cards) indirect[1] = cam.max_vis_cards;
  if (indirect[5] > cam.max_vis_markers) indirect[5] = cam.max_vis_markers;
  if (indirect[9] > cam.max_vis_beziers) indirect[9] = cam.max_vis_beziers;
  if (indirect[13] > cam.max_vis_prims) indirect[13] = cam.max_vis_prims;
}
)glsl";

inline constexpr const char *VS_GRID_GLSL = R"glsl(
layout(location = 0) out vec2 out_screen_px;
void main() {
  vec2 pts[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
  vec2 p = pts[gl_VertexIndex];
  gl_Position = vec4(p, 0.99, 1.0);
  out_screen_px = vec2((p.x * 0.5 + 0.5) * cam.viewport_w, (p.y * 0.5 + 0.5) * cam.viewport_h);
}
)glsl";

inline constexpr const char *FS_GRID_GLSL = R"glsl(
layout(location = 0) in vec2 in_screen_px;
layout(location = 0) out vec4 out_color;
float grid_line_layer(vec2 wp, float spacing, float zoom) {
  float px_sp = spacing * zoom;
  if (px_sp < 10.0) return 0.0;
  float fi = smoothstep(10.0, 32.0, px_sp);
  float fo = 1.0 - smoothstep(420.0, 900.0, px_sp);
  vec2 nearest = round(wp / spacing) * spacing;
  vec2 dist_px = abs(wp - nearest) * zoom;
  float lx = 1.0 - smoothstep(0.35, 1.15, dist_px.x);
  float ly = 1.0 - smoothstep(0.35, 1.15, dist_px.y);
  return max(lx, ly) * fi * fo;
}
float grid_dot_layer(vec2 wp, float spacing, float zoom, float dot_px) {
  float px_sp = spacing * zoom;
  if (px_sp < 28.0) return 0.0;
  float fi = smoothstep(28.0, 72.0, px_sp);
  float fo = 1.0 - smoothstep(700.0, 1400.0, px_sp);
  vec2 nearest = round(wp / spacing) * spacing;
  float dist_px = length(wp - nearest) * zoom;
  return (1.0 - smoothstep(dot_px - 0.55, dot_px + 0.55, dist_px)) * fi * fo;
}
void main() {
  vec2 wp = vec2(cam.origin_x + in_screen_px.x / cam.zoom, cam.origin_y + in_screen_px.y / cam.zoom);
  vec2 uvn = in_screen_px / max(vec2(cam.viewport_w, cam.viewport_h), vec2(1.0)) - vec2(0.5);
  float vig = clamp(dot(uvn, uvn) * 1.45, 0.0, 1.0);
  vec3 col = mix(vec3(0.049, 0.056, 0.075), vec3(0.029, 0.034, 0.047), vig);
  float g0 = grid_line_layer(wp, 20.0, cam.zoom) * 0.055;
  float g1 = grid_line_layer(wp, 100.0, cam.zoom) * 0.125;
  float g2 = grid_line_layer(wp, 500.0, cam.zoom) * 0.145;
  float g3 = grid_line_layer(wp, 2500.0, cam.zoom) * 0.145;
  float g4 = grid_line_layer(wp, 12500.0, cam.zoom) * 0.130;
  col = mix(col, vec3(0.42, 0.50, 0.65), clamp(max(max(g0, g1), max(max(g2, g3), g4)), 0.0, 0.22));
  float d1 = grid_dot_layer(wp, 100.0, cam.zoom, 1.45) * 0.36;
  float d2 = grid_dot_layer(wp, 500.0, cam.zoom, 1.60) * 0.38;
  float d3 = grid_dot_layer(wp, 2500.0, cam.zoom, 1.70) * 0.38;
  col = mix(col, vec3(0.52, 0.62, 0.78), clamp(max(d1, max(d2, d3)), 0.0, 0.42));
  col = mix(col, vec3(0.34, 0.54, 0.85), (1.0 - smoothstep(0.4, 1.35, abs(wp.x) * cam.zoom)) * 0.22);
  col = mix(col, vec3(0.34, 0.54, 0.85), (1.0 - smoothstep(0.4, 1.35, abs(wp.y) * cam.zoom)) * 0.22);
  out_color = encode_output(vec4(col, 1.0));
}
)glsl";

inline constexpr const char *VS_CLUSTER_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer ClusterBuf { Cluster2D clusters[]; };
layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec2 out_size_px;
layout(location = 2) out vec4 out_col;
layout(location = 3) out float out_density;
void main() {
  Cluster2D c = clusters[gl_InstanceIndex];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 uv = corners[gl_VertexIndex];
  float min_w = 2.5 / cam.zoom;
  float w = max(c.max_x - c.min_x, min_w);
  float h = max(c.max_y - c.min_y, min_w);
  float cx = 0.5 * (c.min_x + c.max_x);
  float cy = 0.5 * (c.min_y + c.max_y);
  gl_Position = vec4(world_to_ndc((cx - 0.5 * w) + uv.x * w, (cy - 0.5 * h) + uv.y * h), 0.5, 1.0);
  out_uv = uv;
  out_size_px = vec2(w * cam.zoom, h * cam.zoom);
  out_col = unpack_rgba(c.avg_rgba);
  out_density = c.density;
}
)glsl";

inline constexpr const char *FS_CLUSTER_GLSL = R"glsl(
layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec2 in_size_px;
layout(location = 2) in vec4 in_col;
layout(location = 3) in float in_density;
layout(location = 0) out vec4 out_color;
void main() {
  vec2 p = (in_uv - 0.5) * in_size_px;
  vec2 half_s = max(in_size_px * 0.5 - 0.5, vec2(0.5));
  float d = sd_rounded_box(p, half_s, min(3.0, min(half_s.x, half_s.y)));
  float alpha = 1.0 - smoothstep(-0.6, 0.6, d);
  if (alpha <= 0.01) discard;
  float border = smoothstep(-1.6, -0.4, d);
  float heat = clamp(in_density * 1.15, 0.25, 1.0);
  vec3 body = mix(vec3(0.10, 0.14, 0.20), in_col.rgb * 1.15 + vec3(0.08, 0.12, 0.18), heat);
  vec3 bcol = min(in_col.rgb * 1.45 + vec3(0.2), vec3(1.0));
  out_color = encode_output(vec4(mix(body, bcol, border * 0.7), alpha * (0.68 + 0.28 * heat)));
}
)glsl";

inline constexpr const char *VS_BEZIER_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer BezierBuf { Bezier2D beziers[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisBezierBuf { uint vis_beziers[]; };
layout(location = 0) out float out_side;
layout(location = 1) out vec4 out_col;
layout(location = 2) out float out_half_w;
layout(location = 3) out float out_t;
layout(location = 4) flat out uint out_hi;
vec2 eval_bez(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
  float mt = 1.0 - t;
  return (mt*mt*mt)*p0 + (3.0*mt*mt*t)*p1 + (3.0*mt*t*t)*p2 + (t*t*t)*p3;
}
vec2 eval_tan(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
  float mt = 1.0 - t;
  return 3.0*mt*mt*(p1-p0) + 6.0*mt*t*(p2-p1) + 3.0*t*t*(p3-p2);
}
void main() {
  uint eidx = vis_beziers[gl_InstanceIndex];
  Bezier2D e = beziers[eidx];
  uint num_segs = (cam.lod_level == 0u) ? 24u : 1u;
  uint seg = uint(gl_VertexIndex) / 6u;
  uint corner = uint(gl_VertexIndex) % 6u;
  uint t_sel[6] = uint[6](0u, 1u, 0u, 1u, 1u, 0u);
  float s_sel[6] = float[6](-1.0, -1.0, 1.0, -1.0, 1.0, 1.0);
  float t = float(seg + t_sel[corner]) / float(num_segs);
  float side = s_sel[corner];
  vec2 p0 = vec2(e.x0, e.y0), p3 = vec2(e.x1, e.y1);
  vec2 pos_w, tan_w;
  if (cam.lod_level == 0u) {
    float dx = max(abs(e.x1 - e.x0) * 0.5, 40.0);
    vec2 p1 = vec2(e.x0 + dx, e.y0), p2 = vec2(e.x1 - dx, e.y1);
    pos_w = eval_bez(p0, p1, p2, p3, t);
    tan_w = eval_tan(p0, p1, p2, p3, t);
  } else {
    pos_w = mix(p0, p3, t);
    tan_w = p3 - p0;
  }
  vec2 dir = tan_w / max(length(tan_w), 1e-4);
  vec2 normal = vec2(-dir.y, dir.x);
  bool esel = (cam.selected_bezier != 0xFFFFFFFFu) && (eidx == cam.selected_bezier);
  bool csel = ((e.flags & 1u) != 0u) ||
              ((cam.selected_card != 0xFFFFFFFFu) && (e.src_card == cam.selected_card || e.dst_card == cam.selected_card));
  bool chov = (cam.hovered_card != 0xFFFFFFFFu) && (e.src_card == cam.hovered_card || e.dst_card == cam.hovered_card);
  bool prio = esel || csel || chov;
  float base_h = (cam.lod_level == 0u) ? max(1.15, 1.40 * min(cam.zoom, 1.6)) : 0.90;
  float hw = esel ? (base_h + 1.85) : ((csel || chov) ? (base_h + 0.9) : base_h);
  float pad = 1.2 + ((cam.lod_level == 0u) ? 1.15 : 0.0);
  vec2 fw = pos_w + normal * (side * (hw + pad) / cam.zoom);
  vec4 col = unpack_rgba(e.rgba);
  if (esel || csel) col = vec4(1.0, 0.843, 0.0, 1.0);
  else if (chov) col = vec4(min(col.rgb * 1.4 + vec3(0.2), vec3(1.0)), 1.0);
  else col.a = (cam.lod_level == 1u) ? 0.72 : 0.96;
  gl_Position = vec4(world_to_ndc(fw.x, fw.y), bezier_z(eidx, prio), 1.0);
  out_side = side * (hw + pad);
  out_col = col;
  out_half_w = hw;
  out_t = t;
  out_hi = (esel || csel) ? 1u : 0u;
}
)glsl";

inline constexpr const char *FS_BEZIER_GLSL = R"glsl(
layout(location = 0) in float in_side;
layout(location = 1) in vec4 in_col;
layout(location = 2) in float in_half_w;
layout(location = 3) in float in_t;
layout(location = 4) flat in uint in_hi;
layout(location = 0) out vec4 out_color;
void main() {
  float d = abs(in_side);
  if (cam.lod_level == 0u) {
    float ow = in_half_w + 1.15;
    float ocov = 1.0 - smoothstep(ow - 0.55, ow + 0.55, d);
    if (ocov <= 0.16) discard;
    float cm = 1.0 - smoothstep(in_half_w - 0.55, in_half_w + 0.55, d);
    vec3 crgb = in_col.rgb;
    if (in_hi != 0u) crgb *= (0.88 + 0.12 * sin((in_t * 14.0 - cam.time_sec * 5.0) * 3.14159));
    out_color = encode_output(vec4(mix(vec3(0.032, 0.038, 0.052), crgb, cm), mix(0.78, in_col.a, cm) * ocov));
    return;
  }
  float cov = 1.0 - smoothstep(in_half_w - 0.60, in_half_w + 0.60, d);
  if (cov <= 0.16) discard;
  out_color = encode_output(vec4(in_col.rgb, in_col.a * cov));
}
)glsl";

inline constexpr const char *VS_CARD_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer CardBuf { Card2D cards[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisCardBuf { uint vis_cards[]; };
layout(location = 0) out vec2 out_local;
layout(location = 1) out vec2 out_size;
layout(location = 2) out vec4 out_hdr;
layout(location = 3) flat out uint out_state;
void main() {
  uint cidx = vis_cards[gl_InstanceIndex];
  Card2D n = cards[cidx];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 uv = corners[gl_VertexIndex];
  float pad = 1.5 / cam.zoom;
  vec2 lp = vec2(mix(-pad, n.w + pad, uv.x), mix(-pad, n.h + pad, uv.y));
  uint st = 0u;
  if (cidx == cam.selected_card || (n.flags & 4u) != 0u) st |= 1u;
  if (cidx == cam.hovered_card) st |= 2u;
  if ((n.flags & 1u) != 0u) st |= 4u;
  if ((n.flags & 2u) != 0u) st |= 8u;
  if (cidx == cam.dragging_card) st |= 16u;
  gl_Position = vec4(world_to_ndc(n.x + lp.x, n.y + lp.y), card_surface_z(cidx), 1.0);
  out_local = lp; out_size = vec2(n.w, n.h); out_hdr = unpack_rgba(n.header_rgba); out_state = st;
}
)glsl";

inline constexpr const char *FS_CARD_GLSL = R"glsl(
layout(location = 0) in vec2 in_local;
layout(location = 1) in vec2 in_size;
layout(location = 2) in vec4 in_hdr;
layout(location = 3) flat in uint in_state;
layout(location = 0) out vec4 out_color;
void main() {
  bool is_sel = (in_state & 1u) != 0u;
  bool is_hov = (in_state & 2u) != 0u;
  bool has_slot = (in_state & 4u) != 0u;
  bool has_err = (in_state & 8u) != 0u;
  bool is_drag = (in_state & 16u) != 0u;
  vec2 half_s = in_size * 0.5;
  vec2 p = in_local - half_s;
  if (cam.lod_level == 1u) {
    float d_px = sd_rounded_box(p, half_s, 6.0) * cam.zoom;
    float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
    if (cov <= 0.12) discard;
    vec3 col = mix(vec3(0.13, 0.14, 0.17), in_hdr.rgb, step(in_local.y, 32.0));
    if (has_err) col = mix(col, vec3(0.94, 0.27, 0.27), smoothstep(-2.2, -0.3, d_px));
    else if (is_sel) col = mix(col, vec3(1.0, 0.843, 0.0), smoothstep(-2.0, -0.3, d_px));
    out_color = encode_output(vec4(col, cov * 0.98));
    return;
  }
  float d_px = sd_rounded_box(p, half_s, 8.0) * cam.zoom;
  float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  if (cov <= 0.12) discard;
  vec3 body_g = mix(vec3(0.118, 0.128, 0.154), vec3(0.095, 0.103, 0.126), clamp((in_local.y - 30.0) / max(in_size.y - 30.0, 1.0), 0.0, 1.0));
  vec3 body = mix(body_g, in_hdr.rgb, exp(-max(in_local.y - 30.0, 0.0) * 0.09) * 0.085);
  float hdr_edge = smoothstep(29.5, 30.5, in_local.y);
  vec3 hdr = in_hdr.rgb * mix(1.12, 0.85, clamp(in_local.y / 30.0, 0.0, 1.0));
  vec3 fill = mix(hdr, body, hdr_edge);
  fill = mix(fill, vec3(1.0), (1.0 - smoothstep(0.5, 2.2, in_local.y * cam.zoom)) * (1.0 - hdr_edge) * 0.22);
  fill = mix(fill, vec3(1.0), (1.0 - smoothstep(0.4, 1.2, abs(in_local.y - 30.0) * cam.zoom)) * 0.28);
  if (has_slot) {
    float vd = sd_rounded_box(in_local - vec2(in_size.x * 0.5, in_size.y - 20.0), vec2(in_size.x * 0.5 - 10.0, 10.0), 4.0) * cam.zoom;
    float vf = 1.0 - smoothstep(-0.5, 0.5, vd);
    float vb = vf * smoothstep(-1.7, -0.5, vd);
    fill = mix(fill, has_err ? vec3(0.18, 0.06, 0.07) : vec3(0.075, 0.082, 0.10), vf);
    fill = mix(fill, has_err ? vec3(0.94, 0.27, 0.27) : vec3(0.34, 0.36, 0.42), vb);
    if (has_err) fill = mix(fill, vec3(0.94, 0.27, 0.27), (1.0 - smoothstep(0.0, 5.5, max(vd, 0.0))) * 0.35);
  }
  float bw = 1.15; vec3 bc = vec3(0.33, 0.35, 0.40);
  if (has_err && !is_sel) { bw = 2.1; bc = vec3(0.94, 0.27, 0.27); }
  else if (is_drag) { bw = 2.5; bc = vec3(1.0, 0.92, 0.45); }
  else if (is_sel) { bw = 2.4; bc = vec3(1.0, 0.843, 0.0); }
  else if (is_hov) { bw = 1.8; bc = vec3(0.49, 0.83, 0.99); }
  out_color = encode_output(vec4(mix(fill, bc, smoothstep(-bw - 0.6, -bw + 0.6, d_px)), cov * 0.98));
}
)glsl";

inline constexpr const char *VS_PRIMITIVE_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer PrimBuf { Primitive2D prims[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisPrimBuf { uint vis_prims[]; };
layout(location = 0) out vec2 out_local;
layout(location = 1) out vec2 out_size;
layout(location = 2) out vec4 out_fill;
layout(location = 3) out vec4 out_border;
layout(location = 4) flat out uint out_params;
layout(location = 5) out vec2 out_wp;
layout(location = 6) flat out vec2 out_la;
layout(location = 7) flat out vec2 out_lb;
void main() {
  Primitive2D p = prims[vis_prims[gl_InstanceIndex]];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 uv = corners[gl_VertexIndex];
  uint kind = p.params & 0xFu;
  float bx = p.x, by = p.y, bw = p.w, bh = p.h;
  if (kind == 5u) {
    float ew = (max(2.0, float((p.params >> 12u) & 0xFFu) * 0.25) + 3.0) / cam.zoom;
    bx = min(p.x, p.w) - ew; by = min(p.y, p.h) - ew;
    bw = abs(p.w - p.x) + 2.0 * ew; bh = abs(p.h - p.y) + 2.0 * ew;
  }
  float pad = 2.0 / cam.zoom;
  vec2 lp = vec2(mix(-pad, bw + pad, uv.x), mix(-pad, bh + pad, uv.y));
  vec2 wp = vec2(bx + lp.x, by + lp.y);
  gl_Position = vec4(world_to_ndc(wp.x, wp.y), card_surface_z(p.z_order), 1.0);
  out_local = lp; out_size = vec2(bw, bh); out_fill = unpack_rgba(p.fill_rgba);
  out_border = unpack_rgba(p.border_rgba); out_params = p.params; out_wp = wp;
  out_la = vec2(p.x, p.y); out_lb = vec2(p.w, p.h);
}
)glsl";

inline constexpr const char *VS_OVERLAY_PRIMITIVE_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer PrimBuf { Primitive2D prims[]; };
layout(location = 0) out vec2 out_local;
layout(location = 1) out vec2 out_size;
layout(location = 2) out vec4 out_fill;
layout(location = 3) out vec4 out_border;
layout(location = 4) flat out uint out_params;
layout(location = 5) out vec2 out_wp;
layout(location = 6) flat out vec2 out_la;
layout(location = 7) flat out vec2 out_lb;
void main() {
  Primitive2D p = prims[gl_InstanceIndex];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 uv = corners[gl_VertexIndex];
  uint kind = p.params & 0xFu;
  float bx = p.x, by = p.y, bw = p.w, bh = p.h;
  if (kind == 5u) {
    float ew = (max(2.0, float((p.params >> 12u) & 0xFFu) * 0.25) + 3.0) / cam.zoom;
    bx = min(p.x, p.w) - ew; by = min(p.y, p.h) - ew;
    bw = abs(p.w - p.x) + 2.0 * ew; bh = abs(p.h - p.y) + 2.0 * ew;
  }
  float pad = 2.0 / cam.zoom;
  vec2 lp = vec2(mix(-pad, bw + pad, uv.x), mix(-pad, bh + pad, uv.y));
  vec2 wp = vec2(bx + lp.x, by + lp.y);
  gl_Position = vec4(world_to_ndc(wp.x, wp.y), 0.01, 1.0);
  out_local = lp; out_size = vec2(bw, bh); out_fill = unpack_rgba(p.fill_rgba);
  out_border = unpack_rgba(p.border_rgba); out_params = p.params; out_wp = wp;
  out_la = vec2(p.x, p.y); out_lb = vec2(p.w, p.h);
}
)glsl";

inline constexpr const char *FS_PRIMITIVE_GLSL = R"glsl(
layout(location = 0) in vec2 in_local;
layout(location = 1) in vec2 in_size;
layout(location = 2) in vec4 in_fill;
layout(location = 3) in vec4 in_border;
layout(location = 4) flat in uint in_params;
layout(location = 5) in vec2 in_wp;
layout(location = 6) flat in vec2 in_la;
layout(location = 7) flat in vec2 in_lb;
layout(location = 0) out vec4 out_color;
void main() {
  uint kind = in_params & 0xFu;
  float radius = float((in_params >> 4u) & 0xFFu);
  float border_px = float((in_params >> 12u) & 0xFFu) * 0.25;
  vec2 half_s = in_size * 0.5;
  vec2 p = in_local - half_s;
  float d_w = 0.0;
  if (kind == 0u) d_w = sd_rounded_box(p, half_s, radius);
  else if (kind == 1u) d_w = length(p) - min(half_s.x, half_s.y);
  else if (kind == 2u) {
    float r = min(half_s.x, half_s.y) - max(border_px, 1.0) / cam.zoom;
    d_w = abs(length(p) - r) - max(border_px * 0.5, 0.75) / cam.zoom;
  } else if (kind == 3u || kind == 4u) {
    float sx = (kind == 3u) ? p.x : -p.x;
    float sy = abs(p.y);
    d_w = max(max(-sx - half_s.x * 0.8, sy - half_s.y * 0.8), ((sx - half_s.x * 0.2) + sy - half_s.y * 0.8) * 0.70710678);
  } else {
    d_w = sd_segment(in_wp, in_la, in_lb) - max(border_px * 0.5, 1.0) / cam.zoom;
  }
  float d_px = d_w * cam.zoom;
  float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  if (cov <= 0.02) discard;
  vec4 col = in_fill;
  if (kind != 2u && kind != 5u && border_px > 0.05 && in_border.a > 0.01) {
    col = mix(col, in_border, smoothstep(-border_px - 0.6, -border_px + 0.6, d_px));
  }
  out_color = encode_output(vec4(col.rgb, col.a * cov));
}
)glsl";

inline constexpr const char *VS_MARKER_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer MarkerBuf { Marker2D markers[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisMarkerBuf { uint vis_markers[]; };
layout(location = 0) out vec2 out_lp;
layout(location = 1) out vec4 out_col;
layout(location = 2) flat out uint out_flags;
layout(location = 3) flat out uint out_state;
void main() {
  uint midx = vis_markers[gl_InstanceIndex];
  Marker2D m = markers[midx];
  vec2 corners[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(-1,1), vec2(1,-1), vec2(1,1), vec2(-1,1));
  vec2 lp = corners[gl_VertexIndex] * 12.0;
  uint ms = 0u;
  if (cam.hovered_marker != 0xFFFFFFFFu && midx == cam.hovered_marker) ms |= 1u;
  if (cam.snap_marker != 0xFFFFFFFFu && midx == cam.snap_marker) ms |= 2u;
  gl_Position = vec4(world_to_ndc(m.world_x + lp.x, m.world_y + lp.y), card_detail_z(m.marker_flags >> 3u), 1.0);
  out_lp = lp; out_col = unpack_rgba(m.rgba); out_flags = m.marker_flags; out_state = ms;
}
)glsl";

inline constexpr const char *FS_MARKER_GLSL = R"glsl(
layout(location = 0) in vec2 in_lp;
layout(location = 1) in vec4 in_col;
layout(location = 2) flat in uint in_flags;
layout(location = 3) flat in uint in_state;
layout(location = 0) out vec4 out_color;
void main() {
  bool is_right = (in_flags & 1u) != 0u;
  bool is_chev = (in_flags & 2u) != 0u;
  bool is_conn = (in_flags & 4u) != 0u;
  bool is_hov = (in_state & 1u) != 0u;
  bool is_snap = (in_state & 2u) != 0u;
  float d_w;
  if (is_chev) {
    float sx = is_right ? in_lp.x : -in_lp.x;
    float sy = abs(in_lp.y);
    d_w = max(max(-sx - 4.5, sy - 4.5), ((sx - 1.75) + sy - 4.5) * 0.70710678);
  } else {
    d_w = length(in_lp) - 4.5;
  }
  float d_px = d_w * cam.zoom;
  float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  float rcov = 0.0; vec3 rcol = vec3(0.49, 0.83, 0.99);
  if (is_snap || is_hov) {
    float rd = (length(in_lp) - (is_snap ? 8.8 : 7.8)) * cam.zoom;
    float rw = is_snap ? 2.0 : 1.4;
    rcov = (1.0 - smoothstep(rw - 0.6, rw + 0.6, abs(rd))) * (is_snap ? 1.0 : 0.75);
    if (is_snap) rcol = vec3(0.29, 0.87, 0.50);
  }
  float ta = max(cov, rcov);
  if (ta <= 0.01) discard;
  vec3 col = in_col.rgb;
  if (is_chev) {
    if (is_conn) col = mix(in_col.rgb * 0.95, min(in_col.rgb * 1.15 + vec3(0.08), vec3(1.0)), smoothstep(-1.6, -0.3, d_px));
    else col = mix(in_col.rgb, vec3(0.11, 0.125, 0.155), (1.0 - smoothstep(-2.0, -1.0, d_px)) * 0.88);
  } else {
    if (is_conn) col = mix(col, min(col * 1.35 + vec3(0.15), vec3(1.0)), smoothstep(-1.5, -0.3, d_px) * 0.55);
    else col = mix(col, mix(vec3(0.10, 0.11, 0.14), col, 0.26), 1.0 - smoothstep(-2.1, -1.1, d_px));
  }
  if (is_hov || is_snap) col = min(col * 1.35 + vec3(0.18), vec3(1.0));
  out_color = encode_output(vec4(mix(rcol, col, clamp(cov / max(ta, 1e-4), 0.0, 1.0)), ta));
}
)glsl";

inline constexpr const char *VS_TEXT_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer GlyphBuf { GlyphQuad glyphs[]; };
layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_col;
void main() {
  GlyphQuad g = glyphs[gl_InstanceIndex];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 c = corners[gl_VertexIndex];
  float u0 = float(g.uv_min & 0xFFFFu) / 65535.0;
  float v0 = float((g.uv_min >> 16u) & 0xFFFFu) / 65535.0;
  float u1 = float(g.uv_max & 0xFFFFu) / 65535.0;
  float v1 = float((g.uv_max >> 16u) & 0xFFFFu) / 65535.0;
  gl_Position = vec4(world_to_ndc(g.x + c.x * g.w, g.y + c.y * g.h), card_detail_z(g.owner_id), 1.0);
  out_uv = vec2(mix(u0, u1, c.x), mix(v0, v1, c.y));
  out_col = unpack_rgba(g.rgba);
}
)glsl";

inline constexpr const char *FS_TEXT_GLSL = R"glsl(
layout(set = 0, binding = 2) uniform texture2D atlas_tex;
layout(set = 0, binding = 3) uniform sampler atlas_samp;
layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_col;
layout(location = 0) out vec4 out_color;
void main() {
  float sd = texture(sampler2D(atlas_tex, atlas_samp), in_uv).r - 0.5;
  float w = max(fwidth(sd), 0.025);
  float alpha = smoothstep(-w, w, sd) * in_col.a;
  if (alpha <= 0.02) discard;
  out_color = encode_output(vec4(in_col.rgb, alpha));
}
)glsl";

inline constexpr const char *VS_OVERLAY_WIRE_GLSL = R"glsl(
layout(set = 0, binding = 1) uniform OverlayWireUniforms {
  float x0, y0, x1, y1;
  uint rgba, is_snapped, is_active, pad;
} wire;
layout(location = 0) out float out_side;
layout(location = 1) out float out_t;
layout(location = 2) out vec4 out_col;
layout(location = 3) out float out_hw;
layout(location = 4) flat out uint out_snapped;
vec2 eval_bez(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
  float mt = 1.0 - t;
  return (mt*mt*mt)*p0 + (3.0*mt*mt*t)*p1 + (3.0*mt*t*t)*p2 + (t*t*t)*p3;
}
vec2 eval_tan(vec2 p0, vec2 p1, vec2 p2, vec2 p3, float t) {
  float mt = 1.0 - t;
  return 3.0*mt*mt*(p1-p0) + 6.0*mt*t*(p2-p1) + 3.0*t*t*(p3-p2);
}
void main() {
  uint seg = uint(gl_VertexIndex) / 6u;
  uint corner = uint(gl_VertexIndex) % 6u;
  uint t_sel[6] = uint[6](0u, 1u, 0u, 1u, 1u, 0u);
  float s_sel[6] = float[6](-1.0, -1.0, 1.0, -1.0, 1.0, 1.0);
  float t = float(seg + t_sel[corner]) / 32.0;
  float side = s_sel[corner];
  vec2 p0 = vec2(wire.x0, wire.y0), p3 = vec2(wire.x1, wire.y1);
  float dx = max(abs(wire.x1 - wire.x0) * 0.5, 40.0);
  vec2 p1 = vec2(wire.x0 + dx, wire.y0), p2 = vec2(wire.x1 - dx, wire.y1);
  vec2 pos_w = eval_bez(p0, p1, p2, p3, t);
  vec2 tan_w = eval_tan(p0, p1, p2, p3, t);
  vec2 dir = tan_w / max(length(tan_w), 1e-4);
  vec2 normal = vec2(-dir.y, dir.x);
  float hw = (wire.is_snapped != 0u) ? 2.75 : 2.0;
  float pad = 1.6;
  vec2 fw = pos_w + normal * (side * (hw + pad) / cam.zoom);
  vec4 col = unpack_rgba(wire.rgba);
  if (wire.is_snapped != 0u) col = vec4(mix(col.rgb, vec3(0.35, 1.0, 0.62), 0.35), 1.0);
  else col = vec4(min(col.rgb * 1.25 + vec3(0.12), vec3(1.0)), 0.95);
  gl_Position = vec4(world_to_ndc(fw.x, fw.y), 0.005, 1.0);
  out_side = side * (hw + pad); out_t = t; out_col = col; out_hw = hw; out_snapped = wire.is_snapped;
}
)glsl";

inline constexpr const char *FS_OVERLAY_WIRE_GLSL = R"glsl(
layout(location = 0) in float in_side;
layout(location = 1) in float in_t;
layout(location = 2) in vec4 in_col;
layout(location = 3) in float in_hw;
layout(location = 4) flat in uint in_snapped;
layout(location = 0) out vec4 out_color;
void main() {
  float cov = 1.0 - smoothstep(in_hw - 0.7, in_hw + 0.7, abs(in_side));
  if (cov <= 0.01) discard;
  float pulse = (in_snapped == 0u) ? (0.78 + 0.22 * sin((in_t * 18.0 - cam.time_sec * 8.0) * 3.14159)) : 1.0;
  out_color = encode_output(vec4(in_col.rgb * pulse, in_col.a * cov));
}
)glsl";

} // namespace iavis::canvas2d_glsl
