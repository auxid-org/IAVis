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

inline constexpr au::StringView COMMON_TYPES_GLSL = R"glsl(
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

inline constexpr au::StringView CULL_BINDINGS_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer CardBuf { Card2D cards[]; };
layout(std430, set = 0, binding = 2) readonly buffer BezierBuf { Bezier2D beziers[]; };
layout(std430, set = 0, binding = 3) readonly buffer PrimBuf { Primitive2D prims[]; };
layout(std430, set = 0, binding = 4) buffer VisCardBuf { uint vis_cards[]; };
layout(std430, set = 0, binding = 5) buffer VisMarkerBuf { uint vis_markers[]; };
layout(std430, set = 0, binding = 6) buffer VisBezierBuf { uint vis_beziers[]; };
layout(std430, set = 0, binding = 7) buffer VisPrimBuf { uint vis_prims[]; };
layout(std430, set = 0, binding = 8) buffer IndirectBuf { uint indirect[16]; };
)glsl";

inline constexpr au::StringView CS_RESET_INDIRECT_GLSL = R"glsl(
layout(local_size_x = 1) in;
void main() {
  indirect[0] = 6u; indirect[1] = 0u; indirect[2] = 0u; indirect[3] = 0u;
  indirect[4] = 6u; indirect[5] = 0u; indirect[6] = 0u; indirect[7] = 0u;
  indirect[8] = (cam.lod_level == 0u) ? 144u : 6u;
  indirect[9] = 0u; indirect[10] = 0u; indirect[11] = 0u;
  indirect[12] = 6u; indirect[13] = 0u; indirect[14] = 0u; indirect[15] = 0u;
}
)glsl";

inline constexpr au::StringView CS_CULL_CARDS_GLSL = R"glsl(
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

inline constexpr au::StringView CS_CULL_BEZIERS_GLSL = R"glsl(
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

inline constexpr au::StringView CS_CULL_PRIMS_GLSL = R"glsl(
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

inline constexpr au::StringView CS_CLAMP_INDIRECT_GLSL = R"glsl(
layout(local_size_x = 1) in;
void main() {
  if (indirect[1] > cam.max_vis_cards) indirect[1] = cam.max_vis_cards;
  if (indirect[5] > cam.max_vis_markers) indirect[5] = cam.max_vis_markers;
  if (indirect[9] > cam.max_vis_beziers) indirect[9] = cam.max_vis_beziers;
  if (indirect[13] > cam.max_vis_prims) indirect[13] = cam.max_vis_prims;
}
)glsl";

inline constexpr au::StringView VS_GRID_GLSL = R"glsl(
layout(location = 0) out vec2 out_screen_px;
void main() {
  vec2 pts[3] = vec2[3](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
  vec2 p = pts[gl_VertexIndex];
  gl_Position = vec4(p, 0.99, 1.0);
  out_screen_px = vec2((p.x * 0.5 + 0.5) * cam.viewport_w, (p.y * 0.5 + 0.5) * cam.viewport_h);
}
)glsl";

inline constexpr au::StringView FS_GRID_GLSL = R"glsl(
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
  // Flat graphite ground with a dot grid: fine dots every 24 units, coarse every 120 and 600.
  vec3 col = vec3(0.074, 0.072, 0.083);
  float d0 = grid_dot_layer(wp, 24.0, cam.zoom, 0.85) * 0.30;
  float d1 = grid_dot_layer(wp, 120.0, cam.zoom, 1.35) * 0.42;
  float d2 = grid_dot_layer(wp, 600.0, cam.zoom, 1.75) * 0.42;
  float d3 = grid_dot_layer(wp, 3000.0, cam.zoom, 2.0) * 0.40;
  col = mix(col, vec3(0.62, 0.60, 0.66), clamp(max(max(d0, d1), max(d2, d3)), 0.0, 0.5));
  out_color = encode_output(vec4(col, 1.0));
}
)glsl";

inline constexpr au::StringView VS_CLUSTER_GLSL = R"glsl(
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

inline constexpr au::StringView FS_CLUSTER_GLSL = R"glsl(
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

inline constexpr au::StringView VS_BEZIER_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer BezierBuf { Bezier2D beziers[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisBezierBuf { uint vis_beziers[]; };
layout(location = 0) out float out_side;
layout(location = 1) out vec4 out_col;
layout(location = 2) out float out_half_w;
layout(location = 3) out float out_t;
layout(location = 4) flat out uint out_hi;
layout(location = 5) flat out uint out_rail;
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
  bool rail = (e.flags & 4u) != 0u && cam.lod_level == 0u;
  float base_h = (cam.lod_level == 0u) ? max(1.05, 1.25 * min(cam.zoom, 1.6)) : 0.90;
  if (rail) base_h = max(2.2, 2.6 * min(cam.zoom, 1.6));
  float hw = esel ? (base_h + 1.85) : ((csel || chov) ? (base_h + 0.9) : base_h);
  float pad = 1.2;
  vec2 fw = pos_w + normal * (side * (hw + pad) / cam.zoom);
  vec4 col = unpack_rgba(e.rgba);
  if (esel || csel) col = vec4(0.37, 0.92, 0.80, 1.0);
  else if (chov) col = vec4(min(col.rgb * 1.25 + vec3(0.12), vec3(1.0)), 1.0);
  else col.a = (cam.lod_level == 1u) ? 0.72 : 0.96;
  gl_Position = vec4(world_to_ndc(fw.x, fw.y), bezier_z(eidx, prio), 1.0);
  out_side = side * (hw + pad);
  out_col = col;
  out_half_w = hw;
  out_t = t;
  out_hi = (esel || csel) ? 1u : 0u;
  out_rail = rail ? 1u : 0u;
}
)glsl";

inline constexpr au::StringView FS_BEZIER_GLSL = R"glsl(
layout(location = 0) in float in_side;
layout(location = 1) in vec4 in_col;
layout(location = 2) in float in_half_w;
layout(location = 3) in float in_t;
layout(location = 4) flat in uint in_hi;
layout(location = 5) flat in uint in_rail;
layout(location = 0) out vec4 out_color;
void main() {
  float d = abs(in_side);
  float cov = 1.0 - smoothstep(in_half_w - 0.60, in_half_w + 0.60, d);
  if (cov <= 0.16) discard;
  float a = in_col.a * cov;
  if (in_rail != 0u) {
    // Flow wires are two thin rails with a faint fill between them.
    float gh = max(in_half_w - 1.25, 0.0);
    a *= 1.0 - (1.0 - smoothstep(gh - 0.5, gh + 0.5, d)) * 0.82;
    if (a <= 0.02) discard;
  }
  out_color = encode_output(vec4(in_col.rgb, a));
}
)glsl";

inline constexpr au::StringView VS_CARD_GLSL = R"glsl(
layout(std430, set = 0, binding = 1) readonly buffer CardBuf { Card2D cards[]; };
layout(std430, set = 0, binding = 2) readonly buffer VisCardBuf { uint vis_cards[]; };
layout(location = 0) out vec2 out_local;
layout(location = 1) out vec2 out_size;
layout(location = 2) out vec4 out_hdr;
layout(location = 3) flat out uint out_state;
layout(location = 4) flat out uint out_shape;
void main() {
  uint cidx = vis_cards[gl_InstanceIndex];
  Card2D n = cards[cidx];
  vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(0,1), vec2(1,0), vec2(1,1), vec2(0,1));
  vec2 uv = corners[gl_VertexIndex];
  float pad = 5.0 / cam.zoom; // room outside the card for the selection halo
  vec2 lp = vec2(mix(-pad, n.w + pad, uv.x), mix(-pad, n.h + pad, uv.y));
  uint st = 0u;
  if (cidx == cam.selected_card || (n.flags & 4u) != 0u) st |= 1u;
  if (cidx == cam.hovered_card) st |= 2u;
  if ((n.flags & 1u) != 0u) st |= 4u;
  if ((n.flags & 2u) != 0u) st |= 8u;
  if (cidx == cam.dragging_card) st |= 16u;
  gl_Position = vec4(world_to_ndc(n.x + lp.x, n.y + lp.y), card_surface_z(cidx), 1.0);
  out_local = lp; out_size = vec2(n.w, n.h); out_hdr = unpack_rgba(n.header_rgba); out_state = st;
  out_shape = (n.flags >> 8u) & 15u;
}
)glsl";

inline constexpr au::StringView FS_CARD_GLSL = R"glsl(
layout(location = 0) in vec2 in_local;
layout(location = 1) in vec2 in_size;
layout(location = 2) in vec4 in_hdr;
layout(location = 3) flat in uint in_state;
layout(location = 4) flat in uint in_shape;
layout(location = 0) out vec4 out_color;
// Rounded box with its own radius per corner (y grows downward, so "top" is p.y < 0).
float sd_box_corners(vec2 p, vec2 b, float r_tl, float r_tr, float r_br, float r_bl) {
  float r = (p.y < 0.0) ? ((p.x > 0.0) ? r_tr : r_tl) : ((p.x > 0.0) ? r_br : r_bl);
  vec2 q = abs(p) - b + vec2(r);
  return min(max(q.x, q.y), 0.0) + length(max(q, vec2(0.0))) - r;
}
// Signed distance (world units) to a card's outline; see CardShape2D and the WGSL card_shape_sd.
float card_shape_sd(vec2 lp, vec2 size, uint shape) {
  vec2 hs = size * 0.5;
  vec2 p = lp - hs;
  if (shape == 1u) return sd_rounded_box(p, hs, min(14.0, hs.y));
  if (shape == 2u) {
    vec2 q = abs(p) - hs;
    float d_box = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0);
    return max(d_box, (q.x + q.y + 11.0) * 0.70710678);
  }
  if (shape == 3u) {
    float d_box = sd_box_corners(p, hs, 5.0, 0.0, 0.0, 5.0);
    float t = min(14.0, hs.x);
    float k = t / max(hs.y, 1.0);
    return max(d_box, (p.x - hs.x + k * abs(p.y)) / sqrt(1.0 + k * k));
  }
  if (shape == 4u) return sd_rounded_box(p, hs, 4.0);
  if (shape == 5u) { float r = min(22.0, hs.y); return sd_box_corners(p, hs, r, 4.0, 4.0, r); }
  if (shape == 6u) { float r = min(22.0, hs.y); return sd_box_corners(p, hs, 4.0, r, r, 4.0); }
  if (shape == 7u) {
    float body = sd_rounded_box(lp - vec2(hs.x, hs.y + 3.5), vec2(hs.x, max(hs.y - 3.5, 0.0)), 6.0);
    float tab_w = min(72.0, size.x * 0.45);
    float tab = sd_rounded_box(lp - vec2(tab_w * 0.5, 8.0), vec2(tab_w * 0.5, 8.0), 4.0);
    return min(body, tab);
  }
  if (shape == 8u) {
    float d_box = sd_rounded_box(p, hs, 3.0);
    return max(d_box, ((p.x - hs.x) - (p.y + hs.y) + 14.0) * 0.70710678);
  }
  return sd_rounded_box(p, hs, 6.0);
}
void main() {
  bool is_sel = (in_state & 1u) != 0u;
  bool is_hov = (in_state & 2u) != 0u;
  bool has_slot = (in_state & 4u) != 0u;
  bool has_err = (in_state & 8u) != 0u;
  bool is_drag = (in_state & 16u) != 0u;
  vec2 lp = in_local;
  vec3 accent = in_hdr.rgb;
  vec3 base = vec3(0.146, 0.141, 0.158);
  vec3 mint = vec3(0.37, 0.92, 0.80);
  vec3 alarm = vec3(0.94, 0.33, 0.33);

  float d_px = card_shape_sd(lp, in_size, in_shape) * cam.zoom;
  float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  // Halo outside the outline: selection (mint), dragging (brighter, wider) or error (red).
  float halo_w = 0.0; vec3 halo_col = mint;
  if (is_drag) halo_w = 4.0;
  else if (is_sel) halo_w = 3.0;
  else if (has_err) { halo_w = 2.0; halo_col = alarm; }
  float halo = (halo_w > 0.0) ? (1.0 - smoothstep(halo_w - 0.7, halo_w + 0.5, d_px)) * smoothstep(-0.4, 0.6, d_px) : 0.0;
  if (cov <= 0.02 && halo <= 0.02) discard;

  if (cam.lod_level == 1u) {
    vec3 col = mix(base, accent, 0.32);
    col = mix(col, halo_col, step(0.02, halo) * (1.0 - cov));
    out_color = encode_output(vec4(col, max(cov, halo) * 0.98));
    return;
  }

  float in_title = 1.0 - smoothstep(29.5, 30.5, lp.y);
  vec3 fill = base;
  vec3 bc = mix(base * 1.5, accent, 0.45);
  float bw = 1.0;
  if (in_shape == 1u) {
    fill = mix(mix(base, accent, 0.13), mix(base, accent, 0.24), in_title);
  } else if (in_shape == 2u) {
    fill = mix(base, mix(base, accent, 0.10), in_title);
    fill = mix(fill, accent, 1.0 - smoothstep(2.6, 3.4, lp.y));
  } else if (in_shape == 3u) {
    fill = mix(mix(base, accent, 0.10), mix(base, accent, 0.30), in_title);
  } else if (in_shape == 4u) {
    fill = mix(base, mix(base, accent, 0.10), in_title);
    float rule = min(abs(lp.x - 6.0), abs(lp.x - (in_size.x - 6.0))) * cam.zoom;
    fill = mix(fill, accent, 1.0 - smoothstep(0.5, 1.3, rule));
  } else if (in_shape == 5u || in_shape == 6u) {
    fill = mix(base, mix(base, accent, 0.16), in_title);
    bc = accent;
    bw = 1.8;
  } else if (in_shape == 7u) {
    fill = mix(base, accent, 0.10);
    float tab_w = min(72.0, in_size.x * 0.45);
    fill = mix(fill, mix(base, accent, 0.55), step(lp.y, 7.0) * step(lp.x, tab_w));
  } else if (in_shape == 8u) {
    fill = mix(base, accent, 0.08);
    fill = mix(fill, mix(base, accent, 0.40), step(in_size.x - 14.0, lp.x) * step(lp.y, 14.0));
  } else {
    fill = mix(base, mix(base, accent, 0.10), in_title);
    fill = mix(fill, accent, 1.0 - smoothstep(3.6, 4.4, lp.x));
  }
  // Hairline under the title row
  if (in_shape != 1u && in_shape != 3u) {
    fill = mix(fill, vec3(1.0), (1.0 - smoothstep(0.3, 1.0, abs(lp.y - 30.0) * cam.zoom)) * 0.10 * step(5.0, lp.x));
  }
  if (has_slot) {
    float vd = sd_rounded_box(lp - vec2(in_size.x * 0.5, in_size.y - 20.0), vec2(in_size.x * 0.5 - 12.0, 10.0), 3.0) * cam.zoom;
    float vf = 1.0 - smoothstep(-0.5, 0.5, vd);
    float vb = vf * smoothstep(-1.5, -0.5, vd);
    fill = mix(fill, has_err ? vec3(0.20, 0.08, 0.08) : base * 0.55, vf);
    fill = mix(fill, has_err ? alarm : mix(base, vec3(1.0), 0.16), vb);
  }
  if (has_err) { bc = alarm; bw = 1.8; }
  else if (is_hov && !is_sel) { bc = mix(accent, vec3(1.0), 0.35); bw = max(bw, 1.5); }
  vec3 card_col = mix(fill, bc, smoothstep(-bw - 0.5, -bw + 0.5, d_px));
  float a = max(cov, halo);
  out_color = encode_output(vec4(mix(halo_col, card_col, clamp(cov / max(a, 1e-4), 0.0, 1.0)), a * 0.98));
}
)glsl";

inline constexpr au::StringView VS_PRIMITIVE_GLSL = R"glsl(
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

inline constexpr au::StringView VS_OVERLAY_PRIMITIVE_GLSL = R"glsl(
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

inline constexpr au::StringView FS_PRIMITIVE_GLSL = R"glsl(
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

inline constexpr au::StringView VS_MARKER_GLSL = R"glsl(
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

inline constexpr au::StringView FS_MARKER_GLSL = R"glsl(
layout(location = 0) in vec2 in_lp;
layout(location = 1) in vec4 in_col;
layout(location = 2) flat in uint in_flags;
layout(location = 3) flat in uint in_state;
layout(location = 0) out vec4 out_color;
void main() {
  bool is_flow = (in_flags & 2u) != 0u;
  bool is_conn = (in_flags & 4u) != 0u;
  bool is_hov = (in_state & 1u) != 0u;
  bool is_snap = (in_state & 2u) != 0u;
  // Flow (exec) pins are upright bars; data pins are rounded squares.
  float d_w = is_flow ? sd_rounded_box(in_lp, vec2(2.6, 6.2), 2.4) : sd_rounded_box(in_lp, vec2(4.3, 4.3), 1.6);
  float d_px = d_w * cam.zoom;
  float cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  float rcov = 0.0; vec3 rcol = vec3(0.37, 0.92, 0.80);
  if (is_snap || is_hov) {
    float rd = (d_w - (is_snap ? 3.4 : 2.6)) * cam.zoom;
    float rw = is_snap ? 1.1 : 0.8;
    rcov = (1.0 - smoothstep(rw - 0.5, rw + 0.5, abs(rd))) * (is_snap ? 1.0 : 0.8);
  }
  float ta = max(cov, rcov);
  if (ta <= 0.01) discard;
  vec3 col = in_col.rgb;
  if (!is_conn) col = mix(col, mix(vec3(0.10, 0.098, 0.112), col, 0.18), 1.0 - smoothstep(-2.0, -1.1, d_px));
  if (is_hov || is_snap) col = min(col * 1.2 + vec3(0.12), vec3(1.0));
  out_color = encode_output(vec4(mix(rcol, col, clamp(cov / max(ta, 1e-4), 0.0, 1.0)), ta));
}
)glsl";

inline constexpr au::StringView VS_TEXT_GLSL = R"glsl(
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

inline constexpr au::StringView FS_TEXT_GLSL = R"glsl(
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

inline constexpr au::StringView VS_OVERLAY_WIRE_GLSL = R"glsl(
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

inline constexpr au::StringView FS_OVERLAY_WIRE_GLSL = R"glsl(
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
