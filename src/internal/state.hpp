// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.


// What contexts and scenes keep. Included after the imports of a module unit of iavis. In a module, functions in a class
// are not inline by themselves.

#pragma once

#if defined(__EMSCRIPTEN__) || defined(IAVIS_BACKEND_WEBGPU)
#define IAVIS_IS_WEBGPU 1
#else
#define IAVIS_IS_WEBGPU 0
#endif

namespace iavis
{
  // -----------------------------------------------------------------------------
  // What the shaders read, so the order and the gaps matter
  // -----------------------------------------------------------------------------

  struct MaterialData
  {
    u32 diffuse_index{0};
    u32 specular_index{0};
    u32 ambient_color{0};
    // 0xRRGGBB
    u32 diffuse_color{0};
    u32 specular_color{0};
    f32 shininess{0.0f};
  };

  struct LightData
  {
    iamath::vec3 position{};
    f32 pad0{0.0f};
    iamath::vec3 ambient{};
    f32 pad1{0.0f};
    iamath::vec3 diffuse{};
    f32 pad2{0.0f};
    iamath::vec3 specular{};
    f32 pad3{0.0f};
  };

  struct InstanceData
  {
    iamath::mat4 model_matrix{};
    iamath::vec4 normal_matrix_col0{};
    iamath::vec4 normal_matrix_col1{};
    iamath::vec4 normal_matrix_col2{};
    u32 material_index{0};
    u32 pad[3]{0, 0, 0};
  };

  struct FrameData
  {
    iamath::mat4 view{};
    iamath::mat4 projection{};
    iamath::mat4 light_space_matrix{};
    LightData lights[Context::MAX_LIGHT_COUNT]{};
    u32 light_count{0};
    u32 has_shadows{0};
    f32 shadow_bias{0.05f};
    u32 pad{0};
  };

  static_assert(sizeof(MaterialData) == 24 && sizeof(LightData) == 64 && sizeof(InstanceData) == 128);
  static_assert(sizeof(FrameData) == 3 * 64 + 4 * 64 + 16);
  static_assert(sizeof(GeometryVertex) == 32);

  // -----------------------------------------------------------------------------
  // Context
  // -----------------------------------------------------------------------------

  // Two textures and two materials of a scene are always there.
  inline constexpr u32 BUILT_IN_COUNT = 2;
  inline constexpr u32 SHADOW_MAP_SIZE = 2048;

  struct Limits
  {
    u32 texture_count{0};
    u32 material_count{0};
    u32 entity_count{0};
  };

  // What all scenes of a context share. The device frees it.
  struct Renderer
  {
    iaghi::Buffer frame_buffer{};
    iaghi::Buffer instance_buffer{};
    iaghi::BindingLayout scene_layout{};
    iaghi::BindingLayout frame_layout{};
    // Only for WebGPU, where each texture has a table of its own.
    iaghi::BindingLayout texture_layout{};
    iaghi::DescriptorTable frame_table{};
    iaghi::Sampler texture_sampler{};
    iaghi::Sampler shadow_sampler{};
    iaghi::Image shadow_map{};
    // The shadow pass draws nothing on it, but needs one.
    iaghi::Image shadow_color{};
    iaghi::Pipeline main_pipeline{};
    iaghi::Pipeline shadow_pipeline{};
  };

  [[nodiscard]] auto create_renderer(iaghi::Device &device, const Limits &limits) -> Result<Renderer>;

  struct ContextState
  {
    inline ContextState(iaghi::Device device, const Limits &limits, const Renderer &renderer)
        : device(std::move(device)), limits(limits), renderer(renderer)
    {
    }

    iaghi::Device device;
    Limits limits;
    Renderer renderer;
    FrameData frame{};
    Color background{Color::black()};
    // The images for the shadows have not been used yet.
    bool is_shadow_map_new{true};
  };

  // What a context shares with its scenes. A moved one has none, and stops the program here.
  [[nodiscard]] inline auto use(std::shared_ptr<ContextState> &AU_IN(state) state) -> ContextState &AU_IN(state)
  {
    if (!state)
      panic("this Context was moved away");
    // SAFETY: a context and its scenes are for one thread, and no function here keeps this while it calls another.
    AU_UNSAFE return *state;
  }

  [[nodiscard]] inline auto look_at_state(const std::shared_ptr<ContextState> &AU_IN(state) state)
      -> const ContextState &AU_IN(state)
  {
    if (!state)
      panic("this Context was moved away");
    return *state;
  }

  // -----------------------------------------------------------------------------
  // Scene
  // -----------------------------------------------------------------------------

  struct GeometryRecord
  {
    iaghi::Buffer vertex_buffer{};
    iaghi::Buffer index_buffer{};
    u32 index_count{0};
  };

  struct TextureRecord
  {
    iaghi::Image image{};
    // Only for WebGPU.
    iaghi::DescriptorTable table{};
  };

  struct MaterialRecord
  {
    Material id{};
    Texture texture{};
    Color color{};
  };

  struct EntityRecord
  {
    Entity id{};
    Geometry geometry{};
    Material material{};
    iamath::mat4 transform{};
    iamath::mat3 normal_matrix{};
  };

  // An entity that has a geometry, and where its material is.
  struct DrawnEntity
  {
    Entity entity{};
    Geometry geometry{};
    u32 material_index{0};
    Texture texture{};
  };

  // Entities that are next to each other in the list, and are drawn at once.
  struct Batch
  {
    GeometryRecord geometry{};
    iaghi::DescriptorTable texture_table{};
    u32 first{0};
    u32 count{0};
  };

  struct Scene::State
  {
    inline explicit State(std::shared_ptr<ContextState> context) : context(std::move(context))
    {
    }

    State(const State &) = delete;
    auto operator=(const State &) -> State & = delete;
    State(State &&) noexcept = default;
    auto operator=(State &&) -> State & = delete;
    ~State();

    // Takes over the image, also if it fails.
    [[nodiscard]] auto add_texture(iaghi::Image image) -> Result<Texture>;
    // Puts it into the buffer that the shaders read.
    [[nodiscard]] auto write_material(const MaterialRecord &material) -> Result<void>;
    auto update_order() -> void;
    // For the picture that has begun.
    [[nodiscard]] auto write_instances() -> Result<void>;
    auto draw_batches(iaghi::Frame &frame, bool has_textures) const -> void;
    auto draw_shadows(iaghi::Frame &frame) -> void;
    auto draw_picture(iaghi::Frame &frame) const -> void;

    std::shared_ptr<ContextState> context;

    iaghi::Buffer material_buffer{};
    iaghi::DescriptorTable table{};
    // Materials from here on were never in the buffer, so no picture can be reading them.
    u32 written_material_count{0};

    // The place of a texture and a material is their number in the shaders.
    SlotMap<GeometryRecord> geometries{};
    SlotMap<TextureRecord> textures{};
    SlotMap<MaterialRecord> materials{};
    SlotMap<EntityRecord> entities{};

    Geometry quad{};
    Geometry cube{};
    Geometry sphere{};
    Geometry cylinder{};
    Texture checkerboard{};
    Texture black_texture{};
    Material default_material{};
    Material black_material{};

    // Made again if something changed other than a transform.
    bool is_order_old{true};
    Vec<DrawnEntity> order{};
    Vec<Batch> batches{};
    // Kept for its memory.
    Vec<InstanceData> instances{};
  };

  struct Shape
  {
    Vec<GeometryVertex> vertices{};
    Vec<u32> indices{};
  };

  [[nodiscard]] auto make_quad() -> Shape;
  [[nodiscard]] auto make_cube() -> Shape;
  [[nodiscard]] auto make_sphere(u32 sector_count, u32 stack_count) -> Shape;
  [[nodiscard]] auto make_cylinder(u32 sector_count) -> Shape;

  // -----------------------------------------------------------------------------
  // Ids
  // -----------------------------------------------------------------------------

  template<typename Record, typename Kind> [[nodiscard]] auto to_key(Id<Kind> id) -> typename SlotMap<Record>::Key
  {
    const u64 packed = id.value - 1;
    return {static_cast<u32>(packed), static_cast<u32>(packed >> 32)};
  }

  template<typename Kind> [[nodiscard]] auto index_of(Id<Kind> id) -> u32
  {
    return static_cast<u32>(id.value - 1);
  }

  // Records are small, and a copy leaves the scene free to change.
  template<typename Kind, typename Record>
  [[nodiscard]] auto copy_record(const SlotMap<Record> &records, Id<Kind> id) -> Option<Record>
  {
    if (id.is_none())
      return nullopt;
    if (const auto found = records.get(to_key<Record>(id)))
      return Record(found->get());
    return nullopt;
  }

  template<typename Kind, typename Record>
  [[nodiscard]] auto take_out(SlotMap<Record> &records, Id<Kind> id) -> Option<Record>
  {
    auto record = copy_record(records, id);
    if (record.has_value())
      records.erase(to_key<Record>(id));
    return record;
  }

  template<typename Kind, typename Record>
  [[nodiscard]] auto add_record(SlotMap<Record> &records, Record record) -> Id<Kind>
  {
    const auto key = records.insert(std::move(record));
    return Id<Kind>{((static_cast<u64>(key.gen) << 32) | key.idx) + 1};
  }

  template<typename Kind> [[nodiscard]] auto no_such(StringView kind, Id<Kind> id) -> Unexpected<Error>
  {
    if (id.is_none())
      return fail(Status::InvalidArgument, "there is no {} here", kind);
    return fail(Status::NotFound, "this {} was destroyed, or belongs to another scene", kind);
  }
} // namespace iavis
