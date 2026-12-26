// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

module;

#include <functional>
#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

export module iavis;

import auxid;
import iaghi;
import iamath;

namespace iavis
{
  struct ContextState;
} // namespace iavis

export namespace iavis
{
  using namespace au;

  // -----------------------------------------------------------------------------
  // Ids
  // -----------------------------------------------------------------------------

  // What a scene makes is known by an id, which is a number and can be copied. The scene ends everything that is left
  // when it goes, and destroy_...() ends one thing earlier. An id from before that is an error wherever it is used, and
  // never means something newer. An id with the value 0 is none.
  template<typename Kind> struct Id
  {
    u64 value{0};

    [[nodiscard]] constexpr auto is_none() const -> bool
    {
      return value == 0;
    }

    [[nodiscard]] constexpr auto operator==(const Id &other) const -> bool = default;
  };

  using Geometry = Id<struct GeometryKind>;
  using Texture = Id<struct TextureKind>;
  using Material = Id<struct MaterialKind>;
  using Entity = Id<struct EntityKind>;

  // -----------------------------------------------------------------------------
  // Options and values
  // -----------------------------------------------------------------------------

  // How to draw on a window. See iaghi::SurfaceOptions.
  using SurfaceOptions = iaghi::SurfaceOptions;
  using Size = iaghi::Size;

  struct AU_LIFETIME(a) ContextOptions
  {
    StringView AU_IN(a) app_name{"IAVis"};
    // Turns on the checks of the driver, which are slow. What they find is logged.
    bool has_validation{false};
    // Of the window, or of the picture if there is none.
    u32 width{1280};
    u32 height{720};
    // Without one it draws off-screen, and read_screen_into() gives the picture.
    SurfaceOptions surface{};
    // For each scene. Two textures and two materials are always there.
    u32 max_texture_count{1000};
    u32 max_material_count{1000};
    // What one picture can show. The rest is left out.
    u32 max_entity_count{100000};
  };

  // Red, green and blue from 0 to 1, in linear light.
  struct Color
  {
    f32 r{1.0f};
    f32 g{1.0f};
    f32 b{1.0f};

    [[nodiscard]] static constexpr auto white() -> Color
    {
      return {1.0f, 1.0f, 1.0f};
    }

    [[nodiscard]] static constexpr auto black() -> Color
    {
      return {0.0f, 0.0f, 0.0f};
    }

    [[nodiscard]] static constexpr auto red() -> Color
    {
      return {1.0f, 0.0f, 0.0f};
    }

    [[nodiscard]] static constexpr auto green() -> Color
    {
      return {0.0f, 1.0f, 0.0f};
    }

    [[nodiscard]] static constexpr auto blue() -> Color
    {
      return {0.0f, 0.0f, 1.0f};
    }

    [[nodiscard]] static constexpr auto yellow() -> Color
    {
      return {1.0f, 1.0f, 0.0f};
    }

    [[nodiscard]] static constexpr auto cyan() -> Color
    {
      return {0.0f, 1.0f, 1.0f};
    }

    [[nodiscard]] static constexpr auto magenta() -> Color
    {
      return {1.0f, 0.0f, 1.0f};
    }

    [[nodiscard]] static constexpr auto gray() -> Color
    {
      return {0.5f, 0.5f, 0.5f};
    }

    [[nodiscard]] static constexpr auto light_gray() -> Color
    {
      return {0.75f, 0.75f, 0.75f};
    }

    [[nodiscard]] static constexpr auto dark_gray() -> Color
    {
      return {0.25f, 0.25f, 0.25f};
    }
  };

  struct Light
  {
    iamath::vec3 position{};
    // Where it shines, which only matters for the shadows.
    iamath::vec3 target{};
    // Added everywhere, also where the light does not come.
    iamath::vec3 ambient{};
    iamath::vec3 diffuse{1.0f, 1.0f, 1.0f};
    iamath::vec3 specular{1.0f, 1.0f, 1.0f};
  };

  struct GeometryVertex
  {
    iamath::vec3 position{};
    f32 u{0.0f};
    iamath::vec3 normal{};
    f32 v{0.0f};
  };

  struct AU_LIFETIME(a) TextureOptions
  {
    u32 width{0};
    u32 height{0};
    // Red, green, blue and alpha of each texel in sRGB, one byte each, row by row.
    Span<const u8> AU_IN(a) texels{};
    // Smaller copies, for a better picture of what is far away.
    bool has_mip_maps{true};
  };

  struct MaterialOptions
  {
    // None is default_texture().
    Texture texture{};
    // The texture is multiplied with it.
    Color color{};
  };

  // -----------------------------------------------------------------------------
  // Scene
  // -----------------------------------------------------------------------------

  // Entities, and what they are made of. It keeps what it needs of its context, so the order in which the two go does
  // not matter. For the thread of its context.
  class Scene
  {
public:
    Scene(const Scene &) = delete;
    auto operator=(const Scene &) -> Scene & = delete;
    Scene(Scene &&) noexcept;
    auto operator=(Scene &&) noexcept -> Scene &;
    // Waits for the GPU.
    ~Scene();

    // Draws and shows a picture, with the camera and the lights of the context. The result is false if the window
    // cannot be drawn on just now, for example because its size has changed.
    [[nodiscard]] auto draw() -> Result<bool>;

    // `indices` has three numbers for each triangle, which goes counterclockwise if you look at its front.
    [[nodiscard]] auto create_geometry(Span<const GeometryVertex> vertices, Span<const u32> indices)
        -> Result<Geometry>;
    // Entities with it are not drawn any more. The result is false if it was gone already.
    auto destroy_geometry(Geometry geometry) -> bool;

    // They belong to the scene.
    [[nodiscard]] auto quad_geometry() const -> Geometry;
    [[nodiscard]] auto cube_geometry() const -> Geometry;
    [[nodiscard]] auto sphere_geometry() const -> Geometry;
    [[nodiscard]] auto cylinder_geometry() const -> Geometry;

    [[nodiscard]] auto create_texture(const TextureOptions &options) -> Result<Texture>;
    // Reads PNG, JPEG and the other formats of stb_image. On the web, the file must
    // be in the file system of Emscripten.
    [[nodiscard]] auto load_texture(StringView path, bool has_mip_maps = true) -> Result<Texture>;
    // Waits for the GPU. Materials with it get default_texture().
    auto destroy_texture(Texture texture) -> bool;

    // A checkerboard.
    [[nodiscard]] auto default_texture() const -> Texture;
    [[nodiscard]] auto black_texture() const -> Texture;

    [[nodiscard]] auto create_material(const MaterialOptions &options = {}) -> Result<Material>;
    // Entities with it get default_material().
    auto destroy_material(Material material) -> bool;

    [[nodiscard]] auto default_material() const -> Material;
    [[nodiscard]] auto black_material() const -> Material;

    // `material` can be none, for default_material().
    [[nodiscard]] auto create_entity(Geometry geometry, Material material = {},
                                     const iamath::mat4 &transform = iamath::mat4{}) -> Result<Entity>;
    auto destroy_entity(Entity entity) -> bool;
    // From the space of the geometry to the world.
    [[nodiscard]] auto set_entity_transform(Entity entity, const iamath::mat4 &transform) -> Result<void>;

private:
    friend class Context;
    struct State;

    explicit Scene(State state);

    Box<State> m_state;
    AU_INVARIANT(m_state != nullptr);
  };

  // -----------------------------------------------------------------------------
  // Context
  // -----------------------------------------------------------------------------

  // A GPU, the window or picture that it draws on, the camera and the lights. For one thread at a time.
  class Context
  {
public:
    // Fails with Status::Unsupported on the web without -sASYNCIFY or -sJSPI: use create_async() there.
    [[nodiscard]] static auto create(const ContextOptions &options = {}) -> Result<Context>;
    // Calls `on_done` now or later, once.
    static auto create_async(const ContextOptions &options, Function<auto(Result<Context>)->void> on_done) -> void;

    Context(const Context &) = delete;
    auto operator=(const Context &) -> Context & = delete;
    Context(Context &&) noexcept;
    auto operator=(Context &&) noexcept -> Context &;
    ~Context();

    [[nodiscard]] auto create_scene() -> Result<Scene>;

    // After the size of the window has changed.
    [[nodiscard]] auto resize(u32 width, u32 height) -> Result<void>;
    [[nodiscard]] auto screen_size() const -> Size;
    // Gives the last picture, row by row, with 4 bytes for each point. Off-screen, these are red, green, blue and alpha
    // in sRGB. `out` needs width * height * 4 bytes. On the web, it needs -sASYNCIFY or -sJSPI.
    [[nodiscard]] auto read_screen_into(Span<u8> out) -> Result<void>;

    auto set_background_color(const Color &color) -> void;
    // From the world to the camera, for example of iamath::look_at().
    auto set_view(const iamath::mat4 &view) -> void;
    // For example of iamath::perspective() with DepthRange::ZeroToOne.
    auto set_projection(const iamath::mat4 &projection) -> void;

    static constexpr u32 MAX_LIGHT_COUNT = 4;

    // Replaces all lights. Without any, everything has just its color.
    [[nodiscard]] auto set_lights(Span<const Light> lights) -> Result<void>;
    // Whether the first light casts shadows. It does so up to 100 units away, and in the 90 degrees around where it
    // shines.
    auto set_has_shadows(bool has_shadows) -> void;
    // How much closer to the light something must be to cast one, in the units of the world. Starts at 0.05. With less,
    // things can cast shadows on themselves.
    auto set_shadow_bias(f32 bias) -> void;

private:
    explicit Context(std::shared_ptr<ContextState> state);

    std::shared_ptr<ContextState> m_state;
  };
} // namespace iavis
