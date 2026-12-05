//! @file Gamepad.cpp
//! @brief \~japanese ゲームパッドの接続台帳と入力状態. \~english Gamepad topology and input state.
// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#include "GamepadBackend.h"
#include "GamepadNormalization.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <map>
#include <new>
#include <stdexcept>
#include <utility>

namespace wse
{
namespace iui
{
namespace
{

using Clock = std::chrono::steady_clock;
using detail::sGamepadObservation;

constexpr auto MAX_SAMPLE_AGE = std::chrono::duration_cast<std::chrono::milliseconds>(
    Clock::duration::max() );

bool validDeadZone( const float32_t dead_zone_in ) noexcept
{
    return std::isfinite( dead_zone_in ) && dead_zone_in >= 0.0f && dead_zone_in < 1.0f;
}

bool validOptions( const sGamepadOptions& options_in ) noexcept
{
    return validDeadZone( options_in.stick_dead_zone )
        && validDeadZone( options_in.trigger_dead_zone )
        && options_in.max_sample_age > std::chrono::milliseconds::zero()
        && options_in.max_sample_age <= MAX_SAMPLE_AGE
        && ( options_in.runtime_mode == eGamepadRuntimeMode::Standalone
             || options_in.runtime_mode == eGamepadRuntimeMode::Hosted );
}

U32 buttonBit( const eGamepadButton button_in ) noexcept
{
    const auto position = static_cast<U8>( button_in );
    return position < detail::GAMEPAD_BUTTON_COUNT ? U32{1} << position : 0U;
}

U8 axisBit( const eGamepadAxis axis_in ) noexcept
{
    const auto position = static_cast<U8>( axis_in );
    return position < detail::GAMEPAD_AXIS_COUNT ? static_cast<U8>( 1U << position ) : U8{0};
}

GamepadStatus fail( const eGamepadErrorCode code_in )
{
    return GamepadStatus::failure( GamepadError{ code_in } );
}

void normalizeAxes( sGamepadState* p_state_inout, const sGamepadObservation& observation_in,
                    const sGamepadOptions& options_in ) noexcept
{
    auto& state_inout = *p_state_inout;
    const auto rawAxis = [&]( const eGamepadAxis axis_in ) -> sint16_t
    {
        return state_inout.hasAxis( axis_in ) ? observation_in.axes[static_cast<U8>( axis_in )] : 0;
    };
    const auto left = detail::applyStickDeadZone(
        detail::normalizeStickAxis( rawAxis( eGamepadAxis::LeftX ) ),
        -detail::normalizeStickAxis( rawAxis( eGamepadAxis::LeftY ) ),
        options_in.stick_dead_zone );
    const auto right = detail::applyStickDeadZone(
        detail::normalizeStickAxis( rawAxis( eGamepadAxis::RightX ) ),
        -detail::normalizeStickAxis( rawAxis( eGamepadAxis::RightY ) ),
        options_in.stick_dead_zone );
    state_inout.left_x = left.x;
    state_inout.left_y = left.y;
    state_inout.right_x = right.x;
    state_inout.right_y = right.y;
    state_inout.left_trigger = detail::normalizeTrigger(
        rawAxis( eGamepadAxis::LeftTrigger ), options_in.trigger_dead_zone );
    state_inout.right_trigger = detail::normalizeTrigger(
        rawAxis( eGamepadAxis::RightTrigger ), options_in.trigger_dead_zone );
}

bool shouldEnrich( const sGamepadDeviceInfo& existing_in,
                   const sGamepadDeviceInfo& observation_in ) noexcept
{
    return ( existing_in.name.empty() && !observation_in.name.empty() )
        || ( !existing_in.vendor_id && observation_in.vendor_id )
        || ( !existing_in.product_id && observation_in.product_id )
        || ( !existing_in.product_version && observation_in.product_version );
}

void enrich( sGamepadDeviceInfo* p_existing_inout, const sGamepadDeviceInfo& observation_in )
{
    auto& existing_inout = *p_existing_inout;
    if ( existing_inout.name.empty() )
    {
        existing_inout.name = observation_in.name;
    }
    if ( !existing_inout.vendor_id )
    {
        existing_inout.vendor_id = observation_in.vendor_id;
    }
    if ( !existing_inout.product_id )
    {
        existing_inout.product_id = observation_in.product_id;
    }
    if ( !existing_inout.product_version )
    {
        existing_inout.product_version = observation_in.product_version;
    }
}

} // namespace

bool sGamepadState::hasButton( const eGamepadButton button_in ) const noexcept
{
    return capabilities_known && ( supported_buttons & buttonBit( button_in ) ) != 0U;
}

bool sGamepadState::hasAxis( const eGamepadAxis axis_in ) const noexcept
{
    return capabilities_known && ( supported_axes & axisBit( axis_in ) ) != 0U;
}

bool sGamepadState::isDown( const eGamepadButton button_in ) const noexcept
{
    return sample_state == eGamepadSampleState::Ready && hasButton( button_in )
        && ( down_buttons & buttonBit( button_in ) ) != 0U;
}

bool sGamepadState::isUp( const eGamepadButton button_in ) const noexcept
{
    return sample_state == eGamepadSampleState::Ready && hasButton( button_in )
        && ( down_buttons & buttonBit( button_in ) ) == 0U;
}

bool sGamepadState::wasPressed( const eGamepadButton button_in ) const noexcept
{
    return sample_state == eGamepadSampleState::Ready && hasButton( button_in )
        && ( pressed_buttons & buttonBit( button_in ) ) != 0U;
}

bool sGamepadState::wasReleased( const eGamepadButton button_in ) const noexcept
{
    return sample_state == eGamepadSampleState::Ready && hasButton( button_in )
        && ( released_buttons & buttonBit( button_in ) ) != 0U;
}

float32_t sGamepadState::axis_value( const eGamepadAxis axis_in ) const noexcept
{
    if ( sample_state != eGamepadSampleState::Ready || !hasAxis( axis_in ) )
    {
        return 0.0f;
    }
    switch ( axis_in )
    {
        case eGamepadAxis::LeftX:        return left_x;
        case eGamepadAxis::LeftY:        return left_y;
        case eGamepadAxis::RightX:       return right_x;
        case eGamepadAxis::RightY:       return right_y;
        case eGamepadAxis::LeftTrigger:  return left_trigger;
        case eGamepadAxis::RightTrigger: return right_trigger;
    }
    return 0.0f;
}

bool sGamepadFrame::isFresh( const Clock::time_point& now_in ) const noexcept
{
    if ( state != eGamepadFrameState::Ready || sequence == 0 || now_in < observed_at
         || max_sample_age <= std::chrono::milliseconds::zero() || max_sample_age > MAX_SAMPLE_AGE )
    {
        return false;
    }
    const auto age = std::chrono::duration_cast<Clock::duration>( max_sample_age );
    return observed_at > Clock::time_point::max() - age || now_in <= observed_at + age;
}

const sGamepadState* sGamepadFrame::findState( const sGamepadId id_in ) const noexcept
{
    const auto state_it = std::lower_bound( gamepads.begin(), gamepads.end(), id_in.value,
        []( const sGamepadState& state_in, const uint64_t value_in ) { return state_in.id.value < value_in; } );
    return state_it != gamepads.end() && state_it->id.value == id_in.value ? &*state_it : nullptr;
}

class Gamepad::Impl final
{
    struct sDevice final
    {
        sGamepadDeviceInfo info;
        bool capabilities_known{};
        U32 supported_buttons{};
        U8 supported_axes{};
    };

public:
    explicit Impl( const sGamepadOptions& options_in ) : options( options_in ) {}

    const sGamepadDeviceInfo* findDeviceInfo( const sGamepadId id_in ) const noexcept
    {
        if ( current.findState( id_in ) == nullptr )
        {
            return nullptr;
        }
        const auto device_it = std::find_if( devices.begin(), devices.end(),
            [id_in]( const auto& entry_in ) { return entry_in.second.info.id.value == id_in.value; } );
        return device_it != devices.end() ? &device_it->second.info : nullptr;
    }

    void publishUnavailable( const uint64_t sequence_in, const Clock::time_point& observed_at_in ) noexcept
    {
        current.gamepads.clear();
        current.connection_changes.clear();
        current.sequence = sequence_in;
        current.observed_at = observed_at_in;
        current.max_sample_age = options.max_sample_age;
        current.state = eGamepadFrameState::Unavailable;
    }

    GamepadStatus publish( uint64_t* p_last_id_inout, const uint64_t sequence_in,
                           const Clock::time_point& observed_at_in, const bool input_active_in )
    {
        auto& last_id_inout = *p_last_id_inout;
        observations.clear();
        auto status = backend->capture( &observations, input_active_in );
        if ( !status.succeeded() )
        {
            publishUnavailable( sequence_in, observed_at_in );
            return status;
        }

        std::sort( observations.begin(), observations.end(),
            []( const auto& a_in, const auto& b_in ) { return a_in.native_id < b_in.native_id; } );
        std::map<U32, sDevice> staged_devices;
        uint64_t next_id = last_id_inout;
        const bool continuous_frame = current.isFresh( observed_at_in );
        next.gamepads.clear();
        next.connection_changes.clear();
        next.gamepads.reserve( observations.size() );

        U32 previous_native_id = 0;
        for ( const auto& observation : observations )
        {
            if ( observation.native_id == previous_native_id )
            {
                publishUnavailable( sequence_in, observed_at_in );
                return fail( eGamepadErrorCode::InternalFailure );
            }
            previous_native_id = observation.native_id;
            const auto device_it = devices.find( observation.native_id );
            const sDevice* device = nullptr;
            if ( device_it == devices.end() )
            {
                if ( next_id == std::numeric_limits<uint64_t>::max() )
                {
                    publishUnavailable( sequence_in, observed_at_in );
                    return fail( eGamepadErrorCode::ResourceExhausted );
                }
                auto& added = staged_devices[observation.native_id];
                if ( observation.p_info )
                {
                    added.info = *observation.p_info;
                }
                added.info.id = { ++next_id };
                next.connection_changes.push_back( { added.info.id, eGamepadConnectionChange::Connected } );
                device = &added;
            }
            else
            {
                device = &device_it->second;
                if ( observation.p_info && shouldEnrich( device->info, *observation.p_info ) )
                {
                    auto staged = staged_devices.emplace( observation.native_id, *device );
                    enrich( &staged.first->second.info, *observation.p_info );
                }
            }
            next.gamepads.push_back( makeState( *device, observation, input_active_in, continuous_frame ) );
        }

        // Complete every potentially allocating operation before mutating the confirmed topology.
        for ( const auto& device : devices )
        {
            if ( !containsObservation( device.first ) )
            {
                next.connection_changes.push_back( { device.second.info.id, eGamepadConnectionChange::Disconnected } );
            }
        }
        std::sort( next.gamepads.begin(), next.gamepads.end(),
            []( const auto& a_in, const auto& b_in ) { return a_in.id.value < b_in.id.value; } );
        std::sort( next.connection_changes.begin(), next.connection_changes.end(),
            []( const auto& a_in, const auto& b_in )
            {
                return a_in.change != b_in.change ? a_in.change == eGamepadConnectionChange::Disconnected
                                                   : a_in.id.value < b_in.id.value;
            } );

        for ( auto device_it = devices.begin(); device_it != devices.end(); )
        {
            device_it = containsObservation( device_it->first ) ? std::next( device_it ) : devices.erase( device_it );
        }
        devices.merge( staged_devices );
        for ( auto& staged : staged_devices )
        {
            devices.find( staged.first )->second.info = std::move( staged.second.info );
        }
        for ( const auto& observation : observations )
        {
            if ( observation.capabilities_known )
            {
                auto& device = devices.find( observation.native_id )->second;
                device.capabilities_known = true;
                device.supported_buttons = observation.supported_buttons & detail::GAMEPAD_BUTTON_MASK;
                device.supported_axes = observation.supported_axes & detail::GAMEPAD_AXIS_MASK;
            }
        }

        last_id_inout = next_id;
        next.sequence = sequence_in;
        next.observed_at = observed_at_in;
        next.max_sample_age = options.max_sample_age;
        next.state = input_active_in ? eGamepadFrameState::Ready : eGamepadFrameState::Paused;
        std::swap( current, next );
        return GamepadStatus::success();
    }

    const sGamepadOptions options;
    std::unique_ptr<detail::GamepadBackend> backend;
    sGamepadFrame current{};

private:
    bool containsObservation( const U32 native_id_in ) const noexcept
    {
        const auto observation_it = std::lower_bound( observations.begin(), observations.end(), native_id_in,
            []( const auto& row_in, const U32 id_in ) { return row_in.native_id < id_in; } );
        return observation_it != observations.end() && observation_it->native_id == native_id_in;
    }

    sGamepadState makeState( const sDevice& device_in, const sGamepadObservation& observation_in,
                            const bool input_active_in, const bool continuous_frame_in ) const noexcept
    {
        sGamepadState state{};
        state.id = device_in.info.id;
        state.capabilities_known = observation_in.capabilities_known || device_in.capabilities_known;
        state.supported_buttons = observation_in.capabilities_known
            ? observation_in.supported_buttons & detail::GAMEPAD_BUTTON_MASK : device_in.supported_buttons;
        state.supported_axes = observation_in.capabilities_known
            ? observation_in.supported_axes & detail::GAMEPAD_AXIS_MASK : device_in.supported_axes;
        if ( !input_active_in )
        {
            state.sample_state = eGamepadSampleState::Paused;
            return state;
        }
        if ( !observation_in.error.ok() || !observation_in.capabilities_known )
        {
            state.error = observation_in.error.ok() ? GamepadError{ eGamepadErrorCode::ReadFailed }
                                                    : observation_in.error;
            return state;
        }

        state.sample_state = eGamepadSampleState::Ready;
        state.down_buttons = observation_in.down_buttons & state.supported_buttons;
        normalizeAxes( &state, observation_in, options );
        const auto* previous = continuous_frame_in ? current.findState( state.id ) : nullptr;
        if ( previous && previous->sample_state == eGamepadSampleState::Ready
             && previous->supported_buttons == state.supported_buttons
             && previous->supported_axes == state.supported_axes )
        {
            state.pressed_buttons = state.down_buttons & ~previous->down_buttons;
            state.released_buttons = previous->down_buttons & ~state.down_buttons;
        }
        return state;
    }

    std::map<U32, sDevice> devices;
    sGamepadFrame next{};
    std::vector<sGamepadObservation> observations;
};

Gamepad::Gamepad() noexcept : m_last_id( 0 ), m_last_sequence( 0 )
{
}

Gamepad::~Gamepad() noexcept = default;

GamepadStatus Gamepad::initialize( const sGamepadOptions& options_in )
{
    if ( isInitialized() )
    {
        return fail( eGamepadErrorCode::AlreadyInitialized );
    }
    if ( !validOptions( options_in ) )
    {
        return fail( eGamepadErrorCode::InvalidOptions );
    }
    try
    {
        auto pending = std::make_unique<Impl>( options_in );
        auto status = detail::createGamepadBackend( &pending->backend, options_in.runtime_mode );
        if ( !status.succeeded() )
        {
            return status;
        }
        if ( !pending->backend )
        {
            return fail( eGamepadErrorCode::InternalFailure );
        }
        m_impl = std::move( pending );
        return GamepadStatus::success();
    }
    catch ( const std::bad_alloc& )
    {
        return fail( eGamepadErrorCode::ResourceExhausted );
    }
    catch ( ... )
    {
        return fail( eGamepadErrorCode::InternalFailure );
    }
}

GamepadStatus Gamepad::update( const bool input_active_in )
{
    if ( !m_impl )
    {
        return fail( eGamepadErrorCode::NotInitialized );
    }
    const auto observed_at = detail::gamepadObservationTime();
    constexpr auto TERMINAL_SEQUENCE = std::numeric_limits<uint64_t>::max();
    if ( m_last_sequence < TERMINAL_SEQUENCE )
    {
        ++m_last_sequence;
    }
    if ( m_last_sequence == TERMINAL_SEQUENCE )
    {
        // Use the terminal number only for invalidation, so consumers see a new sequence.
        m_impl->publishUnavailable( m_last_sequence, observed_at );
        return fail( eGamepadErrorCode::ResourceExhausted );
    }
    try
    {
        return m_impl->publish( &m_last_id, m_last_sequence, observed_at, input_active_in );
    }
    catch ( const std::bad_alloc& )
    {
        m_impl->publishUnavailable( m_last_sequence, observed_at );
        return fail( eGamepadErrorCode::ResourceExhausted );
    }
    catch ( const std::length_error& )
    {
        m_impl->publishUnavailable( m_last_sequence, observed_at );
        return fail( eGamepadErrorCode::ResourceExhausted );
    }
    catch ( ... )
    {
        m_impl->publishUnavailable( m_last_sequence, observed_at );
        return fail( eGamepadErrorCode::InternalFailure );
    }
}

bool Gamepad::isInitialized() const noexcept
{
    return static_cast<bool>( m_impl );
}

const sGamepadFrame& Gamepad::frame() const noexcept
{
    static const sGamepadFrame EMPTY_FRAME{};
    return m_impl ? m_impl->current : EMPTY_FRAME;
}

const sGamepadDeviceInfo* Gamepad::findDeviceInfo( const sGamepadId id_in ) const noexcept
{
    return m_impl ? m_impl->findDeviceInfo( id_in ) : nullptr;
}

void Gamepad::shutdown() noexcept
{
    m_impl.reset();
}

} // namespace iui
} // namespace wse
