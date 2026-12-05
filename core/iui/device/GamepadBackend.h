// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#pragma once

#include <array>
#include <iui/device/Gamepad.h>

namespace wse
{
namespace iui
{
namespace detail
{

constexpr U8 GAMEPAD_BUTTON_COUNT = 15U;
constexpr U8 GAMEPAD_AXIS_COUNT = 6U;
constexpr U32 GAMEPAD_BUTTON_MASK = ( U32{1} << GAMEPAD_BUTTON_COUNT ) - 1U;
constexpr U8 GAMEPAD_AXIS_MASK = ( 1U << GAMEPAD_AXIS_COUNT ) - 1U;

struct sGamepadObservation final
{
    U32 native_id{};
    const sGamepadDeviceInfo* p_info{};
    bool capabilities_known{};
    U32 supported_buttons{};
    U8 supported_axes{};
    U32 down_buttons{};
    std::array<sint16_t, GAMEPAD_AXIS_COUNT> axes{};
    GamepadError error;
};

class GamepadBackend
{
public:
    virtual ~GamepadBackend() = default;

    // A successful batch has one row per mapped connection, with unique nonzero native IDs.
    // Its optional metadata views live until the next capture or backend destruction.
    // Per-device errors do not invalidate the batch. A failed batch has no topology.
    virtual GamepadStatus capture( std::vector<sGamepadObservation>* p_observations_out,
                                   const bool input_active_in ) = 0;
};

// On success the factory delivers a fully initialized backend. It owns all native resources.
GamepadStatus createGamepadBackend( std::unique_ptr<GamepadBackend>* p_backend_out,
                                   const eGamepadRuntimeMode mode_in );

std::chrono::steady_clock::time_point gamepadObservationTime() noexcept;

} // namespace detail
} // namespace iui
} // namespace wse
