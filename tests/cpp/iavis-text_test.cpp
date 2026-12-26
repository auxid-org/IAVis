// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

import auxid;
import auxid.test;
import iavis.text;

using namespace au;
using namespace iavis;

AU_PROFILE(trusted, "the macros of auxid.test register tests before main");

namespace
{
  struct IAVisTextTestBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "iavis::text";
    }

    auto declare_tests() -> void override
    {
      add_test("default_sdf_atlas_valid", [this] { return test_atlas(); });
      add_test("measure_and_emit_glyph_quads", [this] { return test_emit(); });
    }

    auto test_atlas() -> bool
    {
      const SdfAtlasInfo atlas = default_sdf_atlas();
      if (!check_eq(atlas.pixels.size(), usize(512 * 192), "one byte for each pixel"))
        return false;
      if (!check_eq(atlas.width, 512u, "atlas width 512"))
        return false;
      if (!check_eq(atlas.height, 192u, "atlas height 192"))
        return false;
      if (!check(atlas.px_range > 1.0f, "atlas px_range > 1"))
        return false;

      u64 sum = 0;
      for (u32 i = 0; i < atlas.width * atlas.height; ++i)
        sum += atlas.pixels[i];
      if (!check(sum > 0u, "atlas contains non-zero SDF texels"))
        return false;
      return true;
    }

    auto test_emit() -> bool
    {
      const f32 w_short = measure_text("Hi", 14.0f);
      const f32 w_long = measure_text("Hello IAVis!", 14.0f);
      if (!check(w_short > 0.0f && w_long > w_short, "measure_text monotonic"))
        return false;

      Vec<GlyphQuad> glyphs;
      append_text("Node_01", 10.0f, 20.0f, {.owner_id = 42}, glyphs);
      if (!check_eq(glyphs.size(), usize(7), "emits 7 glyphs"))
        return false;
      for (usize i = 0; i < glyphs.size(); ++i)
      {
        const GlyphQuad &g = glyphs[i];
        if (!check_eq(g.owner_id, 42u, "owner_id propagated"))
          return false;
        if (!check(g.w > 0.0f && g.h > 0.0f, "glyph positive size"))
          return false;
      }

      Vec<GlyphQuad> right_glyphs;
      append_text("ABC", 100.0f, 20.0f, {.align = TextAlign::Right}, right_glyphs);
      if (!check_eq(right_glyphs.size(), usize(3), "right-aligned emits 3 glyphs"))
        return false;
      if (!check(right_glyphs[0].x < 100.0f, "right-aligned starts left of anchor x"))
        return false;

      Vec<GlyphQuad> capped;
      append_text("0123456789", 0.0f, 0.0f, {.max_glyph_count = 4}, capped);
      if (!check_eq(capped.size(), usize(4), "max_glyphs cap respected"))
        return false;

      Vec<GlyphQuad> narrow;
      append_text("0123456789", 0.0f, 0.0f, {.max_width = 30.0f}, narrow);
      if (!check(!narrow.empty() && narrow.size() < 10, "what does not fit is left out"))
        return false;
      return true;
    }
  };

  const test::AutoRegister<IAVisTextTestBlock> _registered;
} // namespace
