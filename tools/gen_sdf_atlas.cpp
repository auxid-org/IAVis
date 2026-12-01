#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

// Exact 1D squared Euclidean distance transform (Felzenszwalb & Huttenlocher 2012), O(N).
static void edt1d(const float *f, float *d, int n, std::vector<int> &v, std::vector<float> &z)
{
  constexpr float INF = 1e20f;
  int k = 0;
  v[0] = 0;
  z[0] = -INF;
  z[1] = INF;
  for (int q = 1; q < n; ++q)
  {
    float s = ((f[q] + static_cast<float>(q * q)) - (f[v[k]] + static_cast<float>(v[k] * v[k]))) /
              static_cast<float>(2 * q - 2 * v[k]);
    while (s <= z[k])
    {
      --k;
      s = ((f[q] + static_cast<float>(q * q)) - (f[v[k]] + static_cast<float>(v[k] * v[k]))) /
          static_cast<float>(2 * q - 2 * v[k]);
    }
    ++k;
    v[k] = q;
    z[k] = s;
    z[k + 1] = INF;
  }
  k = 0;
  for (int q = 0; q < n; ++q)
  {
    while (z[k + 1] < static_cast<float>(q))
      ++k;
    const float dx = static_cast<float>(q - v[k]);
    d[q] = dx * dx + f[v[k]];
  }
}

static void edt2d(std::vector<float> &grid, int w, int h)
{
  const int max_dim = std::max(w, h);
  std::vector<float> f(max_dim), d(max_dim), z(max_dim + 1);
  std::vector<int> v(max_dim);

  // Columns
  for (int x = 0; x < w; ++x)
  {
    for (int y = 0; y < h; ++y)
      f[y] = grid[y * w + x];
    edt1d(f.data(), d.data(), h, v, z);
    for (int y = 0; y < h; ++y)
      grid[y * w + x] = d[y];
  }
  // Rows
  for (int y = 0; y < h; ++y)
  {
    for (int x = 0; x < w; ++x)
      f[x] = grid[y * w + x];
    edt1d(f.data(), d.data(), w, v, z);
    for (int x = 0; x < w; ++x)
      grid[y * w + x] = std::sqrt(d[x]);
  }
}

int main(int argc, char **argv)
{
  // The font must be one whose licence allows redistributing data derived from it (for example SIL OFL 1.1).
  // Never point this at a system font: macOS fonts such as Helvetica Neue are not licensed for redistribution.
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: %s <font.ttf|font.otf> [out.hpp]\n", argv[0]);
    return 1;
  }
  const char *font_path = argv[1];
  const char *out_path = (argc > 2) ? argv[2] : "iavis_font_atlas.hpp";

  // 16 cols x 6 rows = 96 cells (ASCII 32..127), each cell 32x32 -> 512x192 R8 atlas (96 KB!)
  constexpr int COLS = 16;
  constexpr int ROWS = 6;
  constexpr int CELL = 32;
  constexpr int ATLAS_W = COLS * CELL; // 512
  constexpr int ATLAS_H = ROWS * CELL; // 192
  constexpr int SS = 4;                // 4x supersampling -> 128x128 raster per glyph
  constexpr int HR = CELL * SS;        // 128
  constexpr float FONT_PX = 18.0f;     // glyph size in SDF cell coordinates (leaves 7px SDF spread margin!)
  constexpr float SPREAD = 6.0f;       // SDF spread in cell pixels

  CGDataProviderRef provider = CGDataProviderCreateWithFilename(font_path);
  if (!provider)
  {
    std::fprintf(stderr, "Failed to read font file %s\n", font_path);
    return 1;
  }
  CGFontRef cg_font = CGFontCreateWithDataProvider(provider);
  CGDataProviderRelease(provider);
  if (!cg_font)
  {
    std::fprintf(stderr, "%s is not a font CoreGraphics can load\n", font_path);
    return 1;
  }
  CTFontRef font = CTFontCreateWithGraphicsFont(cg_font, FONT_PX * SS, nullptr, nullptr);
  CGFontRelease(cg_font);
  if (!font)
  {
    std::fprintf(stderr, "Failed to create a CoreText font from %s\n", font_path);
    return 1;
  }

  char ps_name[256] = "unknown";
  if (CFStringRef name = CTFontCopyPostScriptName(font))
  {
    CFStringGetCString(name, ps_name, sizeof(ps_name), kCFStringEncodingUTF8);
    CFRelease(name);
  }

  const float ascent = static_cast<float>(CTFontGetAscent(font)) / (FONT_PX * SS);
  const float descent = static_cast<float>(CTFontGetDescent(font)) / (FONT_PX * SS);

  CGColorSpaceRef gray_cs = CGColorSpaceCreateDeviceGray();
  std::vector<uint8_t> hr_buf(HR * HR, 0);
  CGContextRef ctx = CGBitmapContextCreate(hr_buf.data(), HR, HR, 8, HR, gray_cs, kCGImageAlphaNone);
  CGContextSetAllowsAntialiasing(ctx, true);
  CGContextSetShouldAntialias(ctx, true);
  CGContextSetAllowsFontSmoothing(ctx, false);

  std::vector<uint8_t> atlas(ATLAS_W * ATLAS_H, 0);

  struct Metric
  {
    float advance; // normalized to 1em (FONT_PX)
    float plane_x0, plane_y0, plane_x1, plane_y1;
    uint16_t u0, v0, u1, v1;
  };
  Metric metrics[96]{};

  std::vector<float> dist_out(HR * HR);
  std::vector<float> dist_in(HR * HR);

  constexpr float INF = 1e20f;
  const float baseline_y = 7.0f * SS; // bottom padding in HR coords (CoreGraphics Y is bottom-up)
  const float origin_x = 7.0f * SS;

  for (int code = 32; code < 128; ++code)
  {
    const int idx = code - 32;
    const int col = idx % COLS;
    const int row = idx / COLS;

    UniChar ch = static_cast<UniChar>(code);
    CGGlyph glyph = 0;
    CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1);

    CGSize adv{};
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &adv, 1);

    std::fill(hr_buf.begin(), hr_buf.end(), 0);
    CGContextSetGrayFillColor(ctx, 1.0, 1.0);
    CGPoint pos = CGPointMake(origin_x, baseline_y);
    CTFontDrawGlyphs(font, &glyph, &pos, 1, ctx);

    // Build inside/outside binary grids.
    // Note: CGBitmapContext memory already stores row 0 as the TOP of the glyph
    // (CoreGraphics flips drawing Y into top-down buffer rows), so read y directly.
    for (int y = 0; y < HR; ++y)
    {
      for (int x = 0; x < HR; ++x)
      {
        const bool inside = hr_buf[y * HR + x] >= 128;
        dist_out[y * HR + x] = inside ? 0.0f : INF;
        dist_in[y * HR + x] = inside ? INF : 0.0f;
      }
    }

    edt2d(dist_out, HR, HR);
    edt2d(dist_in, HR, HR);

    const float spread_hr = SPREAD * SS;
    for (int cy = 0; cy < CELL; ++cy)
    {
      for (int cx = 0; cx < CELL; ++cx)
      {
        // Sample center of 4x4 high-res block
        const int hx = cx * SS + SS / 2;
        const int hy = cy * SS + SS / 2;
        const float sd = (dist_in[hy * HR + hx] - dist_out[hy * HR + hx]) / spread_hr;
        const float norm = std::clamp(0.5f + 0.5f * sd, 0.0f, 1.0f);
        atlas[(row * CELL + cy) * ATLAS_W + (col * CELL + cx)] = static_cast<uint8_t>(std::lround(norm * 255.0f));
      }
    }

    // Plane bounds relative to pen origin (x=0, y=baseline; Y-down screen coords!)
    // Cell maps [0, CELL] -> x in [-origin_x/SS, (HR - origin_x)/SS], y (down) in [-(HR - baseline_y)/SS, baseline_y/SS]
    const float inv_em = 1.0f / FONT_PX;
    metrics[idx] = Metric{
        .advance = static_cast<float>(adv.width) / (FONT_PX * SS),
        .plane_x0 = -(origin_x / SS) * inv_em,
        .plane_y0 = -((HR - baseline_y) / SS) * inv_em,
        .plane_x1 = ((HR - origin_x) / SS) * inv_em,
        .plane_y1 = (baseline_y / SS) * inv_em,
        .u0 = static_cast<uint16_t>(std::lround((static_cast<float>(col * CELL) / ATLAS_W) * 65535.0f)),
        .v0 = static_cast<uint16_t>(std::lround((static_cast<float>(row * CELL) / ATLAS_H) * 65535.0f)),
        .u1 = static_cast<uint16_t>(std::lround((static_cast<float>((col + 1) * CELL) / ATLAS_W) * 65535.0f)),
        .v1 = static_cast<uint16_t>(std::lround((static_cast<float>((row + 1) * CELL) / ATLAS_H) * 65535.0f)),
    };
  }

  CGContextRelease(ctx);
  CGColorSpaceRelease(gray_cs);
  CFRelease(font);

  FILE *fp = std::fopen(out_path, "wb");
  if (!fp)
  {
    std::fprintf(stderr, "Failed to open %s\n", out_path);
    return 1;
  }

  std::fprintf(fp,
               "// Generated by tools/gen_sdf_atlas.cpp from the font '%s'. Do not edit by hand.\n"
               "// See the font's licence next to this file for the terms that apply to this data.\n\n",
               ps_name);
  std::fprintf(fp, "#pragma once\n#include <cstdint>\n\nnamespace iavis::font_data {\n");
  std::fprintf(fp, "inline constexpr uint32_t ATLAS_WIDTH = %d;\n", ATLAS_W);
  std::fprintf(fp, "inline constexpr uint32_t ATLAS_HEIGHT = %d;\n", ATLAS_H);
  std::fprintf(fp, "inline constexpr float FONT_ASCENT = %.5ff;\n", ascent);
  std::fprintf(fp, "inline constexpr float FONT_DESCENT = %.5ff;\n", descent);
  std::fprintf(fp, "inline constexpr float SDF_PX_RANGE = %.2ff;\n\n", SPREAD * 2.0f);
  std::fprintf(fp, "struct GlyphMetric {\n"
                   "  float advance;\n"
                   "  float x0, y0, x1, y1;\n"
                   "  uint16_t u0, v0, u1, v1;\n"
                   "};\n\n");
  std::fprintf(fp, "inline constexpr GlyphMetric GLYPHS[96] = {\n");
  for (int i = 0; i < 96; ++i)
  {
    const auto &m = metrics[i];
    std::fprintf(fp, "  {%.5ff, %.5ff, %.5ff, %.5ff, %.5ff, %uu, %uu, %uu, %uu},\n", m.advance, m.plane_x0, m.plane_y0,
                 m.plane_x1, m.plane_y1, m.u0, m.v0, m.u1, m.v1);
  }
  std::fprintf(fp, "};\n\n");
  std::fprintf(fp, "inline constexpr uint8_t ATLAS_PIXELS[%d] = {\n", ATLAS_W * ATLAS_H);
  for (size_t i = 0; i < atlas.size(); ++i)
  {
    if (i % 24 == 0)
      std::fprintf(fp, "  ");
    std::fprintf(fp, "%u,", atlas[i]);
    if (i % 24 == 23 || i + 1 == atlas.size())
      std::fprintf(fp, "\n");
  }
  std::fprintf(fp, "};\n} // namespace iavis::font_data\n");
  std::fclose(fp);
  std::printf("Generated SDF font atlas: %dx%d (%zu bytes) -> %s\n", ATLAS_W, ATLAS_H, atlas.size(), out_path);
  return 0;
}
