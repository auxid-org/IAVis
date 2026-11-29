// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file iavis-text.cppm
 * @brief Resolution-independent SDF font atlas, text measurement, and instanced glyph quad batching.
 * @module iavis.text
 */

module;

#include <auxid/macros.hpp>

export module iavis.text;

export import auxid;
export import iavis.spatial;

export namespace iavis
{
  struct SdfAtlasInfo
  {
    const u8 *pixels = nullptr;
    u32 width = 0;
    u32 height = 0;
    f32 px_range = 12.0f;
  };

  enum class TextAlign : u8
  {
    Left = 0,
    Right = 1,
    Center = 2,
  };

  // 32-byte GPU-aligned packed SDF glyph quad (unorm16x2 UVs + RGBA8 + owner/Z-order index).
  struct alignas(16) GlyphQuad
  {
    f32 x;
    f32 y;
    f32 w;
    f32 h;
    u32 uv_min;   // u0 (low 16) | v0 (high 16) normalized 0..65535
    u32 uv_max;   // u1 (low 16) | v1 (high 16) normalized 0..65535
    u32 rgba;     // packed RGBA8
    u32 owner_id; // owning card/primitive index for hardware Z-ordering (or INVALID_INDEX for top overlay)
  };
  static_assert(sizeof(GlyphQuad) == 32);

  [[nodiscard]] auto get_default_sdf_atlas() noexcept -> SdfAtlasInfo;

  // Measures advance width of an ASCII string at the given world font size.
  [[nodiscard]] auto measure_text(au::StringView text, f32 font_size) noexcept -> f32;

  // Appends packed GlyphQuad instances for a single text run into `out_glyphs` (up to `max_glyphs`).
  auto emit_text(au::StringView text, f32 x, f32 center_y, f32 font_size, f32 max_width, u32 rgba, TextAlign align,
                 u32 owner_id, u32 max_glyphs, au::Vec<GlyphQuad> &out_glyphs) -> void;
} // namespace iavis
