// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

// Contexts: the device, the size of the picture, the camera and the lights.

module;

#include <algorithm>
#include <memory>
#include <utility>

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

module iavis;

import auxid;
import iaghi;
import iamath;

#include "../internal/state.hpp"

namespace iavis
{
  namespace
  {
    // How many scenes can be there at the same time, which the driver wants to know.
    constexpr u32 MAX_SCENE_COUNT = 16;

    auto limits_of(const ContextOptions &options) -> Limits
    {
      return {
          .texture_count = options.max_texture_count + BUILT_IN_COUNT,
          .material_count = options.max_material_count + BUILT_IN_COUNT,
          .entity_count = std::max(options.max_entity_count, 1u),
      };
    }

    auto device_options_of(const ContextOptions AU_IN(a) & options) -> iaghi::DeviceOptions AU_IN(a)
    {
      return {
          .app_name = options.app_name,
          .has_validation = options.has_validation,
          .width = options.width,
          .height = options.height,
          .surface = options.surface,
          // The textures of each scene and the map of the shadows.
          .max_sampled_image_count = (limits_of(options).texture_count + 1) * MAX_SCENE_COUNT,
      };
    }

    auto create_state(iaghi::Device device, const Limits &limits) -> Result<std::shared_ptr<ContextState>>
    {
      const Renderer renderer = AU_TRY(create_renderer(device, limits));
      return std::make_shared<ContextState>(std::move(device), limits, renderer);
    }

    // Vulkan counts from the top, and iamath from the bottom.
    auto flipped(iamath::mat4 projection) -> iamath::mat4
    {
      projection.y.y *= -1;
      return projection;
    }

    // What the light sees. The shaders know the two numbers.
    constexpr f32 LIGHT_NEAR = 0.1f;
    constexpr f32 LIGHT_FAR = 100.0f;

    auto light_space_of(const Light &light) -> iamath::mat4
    {
      const iamath::mat4 projection = iamath::perspective(iamath::Angle::from_degrees(90.0f), 1.0f, LIGHT_NEAR,
                                                          LIGHT_FAR, iamath::DepthRange::ZeroToOne)
                                          .value_or(iamath::mat4{});
      // A light that shines straight up or down needs another direction for the top of its picture.
      const Option<iamath::mat4> upright =
          iamath::look_at(light.position, light.target, iamath::vec3(0.0f, 1.0f, 0.0f));
      const iamath::mat4 view =
          upright.has_value()
              ? *upright
              : iamath::look_at(light.position, light.target, iamath::vec3(0.0f, 0.0f, 1.0f)).value_or(iamath::mat4{});
      return flipped(projection) * view;
    }
  } // namespace

  Context::Context(std::shared_ptr<ContextState> state) : m_state(std::move(state))
  {
  }

  Context::Context(Context &&) noexcept = default;
  auto Context::operator=(Context &&) noexcept -> Context & = default;
  Context::~Context() = default;

  auto Context::create(const ContextOptions &options) -> Result<Context>
  {
    auto device = AU_TRY(iaghi::Device::create(device_options_of(options)));
    auto state = AU_TRY(create_state(std::move(device), limits_of(options)));
    use(state).frame.projection = flipped(iamath::mat4{});
    return Context(std::move(state));
  }

  auto Context::create_async(const ContextOptions &options, Function<auto(Result<Context>)->void> on_done) -> void
  {
    iaghi::Device::create_async(device_options_of(options), [limits = limits_of(options), on_done = std::move(on_done)](
                                                                Result<iaghi::Device> device) mutable {
      if (device.is_err())
      {
        on_done(fail(std::move(device.unwrap_err())));
        return;
      }
      auto state = create_state(std::move(device.unwrap()), limits);
      if (state.is_err())
      {
        on_done(fail(std::move(state.unwrap_err())));
        return;
      }
      on_done(Context(std::move(state.unwrap())));
    });
  }

  auto Context::resize(u32 width, u32 height) -> Result<void>
  {
    return use(m_state).device.resize(width, height);
  }

  auto Context::screen_size() const -> Size
  {
    return look_at_state(m_state).device.screen_size();
  }

  auto Context::read_screen_into(Span<u8> out) -> Result<void>
  {
    return use(m_state).device.read_screen_into(out);
  }

  auto Context::set_background_color(const Color &color) -> void
  {
    use(m_state).background = color;
  }

  auto Context::set_view(const iamath::mat4 &view) -> void
  {
    use(m_state).frame.view = view;
  }

  auto Context::set_projection(const iamath::mat4 &projection) -> void
  {
    use(m_state).frame.projection = flipped(projection);
  }

  auto Context::set_lights(Span<const Light> lights) -> Result<void>
  {
    if (lights.size() > MAX_LIGHT_COUNT)
      return fail(Status::LimitExceeded, "there can be {} lights, and not {}", MAX_LIGHT_COUNT, lights.size());

    FrameData &frame = use(m_state).frame;
    const Span places(frame.lights);
    for (usize i = 0; i < lights.size(); ++i)
    {
      places[i] = {
          .position = lights[i].position,
          .ambient = lights[i].ambient,
          .diffuse = lights[i].diffuse,
          .specular = lights[i].specular,
      };
    }
    frame.light_count = static_cast<u32>(lights.size());
    if (!lights.empty())
      frame.light_space_matrix = light_space_of(lights[0]);
    return {};
  }

  auto Context::set_has_shadows(bool has_shadows) -> void
  {
    use(m_state).frame.has_shadows = has_shadows ? 1 : 0;
  }

  auto Context::set_shadow_bias(f32 bias) -> void
  {
    use(m_state).frame.shadow_bias = bias;
  }
} // namespace iavis
