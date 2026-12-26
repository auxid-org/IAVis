// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#pragma once

namespace iavis::canvas2d_wgsl
{

inline constexpr au::StringView COMMON_TYPES_WGSL = R"wgsl(
struct CameraUniforms {
  origin_x: f32,
  origin_y: f32,
  zoom: f32,
  viewport_w: f32,
  viewport_h: f32,
  dpr: f32,
  lod_level: u32,
  card_count: u32,
  bezier_count: u32,
  selected_card: u32,
  hovered_card: u32,
  max_vis_cards: u32,
  max_vis_markers: u32,
  max_vis_beziers: u32,
  frustum_min_x: f32,
  frustum_min_y: f32,
  frustum_max_x: f32,
  frustum_max_y: f32,
  time_sec: f32,
  sdf_px_range: f32,
  selected_bezier: u32,
  hovered_marker: u32,
  snap_marker: u32,
  dragging_card: u32,
  prim_count: u32,
  max_vis_prims: u32,
  output_is_srgb: u32,
  pad1: u32,
};

struct Card2D {
  x: f32,
  y: f32,
  w: f32,
  h: f32,
  header_rgba: u32,
  flags: u32,
  marker_start: u32,
  marker_count: u32,
};

struct Marker2D {
  world_x: f32,
  world_y: f32,
  rgba: u32,
  marker_flags: u32,
};

struct Bezier2D {
  x0: f32,
  y0: f32,
  x1: f32,
  y1: f32,
  rgba: u32,
  src_card: u32,
  dst_card: u32,
  flags: u32,
};

struct Primitive2D {
  x: f32,
  y: f32,
  w: f32,
  h: f32,
  fill_rgba: u32,
  border_rgba: u32,
  params: u32,
  z_order: u32,
};

struct Cluster2D {
  min_x: f32,
  min_y: f32,
  max_x: f32,
  max_y: f32,
  avg_rgba: u32,
  item_count: u32,
  density: f32,
  pad: u32,
};

struct GlyphQuad {
  x: f32,
  y: f32,
  w: f32,
  h: f32,
  uv_min: u32,
  uv_max: u32,
  rgba: u32,
  owner_id: u32,
};

fn unpack_rgba(packed: u32) -> vec4<f32> {
  return vec4<f32>(
    f32(packed & 0xFFu) / 255.0,
    f32((packed >> 8u) & 0xFFu) / 255.0,
    f32((packed >> 16u) & 0xFFu) / 255.0,
    f32((packed >> 24u) & 0xFFu) / 255.0
  );
}

// The palette is authored as sRGB-encoded colours. When the render target is an sRGB format the GPU
// encodes on write, so decode first or everything comes out washed out.
fn srgb_to_linear(c: vec3<f32>) -> vec3<f32> {
  let lo = c / 12.92;
  let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
  return select(hi, lo, c <= vec3<f32>(0.04045));
}

fn encode_output(c: vec4<f32>, output_is_srgb: u32) -> vec4<f32> {
  if (output_is_srgb != 0u) {
    return vec4<f32>(srgb_to_linear(clamp(c.rgb, vec3<f32>(0.0), vec3<f32>(1.0))), c.a);
  }
  return c;
}

fn world_to_ndc(wx: f32, wy: f32, cam: CameraUniforms) -> vec2<f32> {
  let sx = (wx - cam.origin_x) * cam.zoom;
  let sy = (wy - cam.origin_y) * cam.zoom;
  let ndc_x = (sx / cam.viewport_w) * 2.0 - 1.0;
  let ndc_y = 1.0 - (sy / cam.viewport_h) * 2.0;
  return vec2<f32>(ndc_x, ndc_y);
}

fn card_depth_step(cam: CameraUniforms) -> f32 {
  let total = max(cam.card_count, cam.prim_count);
  return 0.46 / f32(max(total + 2u, 1000u));
}

fn card_surface_z(card_idx: u32, cam: CameraUniforms) -> f32 {
  if (card_idx == 0xFFFFFFFFu) { return 0.015; }
  let is_top = (card_idx == cam.selected_card) || (card_idx == cam.dragging_card);
  let total = max(cam.card_count, cam.prim_count);
  let rank = select(f32(card_idx), f32(total + 1u), is_top);
  return 0.49 - rank * card_depth_step(cam);
}

fn card_detail_z(card_idx: u32, cam: CameraUniforms) -> f32 {
  if (card_idx == 0xFFFFFFFFu) { return 0.010; }
  return card_surface_z(card_idx, cam) - 0.35 * card_depth_step(cam);
}

fn bezier_z(edge_idx: u32, is_priority: bool, cam: CameraUniforms) -> f32 {
  if (is_priority) { return 0.525; }
  let total = f32(max(cam.bezier_count + 2u, 1000u));
  return 0.94 - (f32(edge_idx) / total) * 0.40;
}

fn sd_rounded_box(p: vec2<f32>, b: vec2<f32>, r: f32) -> f32 {
  let cr = min(r, min(b.x, b.y));
  let q = abs(p) - b + vec2<f32>(cr);
  return length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - cr;
}

fn sd_segment(p: vec2<f32>, a: vec2<f32>, b: vec2<f32>) -> f32 {
  let pa = p - a;
  let ba = b - a;
  let denom = max(dot(ba, ba), 1e-6);
  let h = clamp(dot(pa, ba) / denom, 0.0, 1.0);
  return length(pa - ba * h);
}
)wgsl";

// -----------------------------------------------------------------------------
// Compute Pass: GPU Frustum Culling for Cards (+ Markers), Beziers, Primitives
// -----------------------------------------------------------------------------
inline constexpr au::StringView CULL_COMPUTE_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> cards: array<Card2D>;
@group(0) @binding(2) var<storage, read> beziers: array<Bezier2D>;
@group(0) @binding(3) var<storage, read> prims: array<Primitive2D>;
@group(0) @binding(4) var<storage, read_write> vis_cards: array<u32>;
@group(0) @binding(5) var<storage, read_write> vis_markers: array<u32>;
@group(0) @binding(6) var<storage, read_write> vis_beziers: array<u32>;
@group(0) @binding(7) var<storage, read_write> vis_prims: array<u32>;
// Indirect draw args packed as 4 x DrawIndirect (4 u32s each = 16 u32s):
//   [0..3]   cards:   (6, inst_count, 0, 0)
//   [4..7]   markers: (6, inst_count, 0, 0)
//   [8..11]  beziers: (verts_per_edge, inst_count, 0, 0)
//   [12..15] prims:   (6, inst_count, 0, 0)
@group(0) @binding(8) var<storage, read_write> indirect: array<atomic<u32>, 16>;

@compute @workgroup_size(1)
fn reset_indirect() {
  atomicStore(&indirect[0], 6u);
  atomicStore(&indirect[1], 0u);
  atomicStore(&indirect[2], 0u);
  atomicStore(&indirect[3], 0u);

  atomicStore(&indirect[4], 6u);
  atomicStore(&indirect[5], 0u);
  atomicStore(&indirect[6], 0u);
  atomicStore(&indirect[7], 0u);

  let edge_verts = select(6u, 144u, cam.lod_level == 0u);
  atomicStore(&indirect[8], edge_verts);
  atomicStore(&indirect[9], 0u);
  atomicStore(&indirect[10], 0u);
  atomicStore(&indirect[11], 0u);

  atomicStore(&indirect[12], 6u);
  atomicStore(&indirect[13], 0u);
  atomicStore(&indirect[14], 0u);
  atomicStore(&indirect[15], 0u);
}

@compute @workgroup_size(256)
fn cull_cards(@builtin(global_invocation_id) gid: vec3<u32>) {
  if (cam.lod_level >= 2u) { return; }
  let idx = gid.x;
  if (idx >= cam.card_count) { return; }

  let c = cards[idx];
  if ((c.flags & 16u) != 0u) { return; }
  if (c.x + c.w < cam.frustum_min_x || c.x > cam.frustum_max_x ||
      c.y + c.h < cam.frustum_min_y || c.y > cam.frustum_max_y) {
    return;
  }

  let slot = atomicAdd(&indirect[1], 1u);
  if (slot < cam.max_vis_cards) {
    vis_cards[slot] = idx;
  }

  if (cam.lod_level == 0u && c.marker_count > 0u) {
    let mbase = atomicAdd(&indirect[5], c.marker_count);
    for (var k = 0u; k < c.marker_count; k = k + 1u) {
      let mslot = mbase + k;
      if (mslot < cam.max_vis_markers) {
        vis_markers[mslot] = c.marker_start + k;
      }
    }
  }
}

@compute @workgroup_size(256)
fn cull_beziers(@builtin(global_invocation_id) gid: vec3<u32>) {
  if (cam.lod_level >= 2u) { return; }
  let idx = gid.x;
  if (idx >= cam.bezier_count) { return; }

  let e = beziers[idx];
  if ((e.flags & 2u) != 0u) { return; }

  let dx = max(abs(e.x1 - e.x0) * 0.5, 40.0);
  let min_x = min(min(e.x0, e.x1), min(e.x0 + dx, e.x1 - dx)) - 4.0;
  let max_x = max(max(e.x0, e.x1), max(e.x0 + dx, e.x1 - dx)) + 4.0;
  let min_y = min(e.y0, e.y1) - 4.0;
  let max_y = max(e.y0, e.y1) + 4.0;

  if (max_x < cam.frustum_min_x || min_x > cam.frustum_max_x ||
      max_y < cam.frustum_min_y || min_y > cam.frustum_max_y) {
    return;
  }

  if (cam.lod_level == 1u && max(max_x - min_x, max_y - min_y) * cam.zoom < 3.0) {
    return;
  }

  let slot = atomicAdd(&indirect[9], 1u);
  if (slot < cam.max_vis_beziers) {
    vis_beziers[slot] = idx;
  }
}

@compute @workgroup_size(256)
fn cull_prims(@builtin(global_invocation_id) gid: vec3<u32>) {
  if (cam.lod_level >= 2u) { return; }
  let idx = gid.x;
  if (idx >= cam.prim_count) { return; }

  let p = prims[idx];
  if ((p.params & (1u << 20u)) != 0u) { return; }

  let kind = p.params & 0xFu;
  var min_x = p.x;
  var min_y = p.y;
  var max_x = p.x + p.w;
  var max_y = p.y + p.h;
  if (kind == 5u) {
    // Line stores (x0, y0, x1, y1)
    min_x = min(p.x, p.w) - 8.0;
    max_x = max(p.x, p.w) + 8.0;
    min_y = min(p.y, p.h) - 8.0;
    max_y = max(p.y, p.h) + 8.0;
  }

  if (max_x < cam.frustum_min_x || min_x > cam.frustum_max_x ||
      max_y < cam.frustum_min_y || min_y > cam.frustum_max_y) {
    return;
  }

  let slot = atomicAdd(&indirect[13], 1u);
  if (slot < cam.max_vis_prims) {
    vis_prims[slot] = idx;
  }
}

@compute @workgroup_size(1)
fn clamp_indirect() {
  let c = atomicLoad(&indirect[1]);
  if (c > cam.max_vis_cards) { atomicStore(&indirect[1], cam.max_vis_cards); }

  let m = atomicLoad(&indirect[5]);
  if (m > cam.max_vis_markers) { atomicStore(&indirect[5], cam.max_vis_markers); }

  let b = atomicLoad(&indirect[9]);
  if (b > cam.max_vis_beziers) { atomicStore(&indirect[9], cam.max_vis_beziers); }

  let p = atomicLoad(&indirect[13]);
  if (p > cam.max_vis_prims) { atomicStore(&indirect[13], cam.max_vis_prims); }
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 0: Procedural Infinite Multi-Scale Dot Grid
// -----------------------------------------------------------------------------
inline constexpr au::StringView GRID_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;

struct GridOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) screen_px: vec2<f32>,
};

@vertex
fn vs_grid(@builtin(vertex_index) vid: u32) -> GridOut {
  var pts = array<vec2<f32>, 3>(
    vec2<f32>(-1.0, -1.0),
    vec2<f32>(3.0, -1.0),
    vec2<f32>(-1.0, 3.0)
  );
  let p = pts[vid];
  var out: GridOut;
  out.pos = vec4<f32>(p, 0.99, 1.0);
  out.screen_px = vec2<f32>((p.x * 0.5 + 0.5) * cam.viewport_w, (0.5 - p.y * 0.5) * cam.viewport_h);
  return out;
}

fn grid_line_layer(world_p: vec2<f32>, spacing: f32, zoom: f32) -> f32 {
  let px_spacing = spacing * zoom;
  if (px_spacing < 10.0) { return 0.0; }
  let fade_in = smoothstep(10.0, 32.0, px_spacing);
  let fade_out = 1.0 - smoothstep(420.0, 900.0, px_spacing);
  let nearest = round(world_p / spacing) * spacing;
  let dist_px = abs(world_p - nearest) * zoom;
  let lx = 1.0 - smoothstep(0.35, 1.15, dist_px.x);
  let ly = 1.0 - smoothstep(0.35, 1.15, dist_px.y);
  return max(lx, ly) * fade_in * fade_out;
}

fn grid_dot_layer(world_p: vec2<f32>, spacing: f32, zoom: f32, dot_px: f32) -> f32 {
  let px_spacing = spacing * zoom;
  if (px_spacing < 28.0) { return 0.0; }
  let fade_in = smoothstep(28.0, 72.0, px_spacing);
  let fade_out = 1.0 - smoothstep(700.0, 1400.0, px_spacing);
  let nearest = round(world_p / spacing) * spacing;
  let dist_px = length(world_p - nearest) * zoom;
  let aa = 1.0 - smoothstep(dot_px - 0.55, dot_px + 0.55, dist_px);
  return aa * fade_in * fade_out;
}

@fragment
fn fs_grid(in: GridOut) -> @location(0) vec4<f32> {
  return encode_output(fs_grid_body(in), cam.output_is_srgb);
}

fn fs_grid_body(in: GridOut) -> vec4<f32> {
  let wx = cam.origin_x + in.screen_px.x / cam.zoom;
  let wy = cam.origin_y + in.screen_px.y / cam.zoom;
  let wp = vec2<f32>(wx, wy);

  // Flat graphite ground with a dot grid: fine dots every 24 units, coarse every 120 and 600.
  var col = vec3<f32>(0.074, 0.072, 0.083);
  let d0 = grid_dot_layer(wp, 24.0, cam.zoom, 0.85) * 0.30;
  let d1 = grid_dot_layer(wp, 120.0, cam.zoom, 1.35) * 0.42;
  let d2 = grid_dot_layer(wp, 600.0, cam.zoom, 1.75) * 0.42;
  let d3 = grid_dot_layer(wp, 3000.0, cam.zoom, 2.0) * 0.40;
  let dot_alpha = clamp(max(max(d0, d1), max(d2, d3)), 0.0, 0.5);
  col = mix(col, vec3<f32>(0.62, 0.60, 0.66), dot_alpha);
  return vec4<f32>(col, 1.0);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 1: LOD 2 BVH Clusters / Density Heatmap
// -----------------------------------------------------------------------------
inline constexpr au::StringView CLUSTER_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> clusters: array<Cluster2D>;

struct ClusterOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) size_px: vec2<f32>,
  @location(2) color: vec4<f32>,
  @location(3) density: f32,
};

@vertex
fn vs_cluster(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> ClusterOut {
  let c = clusters[iid];
  var corners = array<vec2<f32>, 6>(
    vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
    vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0), vec2<f32>(0.0, 1.0)
  );
  let uv = corners[vid];

  let min_world = 2.5 / cam.zoom;
  let w = max(c.max_x - c.min_x, min_world);
  let h = max(c.max_y - c.min_y, min_world);
  let cx = 0.5 * (c.min_x + c.max_x);
  let cy = 0.5 * (c.min_y + c.max_y);
  let wx = (cx - 0.5 * w) + uv.x * w;
  let wy = (cy - 0.5 * h) + uv.y * h;

  var out: ClusterOut;
  out.pos = vec4<f32>(world_to_ndc(wx, wy, cam), 0.5, 1.0);
  out.uv = uv;
  out.size_px = vec2<f32>(w * cam.zoom, h * cam.zoom);
  out.color = unpack_rgba(c.avg_rgba);
  out.density = c.density;
  return out;
}

@fragment
fn fs_cluster(in: ClusterOut) -> @location(0) vec4<f32> {
  return encode_output(fs_cluster_body(in), cam.output_is_srgb);
}

fn fs_cluster_body(in: ClusterOut) -> vec4<f32> {
  let p = (in.uv - 0.5) * in.size_px;
  let half_s = max(in.size_px * 0.5 - 0.5, vec2<f32>(0.5));
  let r = min(3.0, min(half_s.x, half_s.y));
  let q = abs(p) - (half_s - vec2<f32>(r));
  let d = length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0) - r;

  let alpha = 1.0 - smoothstep(-0.6, 0.6, d);
  if (alpha <= 0.01) { discard; }

  let border = smoothstep(-1.6, -0.4, d);
  let heat = clamp(in.density * 1.15, 0.25, 1.0);
  let body_col = mix(vec3<f32>(0.10, 0.14, 0.20), in.color.rgb * 1.15 + vec3<f32>(0.08, 0.12, 0.18), heat);
  let border_col = min(in.color.rgb * 1.45 + vec3<f32>(0.2), vec3<f32>(1.0));
  let final_col = mix(body_col, border_col, border * 0.7);
  return vec4<f32>(final_col, alpha * (0.68 + 0.28 * heat));
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 2: Instanced Cubic Bezier Ribbons (drawIndirect)
// -----------------------------------------------------------------------------
inline constexpr au::StringView BEZIER_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> beziers: array<Bezier2D>;
@group(0) @binding(2) var<storage, read> vis_beziers: array<u32>;

struct BezierOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) side: f32,
  @location(1) color: vec4<f32>,
  @location(2) half_width_px: f32,
  @location(3) t_along: f32,
  @location(4) @interpolate(flat) is_highlight: u32,
  @location(5) @interpolate(flat) is_rail: u32,
};

fn eval_bezier(p0: vec2<f32>, p1: vec2<f32>, p2: vec2<f32>, p3: vec2<f32>, t: f32) -> vec2<f32> {
  let mt = 1.0 - t;
  let mt2 = mt * mt;
  let t2 = t * t;
  return (mt2 * mt) * p0 + (3.0 * mt2 * t) * p1 + (3.0 * mt * t2) * p2 + (t2 * t) * p3;
}

fn eval_bezier_tangent(p0: vec2<f32>, p1: vec2<f32>, p2: vec2<f32>, p3: vec2<f32>, t: f32) -> vec2<f32> {
  let mt = 1.0 - t;
  return 3.0 * mt * mt * (p1 - p0) + 6.0 * mt * t * (p2 - p1) + 3.0 * t * t * (p3 - p2);
}

@vertex
fn vs_bezier(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> BezierOut {
  let edge_idx = vis_beziers[iid];
  let e = beziers[edge_idx];
  let num_segs = select(1u, 24u, cam.lod_level == 0u);
  let seg = vid / 6u;
  let corner = vid % 6u;

  var t_sel = array<u32, 6>(0u, 1u, 0u, 1u, 1u, 0u);
  var s_sel = array<f32, 6>(-1.0, -1.0, 1.0, -1.0, 1.0, 1.0);

  let t = f32(seg + t_sel[corner]) / f32(num_segs);
  let side = s_sel[corner];

  let p0 = vec2<f32>(e.x0, e.y0);
  let p3 = vec2<f32>(e.x1, e.y1);

  var pos_w: vec2<f32>;
  var tan_w: vec2<f32>;
  if (cam.lod_level == 0u) {
    let dx = max(abs(e.x1 - e.x0) * 0.5, 40.0);
    let p1 = vec2<f32>(e.x0 + dx, e.y0);
    let p2 = vec2<f32>(e.x1 - dx, e.y1);
    pos_w = eval_bezier(p0, p1, p2, p3, t);
    tan_w = eval_bezier_tangent(p0, p1, p2, p3, t);
  } else {
    pos_w = mix(p0, p3, t);
    tan_w = p3 - p0;
  }

  let dir = tan_w / max(length(tan_w), 1e-4);
  let normal = vec2<f32>(-dir.y, dir.x);

  let is_edge_selected = (cam.selected_bezier != 0xFFFFFFFFu) && (edge_idx == cam.selected_bezier);
  let is_connected_selected = ((e.flags & 1u) != 0u) || ((cam.selected_card != 0xFFFFFFFFu) &&
    (e.src_card == cam.selected_card || e.dst_card == cam.selected_card));
  let is_connected_hovered = (cam.hovered_card != 0xFFFFFFFFu) &&
    (e.src_card == cam.hovered_card || e.dst_card == cam.hovered_card);
  let is_priority = is_edge_selected || is_connected_selected || is_connected_hovered;

  let is_rail = (e.flags & 4u) != 0u && cam.lod_level == 0u;
  var base_half_px = select(0.90, max(1.05, 1.25 * min(cam.zoom, 1.6)), cam.lod_level == 0u);
  if (is_rail) {
    base_half_px = max(2.2, 2.6 * min(cam.zoom, 1.6));
  }
  var half_w_px = base_half_px;
  if (is_edge_selected) {
    half_w_px = base_half_px + 1.85;
  } else if (is_connected_selected || is_connected_hovered) {
    half_w_px = base_half_px + 0.9;
  }
  let aa_pad_px = 1.2;
  let expand_world = (half_w_px + aa_pad_px) / cam.zoom;
  let final_w = pos_w + normal * (side * expand_world);

  var col = unpack_rgba(e.rgba);
  if (is_edge_selected || is_connected_selected) {
    col = vec4<f32>(0.37, 0.92, 0.80, 1.0);
  } else if (is_connected_hovered) {
    col = vec4<f32>(min(col.rgb * 1.25 + vec3<f32>(0.12), vec3<f32>(1.0)), 1.0);
  } else if (cam.lod_level == 1u) {
    col.a = 0.72;
  } else {
    col.a = 0.96;
  }

  var out: BezierOut;
  out.pos = vec4<f32>(world_to_ndc(final_w.x, final_w.y, cam), bezier_z(edge_idx, is_priority, cam), 1.0);
  out.side = side * (half_w_px + aa_pad_px);
  out.color = col;
  out.half_width_px = half_w_px;
  out.t_along = t;
  out.is_highlight = select(0u, 1u, is_edge_selected || is_connected_selected);
  out.is_rail = select(0u, 1u, is_rail);
  return out;
}

@fragment
fn fs_bezier(in: BezierOut) -> @location(0) vec4<f32> {
  return encode_output(fs_bezier_body(in), cam.output_is_srgb);
}

fn fs_bezier_body(in: BezierOut) -> vec4<f32> {
  let dist_px = abs(in.side);
  let cov = 1.0 - smoothstep(in.half_width_px - 0.60, in.half_width_px + 0.60, dist_px);
  if (cov <= 0.16) { discard; }
  var a = in.color.a * cov;
  if (in.is_rail != 0u) {
    // Flow wires are two thin rails with a faint fill between them.
    let gap_half = max(in.half_width_px - 1.25, 0.0);
    let gap = 1.0 - smoothstep(gap_half - 0.5, gap_half + 0.5, dist_px);
    a = a * (1.0 - gap * 0.82);
    if (a <= 0.02) { discard; }
  }
  return vec4<f32>(in.color.rgb, a);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 3A: Generic Layered SDF Primitives (Retained GPU-culled & Immediate)
// Shapes: 0=RoundedRect, 1=Circle, 2=Ring, 3=ChevronRight, 4=ChevronLeft, 5=Line
// -----------------------------------------------------------------------------
inline constexpr au::StringView PRIMITIVE_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> prims: array<Primitive2D>;
@group(0) @binding(2) var<storage, read> vis_prims: array<u32>;

struct PrimOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) local_p: vec2<f32>,
  @location(1) size: vec2<f32>,
  @location(2) fill_color: vec4<f32>,
  @location(3) border_color: vec4<f32>,
  @location(4) @interpolate(flat) params: u32,
  @location(5) world_p: vec2<f32>,
  @location(6) @interpolate(flat) line_a: vec2<f32>,
  @location(7) @interpolate(flat) line_b: vec2<f32>,
};

@vertex
fn vs_primitive(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> PrimOut {
  let idx = vis_prims[iid];
  let p = prims[idx];

  var corners = array<vec2<f32>, 6>(
    vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
    vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0), vec2<f32>(0.0, 1.0)
  );
  let uv = corners[vid];
  let kind = p.params & 0xFu;

  var box_x = p.x;
  var box_y = p.y;
  var box_w = p.w;
  var box_h = p.h;
  if (kind == 5u) {
    let bw_world = max(2.0, f32((p.params >> 12u) & 0xFFu) * 0.25) / cam.zoom + 3.0 / cam.zoom;
    box_x = min(p.x, p.w) - bw_world;
    box_y = min(p.y, p.h) - bw_world;
    box_w = max(p.x, p.w) - min(p.x, p.w) + 2.0 * bw_world;
    box_h = max(p.y, p.h) - min(p.y, p.h) + 2.0 * bw_world;
  }

  let pad = 2.0 / cam.zoom;
  let local_p = vec2<f32>(mix(-pad, box_w + pad, uv.x), mix(-pad, box_h + pad, uv.y));
  let wp = vec2<f32>(box_x + local_p.x, box_y + local_p.y);

  var out: PrimOut;
  out.pos = vec4<f32>(world_to_ndc(wp.x, wp.y, cam), card_surface_z(p.z_order, cam), 1.0);
  out.local_p = local_p;
  out.size = vec2<f32>(box_w, box_h);
  out.fill_color = unpack_rgba(p.fill_rgba);
  out.border_color = unpack_rgba(p.border_rgba);
  out.params = p.params;
  out.world_p = wp;
  out.line_a = vec2<f32>(p.x, p.y);
  out.line_b = vec2<f32>(p.w, p.h);
  return out;
}

@fragment
fn fs_primitive(in: PrimOut) -> @location(0) vec4<f32> {
  return encode_output(fs_primitive_body(in), cam.output_is_srgb);
}

fn fs_primitive_body(in: PrimOut) -> vec4<f32> {
  let kind = in.params & 0xFu;
  let radius = f32((in.params >> 4u) & 0xFFu);
  let border_px = f32((in.params >> 12u) & 0xFFu) * 0.25;

  let half_s = in.size * 0.5;
  let p = in.local_p - half_s;

  var d_world: f32 = 0.0;
  if (kind == 0u) {
    d_world = sd_rounded_box(p, half_s, radius);
  } else if (kind == 1u) {
    d_world = length(p) - min(half_s.x, half_s.y);
  } else if (kind == 2u) {
    let r = min(half_s.x, half_s.y) - max(border_px, 1.0) / cam.zoom;
    d_world = abs(length(p) - r) - max(border_px * 0.5, 0.75) / cam.zoom;
  } else if (kind == 3u || kind == 4u) {
    let sx = select(-p.x, p.x, kind == 3u);
    let sy = abs(p.y);
    let rx = half_s.x;
    let ry = half_s.y;
    let d_left = -sx - rx * 0.8;
    let d_top = sy - ry * 0.8;
    let d_nose = ((sx - rx * 0.2) + sy - ry * 0.8) * 0.70710678;
    d_world = max(max(d_left, d_top), d_nose);
  } else {
    let half_t = max(border_px * 0.5, 1.0) / cam.zoom;
    d_world = sd_segment(in.world_p, in.line_a, in.line_b) - half_t;
  }

  let d_px = d_world * cam.zoom;
  let cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  if (cov <= 0.02) { discard; }

  var col = in.fill_color;
  if (kind != 2u && kind != 5u && border_px > 0.05 && in.border_color.a > 0.01) {
    let bmask = smoothstep(-border_px - 0.6, -border_px + 0.6, d_px);
    col = mix(col, in.border_color, bmask);
  }
  return vec4<f32>(col.rgb, col.a * cov);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 3B: Immediate-Mode Overlay Primitives (drawn directly from storage array)
// -----------------------------------------------------------------------------
inline constexpr au::StringView OVERLAY_PRIMITIVE_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> prims: array<Primitive2D>;

struct OPrimOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) local_p: vec2<f32>,
  @location(1) size: vec2<f32>,
  @location(2) fill_color: vec4<f32>,
  @location(3) border_color: vec4<f32>,
  @location(4) @interpolate(flat) params: u32,
  @location(5) world_p: vec2<f32>,
  @location(6) @interpolate(flat) line_a: vec2<f32>,
  @location(7) @interpolate(flat) line_b: vec2<f32>,
};

@vertex
fn vs_overlay_primitive(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> OPrimOut {
  let p = prims[iid];
  var corners = array<vec2<f32>, 6>(
    vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
    vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0), vec2<f32>(0.0, 1.0)
  );
  let uv = corners[vid];
  let kind = p.params & 0xFu;

  var box_x = p.x;
  var box_y = p.y;
  var box_w = p.w;
  var box_h = p.h;
  if (kind == 5u) {
    let bw_world = max(2.0, f32((p.params >> 12u) & 0xFFu) * 0.25) / cam.zoom + 3.0 / cam.zoom;
    box_x = min(p.x, p.w) - bw_world;
    box_y = min(p.y, p.h) - bw_world;
    box_w = max(p.x, p.w) - min(p.x, p.w) + 2.0 * bw_world;
    box_h = max(p.y, p.h) - min(p.y, p.h) + 2.0 * bw_world;
  }

  let pad = 2.0 / cam.zoom;
  let local_p = vec2<f32>(mix(-pad, box_w + pad, uv.x), mix(-pad, box_h + pad, uv.y));
  let wp = vec2<f32>(box_x + local_p.x, box_y + local_p.y);

  var out: OPrimOut;
  out.pos = vec4<f32>(world_to_ndc(wp.x, wp.y, cam), 0.01, 1.0);
  out.local_p = local_p;
  out.size = vec2<f32>(box_w, box_h);
  out.fill_color = unpack_rgba(p.fill_rgba);
  out.border_color = unpack_rgba(p.border_rgba);
  out.params = p.params;
  out.world_p = wp;
  out.line_a = vec2<f32>(p.x, p.y);
  out.line_b = vec2<f32>(p.w, p.h);
  return out;
}

@fragment
fn fs_overlay_primitive(in: OPrimOut) -> @location(0) vec4<f32> {
  return encode_output(fs_overlay_primitive_body(in), cam.output_is_srgb);
}

fn fs_overlay_primitive_body(in: OPrimOut) -> vec4<f32> {
  let kind = in.params & 0xFu;
  let radius = f32((in.params >> 4u) & 0xFFu);
  let border_px = f32((in.params >> 12u) & 0xFFu) * 0.25;

  let half_s = in.size * 0.5;
  let p = in.local_p - half_s;

  var d_world: f32 = 0.0;
  if (kind == 0u) {
    d_world = sd_rounded_box(p, half_s, radius);
  } else if (kind == 1u) {
    d_world = length(p) - min(half_s.x, half_s.y);
  } else if (kind == 2u) {
    let r = min(half_s.x, half_s.y) - max(border_px, 1.0) / cam.zoom;
    d_world = abs(length(p) - r) - max(border_px * 0.5, 0.75) / cam.zoom;
  } else if (kind == 3u || kind == 4u) {
    let sx = select(-p.x, p.x, kind == 3u);
    let sy = abs(p.y);
    let rx = half_s.x;
    let ry = half_s.y;
    let d_left = -sx - rx * 0.8;
    let d_top = sy - ry * 0.8;
    let d_nose = ((sx - rx * 0.2) + sy - ry * 0.8) * 0.70710678;
    d_world = max(max(d_left, d_top), d_nose);
  } else {
    let half_t = max(border_px * 0.5, 1.0) / cam.zoom;
    d_world = sd_segment(in.world_p, in.line_a, in.line_b) - half_t;
  }

  let d_px = d_world * cam.zoom;
  let cov = 1.0 - smoothstep(-0.6, 0.6, d_px);
  if (cov <= 0.02) { discard; }

  var col = in.fill_color;
  if (kind != 2u && kind != 5u && border_px > 0.05 && in.border_color.a > 0.01) {
    let bmask = smoothstep(-border_px - 0.6, -border_px + 0.6, d_px);
    col = mix(col, in.border_color, bmask);
  }
  return vec4<f32>(col.rgb, col.a * cov);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 3C: Optimized Million-Card SDF Primitive (drawIndirect + D32Sfloat Z)
// -----------------------------------------------------------------------------
inline constexpr au::StringView CARD_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> cards: array<Card2D>;
@group(0) @binding(2) var<storage, read> vis_cards: array<u32>;

struct CardOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) local_pos: vec2<f32>,
  @location(1) size: vec2<f32>,
  @location(2) header_color: vec4<f32>,
  @location(3) @interpolate(flat) state: u32,
  @location(4) @interpolate(flat) shape: u32,
};

@vertex
fn vs_card(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> CardOut {
  let card_idx = vis_cards[iid];
  let n = cards[card_idx];

  var corners = array<vec2<f32>, 6>(
    vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
    vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0), vec2<f32>(0.0, 1.0)
  );
  let uv = corners[vid];

  // Room outside the card for the selection halo.
  let pad = 5.0 / cam.zoom;
  let local_p = vec2<f32>(mix(-pad, n.w + pad, uv.x), mix(-pad, n.h + pad, uv.y));

  var st = 0u;
  if (card_idx == cam.selected_card || (n.flags & 4u) != 0u) { st = st | 1u; }
  if (card_idx == cam.hovered_card) { st = st | 2u; }
  if ((n.flags & 1u) != 0u) { st = st | 4u; }
  if ((n.flags & 2u) != 0u) { st = st | 8u; }
  if (card_idx == cam.dragging_card) { st = st | 16u; }

  var out: CardOut;
  out.pos = vec4<f32>(world_to_ndc(n.x + local_p.x, n.y + local_p.y, cam), card_surface_z(card_idx, cam), 1.0);
  out.local_pos = local_p;
  out.size = vec2<f32>(n.w, n.h);
  out.header_color = unpack_rgba(n.header_rgba);
  out.state = st;
  out.shape = (n.flags >> 8u) & 15u;
  return out;
}

@fragment
fn fs_card(in: CardOut) -> @location(0) vec4<f32> {
  return encode_output(fs_card_body(in), cam.output_is_srgb);
}

// Rounded box with its own radius per corner (y grows downward, so "top" is p.y < 0).
fn sd_box_corners(p: vec2<f32>, b: vec2<f32>, r_tl: f32, r_tr: f32, r_br: f32, r_bl: f32) -> f32 {
  let r = select(select(r_bl, r_br, p.x > 0.0), select(r_tl, r_tr, p.x > 0.0), p.y < 0.0);
  let q = abs(p) - b + vec2<f32>(r);
  return min(max(q.x, q.y), 0.0) + length(max(q, vec2<f32>(0.0))) - r;
}

// Signed distance (world units) to a card's outline. `local` runs from (0, 0) at the top left
// to `size`. Shapes (CardShape2D): 0 Panel, 1 Soft, 2 Chamfer, 3 Tag, 4 Subroutine,
// 5 RoundLeft, 6 RoundRight, 7 Folder, 8 Note.
fn card_shape_sd(local: vec2<f32>, size: vec2<f32>, shape: u32) -> f32 {
  let hs = size * 0.5;
  let p = local - hs;
  switch (shape) {
    case 1u: {
      return sd_rounded_box(p, hs, min(14.0, hs.y));
    }
    case 2u: {
      let q = abs(p) - hs;
      let d_box = length(max(q, vec2<f32>(0.0))) + min(max(q.x, q.y), 0.0);
      return max(d_box, (q.x + q.y + 11.0) * 0.70710678);
    }
    case 3u: {
      let d_box = sd_box_corners(p, hs, 5.0, 0.0, 0.0, 5.0);
      let t = min(14.0, hs.x);
      let k = t / max(hs.y, 1.0);
      let d_point = (p.x - hs.x + k * abs(p.y)) / sqrt(1.0 + k * k);
      return max(d_box, d_point);
    }
    case 4u: {
      return sd_rounded_box(p, hs, 4.0);
    }
    case 5u: {
      let r = min(22.0, hs.y);
      return sd_box_corners(p, hs, r, 4.0, 4.0, r);
    }
    case 6u: {
      let r = min(22.0, hs.y);
      return sd_box_corners(p, hs, 4.0, r, r, 4.0);
    }
    case 7u: {
      let body = sd_rounded_box(local - vec2<f32>(hs.x, hs.y + 3.5), vec2<f32>(hs.x, max(hs.y - 3.5, 0.0)), 6.0);
      let tab_w = min(72.0, size.x * 0.45);
      let tab = sd_rounded_box(local - vec2<f32>(tab_w * 0.5, 8.0), vec2<f32>(tab_w * 0.5, 8.0), 4.0);
      return min(body, tab);
    }
    case 8u: {
      let d_box = sd_rounded_box(p, hs, 3.0);
      return max(d_box, ((p.x - hs.x) - (p.y + hs.y) + 14.0) * 0.70710678);
    }
    default: {
      return sd_rounded_box(p, hs, 6.0);
    }
  }
}

fn fs_card_body(in: CardOut) -> vec4<f32> {
  let is_selected = (in.state & 1u) != 0u;
  let is_hovered = (in.state & 2u) != 0u;
  let has_slot = (in.state & 4u) != 0u;
  let has_error = (in.state & 8u) != 0u;
  let is_dragging = (in.state & 16u) != 0u;

  let lp = in.local_pos;
  let accent = in.header_color.rgb;
  let base = vec3<f32>(0.146, 0.141, 0.158);
  let mint = vec3<f32>(0.37, 0.92, 0.80);
  let alarm = vec3<f32>(0.94, 0.33, 0.33);

  let d_px = card_shape_sd(lp, in.size, in.shape) * cam.zoom;
  let card_cov = 1.0 - smoothstep(-0.6, 0.6, d_px);

  // Halo outside the outline: selection (mint), dragging (brighter, wider) or error (red).
  var halo_w = 0.0;
  var halo_col = mint;
  if (is_dragging) {
    halo_w = 4.0;
  } else if (is_selected) {
    halo_w = 3.0;
  } else if (has_error) {
    halo_w = 2.0;
    halo_col = alarm;
  }
  let halo_cov = select(0.0, (1.0 - smoothstep(halo_w - 0.7, halo_w + 0.5, d_px)) * smoothstep(-0.4, 0.6, d_px), halo_w > 0.0);
  if (card_cov <= 0.02 && halo_cov <= 0.02) { discard; }

  if (cam.lod_level == 1u) {
    var col = mix(base, accent, 0.32);
    col = mix(col, halo_col, step(0.02, halo_cov) * (1.0 - card_cov));
    return vec4<f32>(col, max(card_cov, halo_cov) * 0.98);
  }

  let in_title = 1.0 - smoothstep(29.5, 30.5, lp.y);
  var fill = base;
  var border_col = mix(base * 1.5, accent, 0.45);
  var border_w = 1.0;
  switch (in.shape) {
    case 1u: { // Soft: tinted all over
      fill = mix(mix(base, accent, 0.13), mix(base, accent, 0.24), in_title);
    }
    case 2u: { // Chamfer: plain body, accent rule along the top
      fill = mix(base, mix(base, accent, 0.10), in_title);
      fill = mix(fill, accent, 1.0 - smoothstep(2.6, 3.4, lp.y));
    }
    case 3u: { // Tag: tinted, stronger title
      fill = mix(mix(base, accent, 0.10), mix(base, accent, 0.30), in_title);
    }
    case 4u: { // Subroutine: rules inside both side edges
      fill = mix(base, mix(base, accent, 0.10), in_title);
      let rule = min(abs(lp.x - 6.0), abs(lp.x - (in.size.x - 6.0))) * cam.zoom;
      fill = mix(fill, accent, 1.0 - smoothstep(0.5, 1.3, rule));
    }
    case 5u, 6u: { // Round ends: accent outline
      fill = mix(base, mix(base, accent, 0.16), in_title);
      border_col = accent;
      border_w = 1.8;
    }
    case 7u: { // Folder: accent tab
      fill = mix(base, accent, 0.10);
      let tab_w = min(72.0, in.size.x * 0.45);
      let on_tab = step(lp.y, 7.0) * step(lp.x, tab_w);
      fill = mix(fill, mix(base, accent, 0.55), on_tab);
    }
    case 8u: { // Note: paper with a folded corner
      fill = mix(base, accent, 0.08);
      let fold = step(in.size.x - 14.0, lp.x) * step(lp.y, 14.0);
      fill = mix(fill, mix(base, accent, 0.40), fold);
    }
    default: { // Panel: accent spine on the left
      fill = mix(base, mix(base, accent, 0.10), in_title);
      fill = mix(fill, accent, 1.0 - smoothstep(3.6, 4.4, lp.x));
    }
  }

  // Hairline under the title row
  if (in.shape != 1u && in.shape != 3u) {
    let div = (1.0 - smoothstep(0.3, 1.0, abs(lp.y - 30.0) * cam.zoom)) * 0.10;
    fill = mix(fill, vec3<f32>(1.0), div * step(5.0, lp.x));
  }

  if (has_slot) {
    let box_center = vec2<f32>(in.size.x * 0.5, in.size.y - 20.0);
    let box_half = vec2<f32>(in.size.x * 0.5 - 12.0, 10.0);
    let vd = sd_rounded_box(lp - box_center, box_half, 3.0) * cam.zoom;
    let v_fill = 1.0 - smoothstep(-0.5, 0.5, vd);
    let v_bdr = v_fill * smoothstep(-1.5, -0.5, vd);
    let vbox_bg = select(base * 0.55, vec3<f32>(0.20, 0.08, 0.08), has_error);
    let vbox_bdr = select(mix(base, vec3<f32>(1.0), 0.16), alarm, has_error);
    fill = mix(fill, vbox_bg, v_fill);
    fill = mix(fill, vbox_bdr, v_bdr);
  }

  if (has_error) {
    border_col = alarm;
    border_w = 1.8;
  } else if (is_hovered && !is_selected) {
    border_col = mix(accent, vec3<f32>(1.0), 0.35);
    border_w = max(border_w, 1.5);
  }

  let border_mask = smoothstep(-border_w - 0.5, -border_w + 0.5, d_px);
  let card_col = mix(fill, border_col, border_mask);
  let a = max(card_cov, halo_cov);
  let col = mix(halo_col, card_col, clamp(card_cov / max(a, 1e-4), 0.0, 1.0));
  return vec4<f32>(col, a * 0.98);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 4: Instanced SDF Markers (Dots & Chevrons, drawIndirect + D32Sfloat Z)
// -----------------------------------------------------------------------------
inline constexpr au::StringView MARKER_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> markers: array<Marker2D>;
@group(0) @binding(2) var<storage, read> vis_markers: array<u32>;

struct MarkerOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) local_p: vec2<f32>,
  @location(1) color: vec4<f32>,
  @location(2) @interpolate(flat) marker_flags: u32,
  @location(3) @interpolate(flat) marker_state: u32,
};

@vertex
fn vs_marker(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> MarkerOut {
  let m_idx = vis_markers[iid];
  let m = markers[m_idx];
  var corners = array<vec2<f32>, 6>(
    vec2<f32>(-1.0, -1.0), vec2<f32>(1.0, -1.0), vec2<f32>(-1.0, 1.0),
    vec2<f32>(1.0, -1.0), vec2<f32>(1.0, 1.0), vec2<f32>(-1.0, 1.0)
  );
  let c = corners[vid];
  let local_p = c * 12.0;

  var mstate = 0u;
  if (cam.hovered_marker != 0xFFFFFFFFu && m_idx == cam.hovered_marker) { mstate = mstate | 1u; }
  if (cam.snap_marker != 0xFFFFFFFFu && m_idx == cam.snap_marker) { mstate = mstate | 2u; }

  let owner_card = m.marker_flags >> 3u;
  var out: MarkerOut;
  out.pos = vec4<f32>(world_to_ndc(m.world_x + local_p.x, m.world_y + local_p.y, cam),
                      card_detail_z(owner_card, cam), 1.0);
  out.local_p = local_p;
  out.color = unpack_rgba(m.rgba);
  out.marker_flags = m.marker_flags;
  out.marker_state = mstate;
  return out;
}

@fragment
fn fs_marker(in: MarkerOut) -> @location(0) vec4<f32> {
  return encode_output(fs_marker_body(in), cam.output_is_srgb);
}

fn fs_marker_body(in: MarkerOut) -> vec4<f32> {
  let is_flow = (in.marker_flags & 2u) != 0u;
  let is_connected = (in.marker_flags & 4u) != 0u;
  let is_hovered = (in.marker_state & 1u) != 0u;
  let is_snap = (in.marker_state & 2u) != 0u;

  // Flow (exec) pins are upright bars; data pins are rounded squares.
  var d_world: f32;
  if (is_flow) {
    d_world = sd_rounded_box(in.local_p, vec2<f32>(2.6, 6.2), 2.4);
  } else {
    d_world = sd_rounded_box(in.local_p, vec2<f32>(4.3, 4.3), 1.6);
  }
  let d_px = d_world * cam.zoom;
  let cov = 1.0 - smoothstep(-0.6, 0.6, d_px);

  var ring_cov = 0.0;
  var ring_col = vec3<f32>(0.37, 0.92, 0.80);
  if (is_snap || is_hovered) {
    let ring_d = (d_world - select(2.6, 3.4, is_snap)) * cam.zoom;
    let ring_w = select(0.8, 1.1, is_snap);
    ring_cov = (1.0 - smoothstep(ring_w - 0.5, ring_w + 0.5, abs(ring_d))) * select(0.8, 1.0, is_snap);
  }

  let total_a = max(cov, ring_cov);
  if (total_a <= 0.01) { discard; }

  var col = in.color.rgb;
  if (!is_connected) {
    // Open pin: outline in its colour around a dark core
    let inner = 1.0 - smoothstep(-2.0, -1.1, d_px);
    col = mix(col, mix(vec3<f32>(0.10, 0.098, 0.112), col, 0.18), inner);
  }
  if (is_hovered || is_snap) {
    col = min(col * 1.2 + vec3<f32>(0.12), vec3<f32>(1.0));
  }

  let out_rgb = mix(ring_col, col, clamp(cov / max(total_a, 1e-4), 0.0, 1.0));
  return vec4<f32>(out_rgb, total_a);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 5: Instanced SDF Font Atlas Text (D32Sfloat Z-tested against Cards)
// -----------------------------------------------------------------------------
inline constexpr au::StringView TEXT_WGSL = R"wgsl(
@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<storage, read> glyphs: array<GlyphQuad>;
@group(0) @binding(2) var atlas_tex: texture_2d<f32>;
@group(0) @binding(3) var atlas_samp: sampler;

struct TextOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) color: vec4<f32>,
};

@vertex
fn vs_text(@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> TextOut {
  let g = glyphs[iid];
  var corners = array<vec2<f32>, 6>(
    vec2<f32>(0.0, 0.0), vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0),
    vec2<f32>(1.0, 0.0), vec2<f32>(1.0, 1.0), vec2<f32>(0.0, 1.0)
  );
  let c = corners[vid];
  let wx = g.x + c.x * g.w;
  let wy = g.y + c.y * g.h;

  let u0 = f32(g.uv_min & 0xFFFFu) / 65535.0;
  let v0 = f32((g.uv_min >> 16u) & 0xFFFFu) / 65535.0;
  let u1 = f32(g.uv_max & 0xFFFFu) / 65535.0;
  let v1 = f32((g.uv_max >> 16u) & 0xFFFFu) / 65535.0;

  var out: TextOut;
  out.pos = vec4<f32>(world_to_ndc(wx, wy, cam), card_detail_z(g.owner_id, cam), 1.0);
  out.uv = vec2<f32>(mix(u0, u1, c.x), mix(v0, v1, c.y));
  out.color = unpack_rgba(g.rgba);
  return out;
}

@fragment
fn fs_text(in: TextOut) -> @location(0) vec4<f32> {
  return encode_output(fs_text_body(in), cam.output_is_srgb);
}

fn fs_text_body(in: TextOut) -> vec4<f32> {
  let sd = textureSample(atlas_tex, atlas_samp, in.uv).r - 0.5;
  let w = max(fwidth(sd), 0.025);
  let alpha = smoothstep(-w, w, sd) * in.color.a;
  if (alpha <= 0.02) { discard; }
  return vec4<f32>(in.color.rgb, alpha);
}
)wgsl";

// -----------------------------------------------------------------------------
// Pass 6: Immediate-Mode Live Wire Preview Overlay (32-segment smooth Bezier)
// -----------------------------------------------------------------------------
inline constexpr au::StringView OVERLAY_WIRE_WGSL = R"wgsl(
struct OverlayWireUniforms {
  x0: f32,
  y0: f32,
  x1: f32,
  y1: f32,
  rgba: u32,
  is_snapped: u32,
  is_active: u32,
  pad: u32,
};

@group(0) @binding(0) var<uniform> cam: CameraUniforms;
@group(0) @binding(1) var<uniform> wire: OverlayWireUniforms;

struct WireOut {
  @builtin(position) pos: vec4<f32>,
  @location(0) side: f32,
  @location(1) t_along: f32,
  @location(2) color: vec4<f32>,
  @location(3) half_width_px: f32,
  @location(4) @interpolate(flat) is_snapped: u32,
};

fn eval_bezier_w(p0: vec2<f32>, p1: vec2<f32>, p2: vec2<f32>, p3: vec2<f32>, t: f32) -> vec2<f32> {
  let mt = 1.0 - t;
  let mt2 = mt * mt;
  let t2 = t * t;
  return (mt2 * mt) * p0 + (3.0 * mt2 * t) * p1 + (3.0 * mt * t2) * p2 + (t2 * t) * p3;
}

fn eval_bezier_tan_w(p0: vec2<f32>, p1: vec2<f32>, p2: vec2<f32>, p3: vec2<f32>, t: f32) -> vec2<f32> {
  let mt = 1.0 - t;
  return 3.0 * mt * mt * (p1 - p0) + 6.0 * mt * t * (p2 - p1) + 3.0 * t * t * (p3 - p2);
}

@vertex
fn vs_overlay_wire(@builtin(vertex_index) vid: u32) -> WireOut {
  let num_segs = 32u;
  let seg = vid / 6u;
  let corner = vid % 6u;

  var t_sel = array<u32, 6>(0u, 1u, 0u, 1u, 1u, 0u);
  var s_sel = array<f32, 6>(-1.0, -1.0, 1.0, -1.0, 1.0, 1.0);

  let t = f32(seg + t_sel[corner]) / f32(num_segs);
  let side = s_sel[corner];

  let p0 = vec2<f32>(wire.x0, wire.y0);
  let p3 = vec2<f32>(wire.x1, wire.y1);
  let dx = max(abs(wire.x1 - wire.x0) * 0.5, 40.0);
  let p1 = vec2<f32>(wire.x0 + dx, wire.y0);
  let p2 = vec2<f32>(wire.x1 - dx, wire.y1);

  let pos_w = eval_bezier_w(p0, p1, p2, p3, t);
  let tan_w = eval_bezier_tan_w(p0, p1, p2, p3, t);
  let dir = tan_w / max(length(tan_w), 1e-4);
  let normal = vec2<f32>(-dir.y, dir.x);

  let half_w_px = select(2.0, 2.75, wire.is_snapped != 0u);
  let aa_pad_px = 1.6;
  let expand_world = (half_w_px + aa_pad_px) / cam.zoom;
  let final_w = pos_w + normal * (side * expand_world);

  var col = unpack_rgba(wire.rgba);
  if (wire.is_snapped != 0u) {
    col = vec4<f32>(mix(col.rgb, vec3<f32>(0.35, 1.0, 0.62), 0.35), 1.0);
  } else {
    col = vec4<f32>(min(col.rgb * 1.25 + vec3<f32>(0.12), vec3<f32>(1.0)), 0.95);
  }

  var out: WireOut;
  out.pos = vec4<f32>(world_to_ndc(final_w.x, final_w.y, cam), 0.005, 1.0);
  out.side = side * (half_w_px + aa_pad_px);
  out.t_along = t;
  out.color = col;
  out.half_width_px = half_w_px;
  out.is_snapped = wire.is_snapped;
  return out;
}

@fragment
fn fs_overlay_wire(in: WireOut) -> @location(0) vec4<f32> {
  return encode_output(fs_overlay_wire_body(in), cam.output_is_srgb);
}

fn fs_overlay_wire_body(in: WireOut) -> vec4<f32> {
  let dist_px = abs(in.side);
  let cov = 1.0 - smoothstep(in.half_width_px - 0.7, in.half_width_px + 0.7, dist_px);
  if (cov <= 0.01) { discard; }

  var pulse = 1.0;
  if (in.is_snapped == 0u) {
    let wave = sin((in.t_along * 18.0 - cam.time_sec * 8.0) * 3.14159);
    pulse = 0.78 + 0.22 * wave;
  }
  return vec4<f32>(in.color.rgb * pulse, in.color.a * cov);
}
)wgsl";

} // namespace iavis::canvas2d_wgsl
