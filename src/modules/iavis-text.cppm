// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Letters as distances to their edges, which stay sharp at every size, and text made of them.

module;

#include <algorithm>

#include <auxid/macros.hpp>

export module iavis.text;

export import auxid;
export import iavis.spatial;

export namespace iavis
{
  using namespace au;

  // One byte for each pixel, row by row.
  struct SdfAtlasInfo
  {
    Span<const u8> pixels{};
    u32 width{0};
    u32 height{0};
    // How many pixels the distances reach.
    f32 px_range{12.0f};
  };

  enum class TextAlign : u8
  {
    Left = 0,
    Right = 1,
    Center = 2,
  };

  // One letter as the shaders read it.
  struct alignas(16) GlyphQuad
  {
    f32 x{0.0f};
    f32 y{0.0f};
    f32 w{0.0f};
    f32 h{0.0f};
    // Where it is in the atlas, from 0 to 65535: x in the low half and y in the high one.
    u32 uv_min{0};
    u32 uv_max{0};
    u32 rgba{0};
    // As in TextOptions.
    u32 owner_id{INVALID_INDEX};
  };
  static_assert(sizeof(GlyphQuad) == 32);

  [[nodiscard]] auto default_sdf_atlas() -> SdfAtlasInfo;

  // How wide a line of ASCII text is.
  [[nodiscard]] auto measure_text(StringView text, f32 font_size) -> f32;

  struct TextOptions
  {
    f32 font_size{14.0f};
    // What does not fit is left out.
    f32 max_width{1.0e30f};
    u32 rgba{0xFFFF'FFFFu};
    TextAlign align{TextAlign::Left};
    // The card or primitive that it lies on, or INVALID_INDEX for on top of everything.
    u32 owner_id{INVALID_INDEX};
    // The most that `out` may have in the end.
    u32 max_glyph_count{1u << 18};
  };

  // Adds one line of text to `out`. `x` is its left end, its right end or its middle, depending on the alignment.
  auto append_text(StringView text, f32 x, f32 center_y, const TextOptions &options, Vec<GlyphQuad> &out) -> void;

  // Keeps text from picture to picture, so that it is only laid out again when it has changed.
  //
  // Each run of text belongs to an owner, such as a card, and lies relative to it. A moved card costs a copy. `key` says
  // what is written: any number that changes with everything that the text depends on, such as a hash.
  class TextRunCache
  {
public:
    // After more letters than this it starts over. They take 8 MiB.
    static constexpr u32 MAX_KEPT_GLYPH_COUNT = 1u << 18;

    // Before the first append() of each picture. Another `generation` says that the owners are others now.
    auto begin_frame(u64 generation) -> void
    {
      m_hit_count = 0;
      m_miss_count = 0;
      if (generation != m_generation)
      {
        clear();
        m_generation = generation;
      }
    }

    auto clear() -> void
    {
      m_runs.clear();
      m_glyphs.clear();
    }

    // Adds the text of `owner` to `out`, which gets no more than `max_glyph_count` letters in total. If the text is not
    // there yet, `layout(x, y, Vec<GlyphQuad> &)` adds it, for example with append_text().
    template<typename Layout>
    auto append(u32 owner, u64 key, f32 x, f32 y, u32 max_glyph_count, Vec<GlyphQuad> &out, Layout &&layout) -> void
    {
      if (out.size() >= max_glyph_count)
        return;
      const Run run = find_or_lay_out(owner, key, x, y, layout);
      const usize count = std::min<usize>(run.count, max_glyph_count - out.size());
      for (usize i = 0; i < count; ++i)
      {
        GlyphQuad glyph = m_glyphs[run.start + i];
        glyph.x += x;
        glyph.y += y;
        out.push_back(glyph);
      }
    }

    // How many runs were there since begin_frame(), and how many were laid out.
    [[nodiscard]] auto hit_count() const -> u32
    {
      return m_hit_count;
    }

    [[nodiscard]] auto miss_count() const -> u32
    {
      return m_miss_count;
    }

    [[nodiscard]] auto kept_glyph_count() const -> u32
    {
      return static_cast<u32>(m_glyphs.size());
    }

private:
    struct Run
    {
      u64 key{0};
      u32 start{0};
      u32 count{0};
    };

    template<typename Layout> auto find_or_lay_out(u32 owner, u64 key, f32 x, f32 y, Layout &layout) -> Run
    {
      if (const auto kept = m_runs.get(owner); kept.has_value() && kept->get().key == key)
      {
        ++m_hit_count;
        return kept->get();
      }
      ++m_miss_count;
      Vec<GlyphQuad> glyphs;
      layout(x, y, glyphs);
      if (m_glyphs.size() + glyphs.size() > MAX_KEPT_GLYPH_COUNT)
        clear();
      const Run run{
          .key = key, .start = static_cast<u32>(m_glyphs.size()), .count = static_cast<u32>(glyphs.size())};
      for (GlyphQuad glyph : glyphs)
      {
        glyph.x -= x;
        glyph.y -= y;
        m_glyphs.push_back(glyph);
      }
      m_runs.insert_or_assign(owner, run);
      return run;
    }

    HashMap<u32, Run> m_runs;
    // Also has runs that nothing refers to any more.
    Vec<GlyphQuad> m_glyphs;
    u64 m_generation{0};
    u32 m_hit_count{0};
    u32 m_miss_count{0};
  };
} // namespace iavis
