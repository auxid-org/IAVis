// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.


// A canvas for 2D scenes with a million cards, connectors and markers. The GPU finds out what is visible.
//
//   auto canvas = AU_TRY(Canvas2D::create({.width = 1280, .height = 720}));
//   AU_TRY_DISCARD(canvas.draw({.cards = scene.cards, .markers = scene.markers, .beziers = scene.beziers},
//                              scene.dirty, {.camera = camera}));

module;

#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

export module iavis.canvas2d;

export import auxid;
export import iavis.spatial;
export import iavis.text;
export import iavis.scene2d;
export import iaghi;

export namespace iavis
{
  using namespace au;

  // What is on the canvas. It stays on the GPU, so only what changes is sent again.
  struct AU_LIFETIME(a) Canvas2DSceneData
  {
    Span<const Card2D> AU_IN(a) cards{};
    Span<const Marker2D> AU_IN(a) markers{};
    Span<const Bezier2D> AU_IN(a) beziers{};
    Span<const Primitive2D> AU_IN(a) primitives{};
    // Another number sends everything again.
    u64 generation{0};
  };

  // What is only for one picture.
  struct AU_LIFETIME(a) Canvas2DFrameParams
  {
    Camera2D camera{};
    LodLevel lod{LodLevel::Full};
    f32 time_in_seconds{0.0f};
    // As in CSS, from 0 to 1.
    f32 background[4]{0.039f, 0.043f, 0.055f, 1.0f};
    bool has_grid{true};

    u32 selected_card{INVALID_INDEX};
    u32 hovered_card{INVALID_INDEX};
    u32 dragged_card{INVALID_INDEX};
    u32 selected_bezier{INVALID_INDEX};
    u32 hovered_marker{INVALID_INDEX};
    u32 snap_marker{INVALID_INDEX};

    // Only for LodLevel::Clusters.
    Span<const Cluster2D> AU_IN(a) clusters{};
    // Only for LodLevel::Full.
    Span<const GlyphQuad> AU_IN(a) glyphs{};
    // On top of everything else.
    Span<const Primitive2D> AU_IN(a) overlay_primitives{};
    Option<OverlayWire2D> overlay_wire{};
  };

  struct AU_LIFETIME(a) Canvas2DOptions
  {
    StringView AU_IN(a) app_name{"IAVis"};
    // Checks each call to the GPU, which is slow. Needs the validation layer of Vulkan.
    bool has_validation{false};
    u32 width{1280};
    u32 height{720};
    // Without one, the pictures are not shown, but can be read.
    iaghi::SurfaceOptions surface{};
  };

  class Canvas2D
  {
public:
    // More of these are not drawn.
    static constexpr u32 MAX_VISIBLE_CARD_COUNT = 65536;
    static constexpr u32 MAX_VISIBLE_MARKER_COUNT = 262144;
    static constexpr u32 MAX_VISIBLE_BEZIER_COUNT = 262144;
    static constexpr u32 MAX_VISIBLE_PRIMITIVE_COUNT = 65536;
    static constexpr u32 MAX_CLUSTER_COUNT = 16384;
    static constexpr u32 MAX_GLYPH_COUNT = 262144;
    static constexpr u32 MAX_OVERLAY_PRIMITIVE_COUNT = 65536;
    // If more bytes than this have changed, everything is sent again.
    static constexpr u64 MAX_PATCH_SIZE = 16384;

    // Fails with Status::Unsupported on the web without -sASYNCIFY or -sJSPI: use create_async() there.
    [[nodiscard]] static auto create(const Canvas2DOptions &options = {}) -> Result<Canvas2D>;
    // Calls `on_done` now or later, once.
    static auto create_async(const Canvas2DOptions &options, Function<auto(Result<Canvas2D>)->void> on_done) -> void;

    Canvas2D(const Canvas2D &) = delete;
    auto operator=(const Canvas2D &) -> Canvas2D & = delete;
    Canvas2D(Canvas2D &&) noexcept;
    auto operator=(Canvas2D &&) noexcept -> Canvas2D &;
    // Waits for the GPU.
    ~Canvas2D();

    // Draws one picture. `dirty` says what has changed in the scene since the last one, and is empty afterwards. False
    // if the window cannot be drawn on just now. Then `dirty` stays for the next time.
    [[nodiscard]] auto draw(const Canvas2DSceneData &scene, DirtyPatches2D &dirty, const Canvas2DFrameParams &params)
        -> Result<bool>;

    // After the size of the window has changed.
    [[nodiscard]] auto resize(u32 width, u32 height) -> Result<void>;
    [[nodiscard]] auto screen_size() const -> iaghi::Size;
    [[nodiscard]] auto screen_format() const -> iaghi::Format;
    // Gives the last picture, in screen_format() and row by row. `out` needs width * height * 4 bytes. On the web, it
    // needs -sASYNCIFY or -sJSPI.
    [[nodiscard]] auto read_screen_into(Span<u8> out) -> Result<void>;

private:
    struct State;
    explicit Canvas2D(State state);

    Box<State> m_state;
    AU_INVARIANT(m_state != nullptr);
  };
} // namespace iavis
