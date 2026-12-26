// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Scenes: geometries, textures, materials and entities, and how they are drawn.

module;

#include <algorithm>
#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

module iavis;

import auxid;
import iaghi;
import iaghi.utils;
import iamath;

#include "../internal/state.hpp"

namespace iavis
{
  namespace
  {
    auto to_byte(f32 channel) -> u32
    {
      return static_cast<u32>(std::clamp(channel, 0.0f, 1.0f) * 255.0f);
    }

    auto pack(const Color &color) -> u32
    {
      return (to_byte(color.r) << 16) | (to_byte(color.g) << 8) | to_byte(color.b);
    }

    auto to_vec4(const iamath::vec3 &v) -> iamath::vec4
    {
      return {v.x, v.y, v.z, 0.0f};
    }
  } // namespace

  Scene::Scene(State state) : m_state(make_box<State>(std::move(state)))
  {
  }

  Scene::Scene(Scene &&) noexcept = default;
  auto Scene::operator=(Scene &&) noexcept -> Scene & = default;
  Scene::~Scene() = default;

  Scene::State::~State()
  {
    // Moved away.
    if (!context)
      return;
    iaghi::Device &device = use(context).device;
    device.wait_idle();
    for (const GeometryRecord &geometry : geometries)
    {
      device.destroy_buffer(geometry.vertex_buffer);
      device.destroy_buffer(geometry.index_buffer);
    }
    for (const TextureRecord &texture : textures)
    {
      device.destroy_descriptor_table(texture.table);
      device.destroy_image(texture.image);
    }
    device.destroy_descriptor_table(table);
    device.destroy_buffer(material_buffer);
  }

  namespace
  {
    auto add_shape(Scene &scene, const Shape &shape) -> Result<Geometry>
    {
      return scene.create_geometry(shape.vertices, shape.indices);
    }
  } // namespace

  auto Context::create_scene() -> Result<Scene>
  {
    Scene::State state(m_state);
    {
      ContextState &context = use(state.context);
      state.material_buffer = AU_TRY(context.device.create_buffer({
          .size = static_cast<u64>(context.limits.material_count) * sizeof(MaterialData),
          .usage = iaghi::BufferUsage::StaticStorage,
          .is_cpu_visible = true,
          .name = "materials",
      }));
      state.table = AU_TRY(context.device.create_descriptor_table(context.renderer.scene_layout));
      const iaghi::DescriptorUpdate updates[] = {
          {.binding = 1, .buffer = state.material_buffer},
      // On WebGPU, it has no sampler.
#if IAVIS_IS_WEBGPU
          // The shader reads its texels itself.
          {.binding = 2, .image = context.renderer.shadow_map},
#else
          {.binding = 2, .image = context.renderer.shadow_map, .sampler = context.renderer.shadow_sampler},
#endif
      };
      AU_TRY_DISCARD(context.device.update_descriptor_table(state.table, updates));
    }

    Scene scene(std::move(state));
    scene.m_state->quad = AU_TRY(add_shape(scene, make_quad()));
    scene.m_state->cube = AU_TRY(add_shape(scene, make_cube()));
    scene.m_state->sphere = AU_TRY(add_shape(scene, make_sphere(16, 16)));
    scene.m_state->cylinder = AU_TRY(add_shape(scene, make_cylinder(16)));

    const auto checkerboard = AU_TRY(iaghi::utils::create_checkerboard_image(use(scene.m_state->context).device));
    const Texture checkerboard_texture = AU_TRY(scene.m_state->add_texture(checkerboard));
    scene.m_state->checkerboard = checkerboard_texture;
    const u8 black[] = {0, 0, 0, 255};
    scene.m_state->black_texture =
        AU_TRY(scene.create_texture({.width = 1, .height = 1, .texels = black, .has_mip_maps = false}));
    scene.m_state->default_material = AU_TRY(scene.create_material({.texture = checkerboard_texture}));
    scene.m_state->black_material = AU_TRY(scene.create_material({.texture = scene.m_state->black_texture}));
    return scene;
  }

  // -----------------------------------------------------------------------------
  // Geometries
  // -----------------------------------------------------------------------------

  auto Scene::create_geometry(Span<const GeometryVertex> vertices, Span<const u32> indices) -> Result<Geometry>
  {
    if (indices.empty() || indices.size() % 3 != 0)
      return fail(Status::InvalidArgument, "a geometry needs three indices for each triangle, and got {}",
                  indices.size());
    for (const u32 index : indices)
    {
      if (index >= vertices.size())
        return fail(Status::InvalidArgument, "the index {} is too big, there are {} vertices", index, vertices.size());
    }

    iaghi::Device &device = use(m_state->context).device;
    GeometryRecord geometry{.index_count = static_cast<u32>(indices.size())};
    geometry.vertex_buffer = AU_TRY(device.create_buffer({
        .size = vertices.size_bytes(),
        .usage = iaghi::BufferUsage::Vertex,
        .data = iaghi::bytes_of(vertices),
        .name = "vertices",
    }));
    auto index_buffer = device.create_buffer({
        .size = indices.size_bytes(),
        .usage = iaghi::BufferUsage::Index,
        .data = iaghi::bytes_of(indices),
        .name = "indices",
    });
    if (index_buffer.is_err())
    {
      device.destroy_buffer(geometry.vertex_buffer);
      return fail(std::move(index_buffer.unwrap_err()));
    }
    geometry.index_buffer = index_buffer.unwrap();
    return add_record<GeometryKind>(m_state->geometries, geometry);
  }

  auto Scene::destroy_geometry(Geometry geometry) -> bool
  {
    if (geometry == m_state->quad || geometry == m_state->cube || geometry == m_state->sphere ||
        geometry == m_state->cylinder)
      return false;
    const auto record = take_out(m_state->geometries, geometry);
    if (!record.has_value())
      return false;
    iaghi::Device &device = use(m_state->context).device;
    device.destroy_buffer(record->vertex_buffer);
    device.destroy_buffer(record->index_buffer);
    m_state->is_order_old = true;
    return true;
  }

  auto Scene::quad_geometry() const -> Geometry
  {
    return m_state->quad;
  }

  auto Scene::cube_geometry() const -> Geometry
  {
    return m_state->cube;
  }

  auto Scene::sphere_geometry() const -> Geometry
  {
    return m_state->sphere;
  }

  auto Scene::cylinder_geometry() const -> Geometry
  {
    return m_state->cylinder;
  }

  // -----------------------------------------------------------------------------
  // Textures
  // -----------------------------------------------------------------------------

  namespace
  {
    // Makes the image visible for the shaders. On WebGPU each texture has a table, and on Vulkan all share one.
    auto show_texture(ContextState &context, iaghi::DescriptorTable scene_table, u32 index, TextureRecord &texture)
        -> Result<void>
    {
      const iaghi::Sampler sampler = context.renderer.texture_sampler;
#if IAVIS_IS_WEBGPU
      AU_UNUSED(scene_table);
      AU_UNUSED(index);
      texture.table = AU_TRY(context.device.create_descriptor_table(context.renderer.texture_layout));
      const iaghi::DescriptorUpdate updates[] = {
          {.binding = 0, .image = texture.image},
          {.binding = 1, .sampler = sampler},
      };
      return context.device.update_descriptor_table(texture.table, updates);
#else
      const iaghi::DescriptorUpdate updates[] = {
          {.binding = 0, .array_element = index, .image = texture.image, .sampler = sampler},
      };
      return context.device.update_descriptor_table(scene_table, updates);
#endif
    }
  } // namespace

  // Takes over the image, also if it fails.
  auto Scene::State::add_texture(iaghi::Image image) -> Result<Texture>
  {
    ContextState &shared = use(context);
    if (textures.size() >= shared.limits.texture_count)
    {
      shared.device.destroy_image(image);
      return fail(Status::LimitExceeded, "there are {} textures already", textures.size());
    }
    const Texture texture = add_record<TextureKind>(textures, TextureRecord{.image = image});
    TextureRecord record{.image = image};
    auto shown = show_texture(shared, table, index_of(texture), record);
    if (shown.is_err())
    {
      shared.device.destroy_descriptor_table(record.table);
      shared.device.destroy_image(image);
      textures.erase(to_key<TextureRecord>(texture));
      return fail(std::move(shown.unwrap_err()));
    }
    if (auto added = textures.get_mut(to_key<TextureRecord>(texture)))
      added->get() = record;
    return texture;
  }

  auto Scene::create_texture(const TextureOptions &options) -> Result<Texture>
  {
    const auto image =
        AU_TRY(iaghi::utils::create_image_from_rgba(use(m_state->context).device, options.width, options.height,
                                                    options.texels, {.has_mip_maps = options.has_mip_maps}));
    return m_state->add_texture(image);
  }

  auto Scene::load_texture(StringView path, bool has_mip_maps) -> Result<Texture>
  {
    const auto image =
        AU_TRY(iaghi::utils::load_image(use(m_state->context).device, path, {.has_mip_maps = has_mip_maps}));
    return m_state->add_texture(image);
  }

  auto Scene::destroy_texture(Texture texture) -> bool
  {
    if (texture == m_state->checkerboard || texture == m_state->black_texture)
      return false;
    const auto record = take_out(m_state->textures, texture);
    if (!record.has_value())
      return false;
#if !IAVIS_IS_WEBGPU
    auto stand_in = copy_record(m_state->textures, m_state->checkerboard);
    const auto table = m_state->table;
#endif
    ContextState &context = use(m_state->context);
    // The materials and the table below are for all pictures.
    context.device.wait_idle();
#if !IAVIS_IS_WEBGPU
    // The table must not keep an image that is gone.
    if (stand_in.has_value())
    {
      if (const auto shown = show_texture(context, table, index_of(texture), *stand_in); shown.is_err())
        auxid::get_thread_logger().warn("a texture is still in the table: {}", shown.unwrap_err().describe());
    }
#endif
    context.device.destroy_descriptor_table(record->table);
    context.device.destroy_image(record->image);

    Vec<MaterialRecord> old_materials;
    for (const MaterialRecord &material : m_state->materials)
    {
      if (material.texture == texture)
        old_materials.push_back(material);
    }
    for (const MaterialRecord &material : old_materials)
    {
      if (const auto written = m_state->write_material(material); written.is_err())
        auxid::get_thread_logger().warn("a material keeps its old texture: {}", written.unwrap_err().describe());
    }
    m_state->is_order_old = true;
    return true;
  }

  auto Scene::default_texture() const -> Texture
  {
    return m_state->checkerboard;
  }

  auto Scene::black_texture() const -> Texture
  {
    return m_state->black_texture;
  }

  // -----------------------------------------------------------------------------
  // Materials
  // -----------------------------------------------------------------------------

  auto Scene::State::write_material(const MaterialRecord &material) -> Result<void>
  {
    // The material may outlive its texture.
    const bool has_texture = copy_record(textures, material.texture).has_value();
    const MaterialData data{
        .diffuse_index = index_of(has_texture ? material.texture : checkerboard),
        .diffuse_color = pack(material.color),
    };
    iaghi::Device &device = use(context).device;
    const u32 index = index_of(material.id);
    if (index < written_material_count)
      device.wait_idle();
    written_material_count = std::max(written_material_count, index + 1);
    return device.write_buffer(material_buffer, iaghi::bytes_of(data), static_cast<u64>(index) * sizeof(MaterialData));
  }

  auto Scene::create_material(const MaterialOptions &options) -> Result<Material>
  {
    const Texture texture = options.texture.is_none() ? m_state->checkerboard : options.texture;
    if (!copy_record(m_state->textures, texture).has_value())
      return no_such("texture", texture);
    if (m_state->materials.size() >= look_at_state(m_state->context).limits.material_count)
      return fail(Status::LimitExceeded, "there are {} materials already", m_state->materials.size());

    MaterialRecord record{.texture = texture, .color = options.color};
    record.id = add_record<MaterialKind>(m_state->materials, record);
    if (auto added = m_state->materials.get_mut(to_key<MaterialRecord>(record.id)))
      added->get() = record;
    if (auto written = m_state->write_material(record); written.is_err())
    {
      m_state->materials.erase(to_key<MaterialRecord>(record.id));
      return fail(std::move(written.unwrap_err()));
    }
    return record.id;
  }

  auto Scene::destroy_material(Material material) -> bool
  {
    if (material == m_state->default_material || material == m_state->black_material)
      return false;
    if (!take_out(m_state->materials, material).has_value())
      return false;
    m_state->is_order_old = true;
    return true;
  }

  auto Scene::default_material() const -> Material
  {
    return m_state->default_material;
  }

  auto Scene::black_material() const -> Material
  {
    return m_state->black_material;
  }

  // -----------------------------------------------------------------------------
  // Entities
  // -----------------------------------------------------------------------------

  auto Scene::create_entity(Geometry geometry, Material material, const iamath::mat4 &transform) -> Result<Entity>
  {
    if (material.is_none())
      material = m_state->default_material;
    if (!copy_record(m_state->geometries, geometry).has_value())
      return no_such("geometry", geometry);
    if (!copy_record(m_state->materials, material).has_value())
      return no_such("material", material);

    EntityRecord record{.geometry = geometry, .material = material};
    record.id = add_record<EntityKind>(m_state->entities, record);
    if (auto added = m_state->entities.get_mut(to_key<EntityRecord>(record.id)))
      added->get() = record;
    m_state->is_order_old = true;
    AU_TRY_DISCARD(set_entity_transform(record.id, transform));
    return record.id;
  }

  auto Scene::destroy_entity(Entity entity) -> bool
  {
    if (!take_out(m_state->entities, entity).has_value())
      return false;
    m_state->is_order_old = true;
    return true;
  }

  auto Scene::set_entity_transform(Entity entity, const iamath::mat4 &transform) -> Result<void>
  {
    if (entity.is_none())
      return no_such("entity", entity);
    auto found = m_state->entities.get_mut(to_key<EntityRecord>(entity));
    if (!found.has_value())
      return no_such("entity", entity);
    EntityRecord &record = found->get();
    record.transform = transform;
    // An entity that is flattened to nothing has no normals. It is not seen either, so any will do.
    record.normal_matrix = iamath::normal_matrix(transform).value_or(iamath::mat3{});
    return {};
  }

  // -----------------------------------------------------------------------------
  // Drawing
  // -----------------------------------------------------------------------------

  auto Scene::State::update_order() -> void
  {
    if (!is_order_old)
      return;
    is_order_old = false;

    order.clear();
    for (const EntityRecord &entity : entities)
    {
      if (!copy_record(geometries, entity.geometry).has_value())
        continue;
      Material material = entity.material;
      auto record = copy_record(materials, material);
      if (!record.has_value())
      {
        material = default_material;
        record = copy_record(materials, material);
      }
      const bool has_texture = record.has_value() && copy_record(textures, record->texture).has_value();
      order.push_back({
          .entity = entity.id,
          .geometry = entity.geometry,
          .material_index = index_of(material),
          .texture = has_texture ? record->texture : checkerboard,
      });
    }
    std::ranges::sort(order, [](const DrawnEntity &a, const DrawnEntity &b) {
      if (a.geometry.value != b.geometry.value)
        return a.geometry.value < b.geometry.value;
      return a.texture.value < b.texture.value;
    });
    if (const u32 limit = look_at_state(context).limits.entity_count; order.size() > limit)
    {
      auxid::get_thread_logger().warn("only {} of {} entities are drawn", limit, order.size());
      order.resize(limit);
    }

    batches.clear();
    for (usize i = 0; i < order.size(); ++i)
    {
      const DrawnEntity &entity = order[i];
      const bool is_same = i > 0 && order[i - 1].geometry == entity.geometry &&
                           (!IAVIS_IS_WEBGPU || order[i - 1].texture == entity.texture);
      if (!is_same)
      {
        batches.push_back({
            .geometry = copy_record(geometries, entity.geometry).value_or(GeometryRecord{}),
            .texture_table = copy_record(textures, entity.texture).value_or(TextureRecord{}).table,
            .first = static_cast<u32>(i),
        });
      }
      ++batches.back().count;
    }
  }

  auto Scene::State::write_instances() -> Result<void>
  {
    if (order.empty())
      return {};
    instances.clear();
    for (const DrawnEntity &drawn : order)
    {
      const auto entity = entities.get(to_key<EntityRecord>(drawn.entity));
      if (!entity.has_value())
        return fail(Status::Internal, "an entity is missing");
      const EntityRecord &record = entity->get();
      instances.push_back({
          .model_matrix = record.transform,
          .normal_matrix_col0 = to_vec4(record.normal_matrix.x),
          .normal_matrix_col1 = to_vec4(record.normal_matrix.y),
          .normal_matrix_col2 = to_vec4(record.normal_matrix.z),
          .material_index = drawn.material_index,
      });
    }
    ContextState &shared = use(context);
    return shared.device.write_buffer(shared.renderer.instance_buffer, iaghi::bytes_of(instances));
  }

  auto Scene::State::draw_batches(iaghi::Frame &frame, bool has_textures) const -> void
  {
    for (const Batch &batch : batches)
    {
      if (IAVIS_IS_WEBGPU && has_textures)
        frame.bind_descriptor_table(2, batch.texture_table);
      frame.bind_vertex_buffer(0, batch.geometry.vertex_buffer);
      frame.bind_index_buffer(batch.geometry.index_buffer, iaghi::IndexType::U32);
      frame.draw_indexed(batch.geometry.index_count, batch.count, 0, 0, batch.first);
    }
  }

  auto Scene::State::draw_shadows(iaghi::Frame &frame) -> void
  {
    using enum iaghi::ResourceState;
    ContextState &shared = use(context);
    const Renderer renderer = shared.renderer;
    const bool is_new = shared.is_shadow_map_new;
    shared.is_shadow_map_new = false;

    if (shared.frame.has_shadows == 0)
    {
      // The shaders name the map even if they do not look at it.
      const iaghi::ImageBarrier barriers[] = {{.image = renderer.shadow_map, .after = GeneralRead},
                                              {.image = renderer.shadow_color, .after = ColorTarget}};
      if (is_new)
        frame.barrier(barriers);
      return;
    }

    const iaghi::ImageBarrier before[] = {
        {.image = renderer.shadow_map, .before = is_new ? Undefined : GeneralRead, .after = DepthTarget},
        {.image = renderer.shadow_color, .before = is_new ? Undefined : ColorTarget, .after = ColorTarget},
    };
    frame.barrier(before);

    const iaghi::ColorAttachment colors[] = {{.image = renderer.shadow_color, .is_cleared = false, .is_stored = false}};
    frame.begin_render_pass({
        .width = SHADOW_MAP_SIZE,
        .height = SHADOW_MAP_SIZE,
        .colors = colors,
        .depth = iaghi::DepthAttachment{.image = renderer.shadow_map, .is_stored = true},
    });
    frame.bind_pipeline(renderer.shadow_pipeline);
    frame.bind_descriptor_table(0, renderer.frame_table);
    draw_batches(frame, false);
    frame.end_render_pass();

    const iaghi::ImageBarrier after[] = {{.image = renderer.shadow_map, .before = DepthTarget, .after = GeneralRead}};
    frame.barrier(after);
  }

  auto Scene::State::draw_picture(iaghi::Frame &frame) const -> void
  {
    const ContextState &shared = look_at_state(context);
    const Color &color = shared.background;
    const iaghi::ColorAttachment colors[] = {{.clear_color = {color.r, color.g, color.b, 1.0f}}};
    frame.begin_render_pass({.colors = colors, .depth = iaghi::DepthAttachment{}});
    frame.bind_pipeline(shared.renderer.main_pipeline);
    frame.bind_descriptor_table(0, table);
    frame.bind_descriptor_table(1, shared.renderer.frame_table);
    draw_batches(frame, true);
    frame.end_render_pass();
  }

  auto Scene::draw() -> Result<bool>
  {
    m_state->update_order();
    auto begun = AU_TRY(use(m_state->context).device.begin_frame());
    if (!begun.has_value())
      return false;
    iaghi::Frame &frame = *begun;
    {
      ContextState &context = use(m_state->context);
      AU_TRY_DISCARD(context.device.write_buffer(context.renderer.frame_buffer, iaghi::bytes_of(context.frame)));
    }
    AU_TRY_DISCARD(m_state->write_instances());
    m_state->draw_shadows(frame);
    m_state->draw_picture(frame);
    AU_TRY_DISCARD(std::move(frame).end());
    return true;
  }
} // namespace iavis
