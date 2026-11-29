// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

/**
 * @file text.cpp
 * @brief Built-in R8 SDF font atlas accessor, text measurement, and glyph quad packer.
 */

module;

#include <auxid/macros.hpp>
#include "../hpp/iavis_font_atlas.hpp"

#include <algorithm>

module iavis.text;

namespace iavis
{
  auto get_default_sdf_atlas() noexcept -> SdfAtlasInfo
  {
    return SdfAtlasInfo{
        .pixels = font_data::ATLAS_PIXELS,
        .width = font_data::ATLAS_WIDTH,
        .height = font_data::ATLAS_HEIGHT,
        .px_range = font_data::SDF_PX_RANGE,
    };
  }

  auto measure_text(au::StringView text, f32 font_size) noexcept -> f32
  {
    f32 w = 0.0f;
    for (char ch : text)
    {
      const u8 code = static_cast<u8>(ch);
      if (code >= 32u && code < 128u)
        w += font_data::GLYPHS[code - 32u].advance * font_size;
    }
    return w;
  }

  auto emit_text(au::StringView text, f32 x, f32 center_y, f32 font_size, f32 max_width, u32 rgba, TextAlign align,
                 u32 owner_id, u32 max_glyphs, au::Vec<GlyphQuad> &out_glyphs) -> void
  {
    if (text.empty() || out_glyphs.size() >= max_glyphs)
      return;

    const f32 baseline_y = center_y + font_size * 0.34f;
    f32 pen_x = x;

    if (align == TextAlign::Right)
    {
      const f32 total_w = std::min(max_width, measure_text(text, font_size));
      pen_x = x - total_w;
    }
    else if (align == TextAlign::Center)
    {
      const f32 total_w = std::min(max_width, measure_text(text, font_size));
      pen_x = x - 0.5f * total_w;
    }

    const f32 limit_x = pen_x + max_width;

    for (char ch : text)
    {
      if (out_glyphs.size() >= max_glyphs)
        return;

      const u8 code = static_cast<u8>(ch);
      if (code < 32u || code >= 128u)
        continue;

      const auto &m = font_data::GLYPHS[code - 32u];
      const f32 adv = m.advance * font_size;

      if (pen_x + adv > limit_x)
        break;

      if (code != 32u)
      {
        const f32 gx0 = pen_x + m.x0 * font_size;
        const f32 gy0 = baseline_y + m.y0 * font_size;
        const f32 gw = (m.x1 - m.x0) * font_size;
        const f32 gh = (m.y1 - m.y0) * font_size;

        const u32 uv_min = static_cast<u32>(m.u0) | (static_cast<u32>(m.v0) << 16u);
        const u32 uv_max = static_cast<u32>(m.u1) | (static_cast<u32>(m.v1) << 16u);

        out_glyphs.push_back(GlyphQuad{
            .x = gx0,
            .y = gy0,
            .w = gw,
            .h = gh,
            .uv_min = uv_min,
            .uv_max = uv_max,
            .rgba = rgba,
            .owner_id = owner_id,
        });
      }

      pen_x += adv;
    }
  }
} // namespace iavis
