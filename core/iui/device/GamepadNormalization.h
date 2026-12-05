// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#pragma once

#include "GamepadBackend.h"

#include <algorithm>
#include <cmath>

namespace wse
{
namespace iui
{
namespace detail
{

inline float32_t normalizeStickAxis( const sint16_t value_in ) noexcept
{
    return static_cast<float32_t>( value_in ) / ( value_in < 0 ? 32768.0f : 32767.0f );
}

struct sGamepadStick final
{
    float32_t x;
    float32_t y;
};

inline sGamepadStick applyStickDeadZone( const float32_t x_in, const float32_t y_in,
                                        const float32_t dead_zone_in ) noexcept
{
    const float32_t radius = std::hypot( x_in, y_in );
    if ( radius <= dead_zone_in )
    {
        return { 0.0f, 0.0f };
    }

    const float32_t distance = ( std::min( radius, 1.0f ) - dead_zone_in ) / ( 1.0f - dead_zone_in );
    return { ( x_in / radius ) * distance, ( y_in / radius ) * distance };
}

inline float32_t normalizeTrigger( const sint16_t value_in, const float32_t dead_zone_in ) noexcept
{
    const float32_t value = static_cast<float32_t>( std::max( value_in, sint16_t{0} ) ) / 32767.0f;
    return value <= dead_zone_in ? 0.0f : ( value - dead_zone_in ) / ( 1.0f - dead_zone_in );
}

} // namespace detail
} // namespace iui
} // namespace wse
