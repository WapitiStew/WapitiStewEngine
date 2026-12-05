// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#include "core/iui/device/GamepadBackend.h"
#include "core/iui/device/GamepadNormalization.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>

namespace wse
{
namespace iui
{
namespace
{

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using detail::sGamepadObservation;

const sGamepadDeviceInfo DEVICE_INFO{ {}, "Virtual pad", U16{1}, U16{2}, std::nullopt };
const sGamepadDeviceInfo ENRICHED_INFO{ {}, "Virtual pad", U16{1}, U16{2}, U16{3} };
constexpr U32 SOUTH = 1U << static_cast<U8>( eGamepadButton::South );

struct sFakeScript final
{
    Clock::time_point stamp{};
    std::vector<sGamepadObservation> rows;
    eGamepadErrorCode initialization_error{ eGamepadErrorCode::None };
    eGamepadErrorCode capture_error{ eGamepadErrorCode::None };
    bool allocation_failure{};
    int live_backends{};
} script;

class FakeBackend final : public detail::GamepadBackend
{
public:
    FakeBackend() { ++script.live_backends; }
    ~FakeBackend() override { --script.live_backends; }

    GamepadStatus capture( std::vector<sGamepadObservation>* p_rows_out, const bool input_active_in ) override
    {
        auto& rows_out = *p_rows_out;
        if ( script.allocation_failure )
        {
            throw std::bad_alloc{};
        }
        if ( script.capture_error != eGamepadErrorCode::None )
        {
            return GamepadStatus::failure( GamepadError{ script.capture_error } );
        }
        rows_out = script.rows;
        if ( !input_active_in )
        {
            for ( auto& row : rows_out )
            {
                row.capabilities_known = false;
            }
        }
        return GamepadStatus::success();
    }
};

[[noreturn]] void failCheck( const char* const p_expression_in, const int line_in )
{
    std::fprintf( stderr, "Gamepad contract check failed at line %d: %s\n", line_in, p_expression_in );
    std::exit( 1 );
}

#define CHECK(condition) do { if ( !( condition ) ) failCheck( #condition, __LINE__ ); } while ( false )

sGamepadObservation row( const U32 native_id_in, const U32 down_buttons_in = 0 )
{
    sGamepadObservation result;
    result.native_id = native_id_in;
    result.p_info = &DEVICE_INFO;
    result.capabilities_known = true;
    result.supported_buttons = SOUTH;
    result.supported_axes = detail::GAMEPAD_AXIS_MASK;
    result.down_buttons = down_buttons_in;
    return result;
}

const sGamepadState& state( const Gamepad& gamepad_in, const sGamepadId id_in )
{
    const auto* found = gamepad_in.frame().findState( id_in );
    CHECK( found );
    return *found;
}

void checkNormalization()
{
    CHECK( detail::normalizeStickAxis( std::numeric_limits<sint16_t>::min() ) == -1.0f );
    CHECK( detail::normalizeStickAxis( std::numeric_limits<sint16_t>::max() ) == 1.0f );
    CHECK( detail::applyStickDeadZone( 0.15f, 0.0f, 0.15f ).x == 0.0f );
    CHECK( detail::applyStickDeadZone( 1.0f, 0.0f, 0.15f ).x == 1.0f );
    const auto diagonal = detail::applyStickDeadZone( -1.0f, 1.0f, 0.15f );
    CHECK( diagonal.x == -diagonal.y );
    CHECK( std::abs( std::hypot( diagonal.x, diagonal.y ) - 1.0f ) < 0.0001f );
    CHECK( detail::normalizeTrigger( -1, 0.05f ) == 0.0f );
    CHECK( detail::normalizeTrigger( 0, 0.05f ) == 0.0f );
    CHECK( detail::normalizeTrigger( 32767, 0.05f ) == 1.0f );
}

void checkInitialization()
{
    Gamepad gamepad;
    CHECK( !gamepad.isInitialized() );
    CHECK( gamepad.frame().state == eGamepadFrameState::NotUpdated );
    CHECK( gamepad.frame().sequence == 0 );
    CHECK( gamepad.update().error().code() == eGamepadErrorCode::NotInitialized );

    sGamepadOptions options;
    options.stick_dead_zone = std::numeric_limits<float32_t>::quiet_NaN();
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    options.stick_dead_zone = 1.0f;
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    options = {};
    options.trigger_dead_zone = std::numeric_limits<float32_t>::infinity();
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    options = {};
    options.max_sample_age = 0ms;
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    options.max_sample_age = std::chrono::milliseconds::max();
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    options = {};
    options.runtime_mode = static_cast<eGamepadRuntimeMode>( 255 );
    CHECK( gamepad.initialize( options ).error().code() == eGamepadErrorCode::InvalidOptions );
    CHECK( script.live_backends == 0 );

    script.initialization_error = eGamepadErrorCode::BackendInitFailed;
    CHECK( gamepad.initialize().error().code() == eGamepadErrorCode::BackendInitFailed );
    CHECK( script.live_backends == 0 );
    script.initialization_error = eGamepadErrorCode::None;
    CHECK( gamepad.initialize().succeeded() );
    CHECK( gamepad.initialize().error().code() == eGamepadErrorCode::AlreadyInitialized );
    CHECK( gamepad.update().succeeded() );
    CHECK( gamepad.frame().isFresh( script.stamp ) );
    CHECK( gamepad.frame().gamepads.empty() );
    gamepad.shutdown();
    gamepad.shutdown();
    CHECK( script.live_backends == 0 );
}

void checkFrames()
{
    Gamepad gamepad;
    CHECK( gamepad.initialize().succeeded() );
    const auto south = eGamepadButton::South;
    auto first = row( 10, SOUTH );
    first.supported_axes = ( 1U << static_cast<U8>( eGamepadAxis::LeftY ) )
                         | ( 1U << static_cast<U8>( eGamepadAxis::LeftTrigger ) );
    first.axes = { 32767, -32768, 0, 0, 32767, 0 };
    script.rows = { row( 20 ), first };
    CHECK( gamepad.update().succeeded() );
    const auto saved = gamepad.frame();
    CHECK( saved.gamepads.size() == 2 && saved.connection_changes.size() == 2 );
    const auto first_id = saved.gamepads.front().id;
    const auto second_id = saved.gamepads.back().id;
    CHECK( first_id.value < second_id.value );
    CHECK( state( gamepad, first_id ).isDown( south ) );
    CHECK( !state( gamepad, first_id ).wasPressed( south ) );
    CHECK( state( gamepad, second_id ).isUp( south ) );
    CHECK( state( gamepad, first_id ).axis_value( eGamepadAxis::LeftY ) == 1.0f );
    CHECK( state( gamepad, first_id ).axis_value( eGamepadAxis::LeftTrigger ) == 1.0f );
    CHECK( !state( gamepad, first_id ).hasAxis( eGamepadAxis::LeftX ) );
    CHECK( state( gamepad, first_id ).axis_value( eGamepadAxis::LeftX ) == 0.0f );
    CHECK( !state( gamepad, first_id ).isUp( static_cast<eGamepadButton>( 255 ) ) );
    CHECK( !state( gamepad, first_id ).hasAxis( static_cast<eGamepadAxis>( 255 ) ) );
    CHECK( gamepad.findDeviceInfo( first_id )->name == "Virtual pad" );
    CHECK( !gamepad.findDeviceInfo( first_id )->product_version );
    CHECK( saved.isFresh( script.stamp + 250ms ) );
    CHECK( !saved.isFresh( script.stamp + 251ms ) );
    CHECK( !saved.isFresh( script.stamp - 1ms ) );
    auto boundary = saved;
    boundary.observed_at = Clock::time_point::max() - 1ms;
    CHECK( boundary.isFresh( Clock::time_point::max() ) );
    boundary.observed_at = Clock::time_point::min();
    CHECK( !boundary.isFresh( Clock::time_point::max() ) );

    first.down_buttons = 0;
    first.p_info = &ENRICHED_INFO;
    script.rows = { first, row( 20, SOUTH ) };
    script.stamp += 16ms;
    CHECK( gamepad.update().succeeded() );
    CHECK( gamepad.frame().connection_changes.empty() );
    CHECK( gamepad.findDeviceInfo( first_id )->product_version == U16{3} );
    CHECK( state( gamepad, first_id ).wasReleased( south ) );
    CHECK( state( gamepad, second_id ).wasPressed( south ) );
    CHECK( saved.findState( first_id )->isDown( south ) );

    script.stamp += 16ms;
    CHECK( gamepad.update().succeeded() );
    CHECK( !state( gamepad, second_id ).wasPressed( south ) );
    CHECK( gamepad.update( false ).succeeded() );
    CHECK( gamepad.frame().state == eGamepadFrameState::Paused );
    CHECK( !gamepad.frame().isFresh( script.stamp ) );
    CHECK( state( gamepad, second_id ).hasButton( south ) );
    CHECK( !state( gamepad, second_id ).isDown( south ) && !state( gamepad, second_id ).isUp( south ) );
    CHECK( state( gamepad, first_id ).left_y == 0.0f );
    CHECK( gamepad.update().succeeded() );
    CHECK( state( gamepad, second_id ).isDown( south ) && !state( gamepad, second_id ).wasPressed( south ) );

    script.stamp += 251ms;
    script.rows = { first, row( 20 ) };
    CHECK( gamepad.update().succeeded() );
    CHECK( state( gamepad, second_id ).isUp( south ) && !state( gamepad, second_id ).wasReleased( south ) );

    script.rows = { row( 30, SOUTH ), row( 20 ) };
    CHECK( gamepad.update().succeeded() );
    CHECK( gamepad.frame().connection_changes.size() == 2 );
    const auto removed = gamepad.frame().connection_changes.front();
    const auto added = gamepad.frame().connection_changes.back();
    CHECK( removed.id.value == first_id.value && removed.change == eGamepadConnectionChange::Disconnected );
    CHECK( added.id.value > second_id.value && added.change == eGamepadConnectionChange::Connected );
    CHECK( !gamepad.findDeviceInfo( first_id ) && !gamepad.frame().findState( first_id ) );
    CHECK( state( gamepad, added.id ).isDown( south ) && !state( gamepad, added.id ).wasPressed( south ) );

    const auto sequence = gamepad.frame().sequence;
    gamepad.shutdown();
    CHECK( gamepad.frame().sequence == 0 );
    CHECK( gamepad.initialize().succeeded() && gamepad.update().succeeded() );
    CHECK( gamepad.frame().sequence > sequence );
    CHECK( gamepad.frame().gamepads.front().id.value > added.id.value );
    CHECK( !gamepad.findDeviceInfo( second_id ) );
}

void checkFailures()
{
    Gamepad gamepad;
    CHECK( gamepad.initialize().succeeded() );
    script.rows = { row( 10 ), row( 20, SOUTH ) };
    CHECK( gamepad.update().succeeded() );
    const auto first_id = gamepad.frame().gamepads.front().id;
    const auto second_id = gamepad.frame().gamepads.back().id;
    auto unreadable = row( 20, SOUTH );
    unreadable.error = GamepadError{ eGamepadErrorCode::ReadFailed };
    unreadable.capabilities_known = false;
    script.rows = { unreadable, row( 10, SOUTH ) };
    CHECK( gamepad.update().succeeded() && state( gamepad, first_id ).wasPressed( eGamepadButton::South ) );
    CHECK( state( gamepad, second_id ).sample_state == eGamepadSampleState::Unavailable );
    CHECK( state( gamepad, second_id ).error.code() == eGamepadErrorCode::ReadFailed );
    CHECK( state( gamepad, second_id ).down_buttons == 0 && state( gamepad, second_id ).released_buttons == 0 );

    script.capture_error = eGamepadErrorCode::EnumerationFailed;
    CHECK( gamepad.update().error().code() == eGamepadErrorCode::EnumerationFailed );
    CHECK( gamepad.frame().state == eGamepadFrameState::Unavailable );
    CHECK( gamepad.frame().gamepads.empty() && gamepad.frame().connection_changes.empty() );
    CHECK( !gamepad.findDeviceInfo( first_id ) );
    script.capture_error = eGamepadErrorCode::None;
    script.allocation_failure = true;
    CHECK( gamepad.update().error().category() == eGamepadErrorCategory::ResourceExhausted );
    CHECK( gamepad.frame().state == eGamepadFrameState::Unavailable );
    script.allocation_failure = false;

    script.rows = { row( 10 ), row( 20 ), row( 30 ), row( 30 ) };
    CHECK( gamepad.update().error().code() == eGamepadErrorCode::InternalFailure );
    script.rows.pop_back();
    CHECK( gamepad.update().succeeded() );
    CHECK( gamepad.frame().connection_changes.size() == 1 );
    CHECK( gamepad.frame().connection_changes.front().id.value == second_id.value + 1 );
    CHECK( state( gamepad, first_id ).released_buttons == 0 && state( gamepad, second_id ).released_buttons == 0 );
}

} // namespace

namespace detail
{

GamepadStatus createGamepadBackend( std::unique_ptr<GamepadBackend>* p_backend_out,
                                   [[maybe_unused]] const eGamepadRuntimeMode mode_in )
{
    auto& backend_out = *p_backend_out;
    auto instance = std::make_unique<FakeBackend>();
    if ( script.initialization_error != eGamepadErrorCode::None )
    {
        return GamepadStatus::failure( GamepadError{ script.initialization_error } );
    }
    backend_out = std::move( instance );
    return GamepadStatus::success();
}

Clock::time_point gamepadObservationTime() noexcept
{
    return script.stamp;
}

} // namespace detail
} // namespace iui
} // namespace wse

int main()
{
    wse::iui::checkNormalization();
    wse::iui::checkInitialization();
    wse::iui::checkFrames();
    wse::iui::checkFailures();
    return 0;
}
