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

  // Caches laid-out glyph runs per owner (a card, a label, ...) between frames.
  //
  // A run is stored relative to the owner's origin and keyed by a caller-computed 64-bit
  // content key (hash whatever changes the text: strings, widths, colors, flags). emit() copies
  // the cached run shifted to the current origin, or calls layout(origin_x, origin_y, out) to lay
  // it out again when the key changed. Moving an owner therefore costs a copy, not a layout.
  // Stale runs are never reused; once MAX_POOL_GLYPHS accumulate the cache starts over.
  class TextRunCache
  {
public:
    static constexpr u32 MAX_POOL_GLYPHS = 1u << 18; // 8 MB of quads

    // Call once per frame. A different `generation` (owner ids were reassigned, e.g. a new scene)
    // drops every run.
    auto begin_frame(u64 generation) -> void
    {
      last_hits = 0;
      last_misses = 0;
      if (generation != m_generation)
      {
        clear();
        m_generation = generation;
      }
    }

    auto clear() -> void
    {
      m_runs.clear();
      m_pool.clear();
    }

    // Appends the owner's glyphs to `out` (never past max_glyphs in total).
    template<typename LayoutFn>
    auto emit(u32 owner, u64 key, f32 origin_x, f32 origin_y, u32 max_glyphs, au::Vec<GlyphQuad> &out,
              LayoutFn &&layout) -> void
    {
      if (out.size() >= max_glyphs)
        return;
      Run *run = m_runs.find(owner);
      if (run == nullptr || run->key != key)
      {
        ++last_misses;
        m_scratch.clear();
        layout(origin_x, origin_y, m_scratch);
        const u32 count = static_cast<u32>(m_scratch.size());
        if (m_pool.size() + count > MAX_POOL_GLYPHS)
        {
          clear();
          run = nullptr;
        }
        const u32 start = static_cast<u32>(m_pool.size());
        for (const GlyphQuad &g : m_scratch)
        {
          GlyphQuad rel = g;
          rel.x -= origin_x;
          rel.y -= origin_y;
          m_pool.push_back(rel);
        }
        const Run fresh{.key = key, .start = start, .count = count};
        if (run == nullptr)
        {
          m_runs.insert_or_assign(owner, fresh);
          run = m_runs.find(owner);
        }
        else
        {
          *run = fresh;
        }
      }
      else
      {
        ++last_hits;
      }

      const usize n = (run->count < max_glyphs - out.size()) ? run->count : (max_glyphs - out.size());
      for (usize i = 0; i < n; ++i)
      {
        GlyphQuad g = m_pool[run->start + i];
        g.x += origin_x;
        g.y += origin_y;
        out.push_back(g);
      }
    }

    [[nodiscard]] auto pool_glyphs() const noexcept -> u32
    {
      return static_cast<u32>(m_pool.size());
    }

    u32 last_hits = 0;
    u32 last_misses = 0;

private:
    struct Run
    {
      u64 key = 0;
      u32 start = 0;
      u32 count = 0;
    };

    au::HashMap<u32, Run> m_runs;
    au::Vec<GlyphQuad> m_pool;
    au::Vec<GlyphQuad> m_scratch;
    u64 m_generation = ~0ULL;
  };
} // namespace iavis
