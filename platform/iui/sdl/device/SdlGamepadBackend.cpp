//*****************************************************************************************************************
//!
//! @file    SdlGamepadBackend.cpp
//! @brief   \~japanese SDL3によるゲームパッド入力の内部アダプタ.
//! @brief   \~english  Internal gamepad input adapter backed by SDL3.
//! @author  WapitiStew.
//! @par     Character Code: UTF-8N
//! @par     Return Code: LF
//!
//! @date
//!   Dec-06, 2026   Create New.
//!
//! @copyright
//!   Copyright (C) 2025-2026 WapitiStew. All rights reserved.
//!   SPDX-License-Identifier: Apache-2.0
//!   Licensed under the Apache License, Version 2.0; see the LICENSE
//!   file at the repository root.
//!
//*****************************************************************************************************************

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4464)
#endif
#include "../../../../core/iui/device/GamepadBackend.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <memory>
#include <utility>

namespace wse
{
namespace iui
{
namespace detail
{
namespace
{

// Each array is indexed by the corresponding public WSE enumerator.
constexpr std::array< SDL_GamepadButton, GAMEPAD_BUTTON_COUNT > gamepad_buttons {
      SDL_GAMEPAD_BUTTON_SOUTH
    , SDL_GAMEPAD_BUTTON_EAST
    , SDL_GAMEPAD_BUTTON_WEST
    , SDL_GAMEPAD_BUTTON_NORTH
    , SDL_GAMEPAD_BUTTON_DPAD_UP
    , SDL_GAMEPAD_BUTTON_DPAD_DOWN
    , SDL_GAMEPAD_BUTTON_DPAD_LEFT
    , SDL_GAMEPAD_BUTTON_DPAD_RIGHT
    , SDL_GAMEPAD_BUTTON_LEFT_SHOULDER
    , SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER
    , SDL_GAMEPAD_BUTTON_LEFT_STICK
    , SDL_GAMEPAD_BUTTON_RIGHT_STICK
    , SDL_GAMEPAD_BUTTON_START
    , SDL_GAMEPAD_BUTTON_BACK
    , SDL_GAMEPAD_BUTTON_GUIDE
};

constexpr std::array< SDL_GamepadAxis, GAMEPAD_AXIS_COUNT > gamepad_axes {
      SDL_GAMEPAD_AXIS_LEFTX
    , SDL_GAMEPAD_AXIS_LEFTY
    , SDL_GAMEPAD_AXIS_RIGHTX
    , SDL_GAMEPAD_AXIS_RIGHTY
    , SDL_GAMEPAD_AXIS_LEFT_TRIGGER
    , SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
};

struct SdlGamepadCloser final
{
    void operator()( SDL_Gamepad* p_gamepad_in ) const noexcept
    {
        SDL_CloseGamepad( p_gamepad_in );
    }
};

struct SdlJoystickListDeleter final
{
    void operator()( SDL_JoystickID* p_ids_in ) const noexcept
    {
        SDL_free( p_ids_in );
    }
};

struct sCachedGamepad final
{
    std::unique_ptr< SDL_Gamepad, SdlGamepadCloser > handle;
    sGamepadDeviceInfo info {};
};

class SdlJoystickLock final
{
public:
    SdlJoystickLock() noexcept { SDL_LockJoysticks(); }
    ~SdlJoystickLock() { SDL_UnlockJoysticks(); }

    SdlJoystickLock( const SdlJoystickLock& other_in ) = delete;
    SdlJoystickLock& operator=( const SdlJoystickLock& other_in ) = delete;
};

// Release the joystick lock before draining. Hosted leaves the host's queue untouched.
class SdlEventPump final
{
public:
    explicit SdlEventPump( const bool standalone_in ) noexcept
        : m_standalone( standalone_in )
    {
        if ( m_standalone )
        {
            SDL_PumpEvents();
            if ( !SDL_GetHintBoolean( SDL_HINT_AUTO_UPDATE_JOYSTICKS, true ) )
            {
                SDL_UpdateGamepads();
            }
        }
    }

    ~SdlEventPump()
    {
        if ( m_standalone )
        {
            SDL_FlushEvents( SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE );
            SDL_FlushEvents( SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED );
        }
    }

    SdlEventPump( const SdlEventPump& other_in ) = delete;
    SdlEventPump& operator=( const SdlEventPump& other_in ) = delete;

private:
    bool m_standalone;
};

bool isUtf8( const char* p_text_in ) noexcept
{
    const char* p_current = p_text_in;
    while ( *p_current != '\0' )
    {
        const char* const p_before = p_current;
        // An invalid byte consumes one byte, while an encoded U+FFFD consumes three.
        if ( SDL_StepUTF8( &p_current, nullptr ) == SDL_INVALID_UNICODE_CODEPOINT
             && p_current == p_before + 1 )
        {
            return false;
        }
    }
    return true;
}

void completeDeviceInfo( sGamepadDeviceInfo* p_info_inout, const SDL_JoystickID id_in )
{
    auto& info_inout = *p_info_inout;
    if ( info_inout.name.empty() )
    {
        const char* const p_name = SDL_GetGamepadNameForID( id_in );
        if ( p_name != nullptr && isUtf8( p_name ) )
        {
            info_inout.name = p_name;
        }
    }
    if ( !info_inout.vendor_id )
    {
        const U16 vendor = SDL_GetGamepadVendorForID( id_in );
        if ( vendor != 0U )
        {
            info_inout.vendor_id = vendor;
        }
    }
    if ( !info_inout.product_id )
    {
        const U16 product = SDL_GetGamepadProductForID( id_in );
        if ( product != 0U )
        {
            info_inout.product_id = product;
        }
    }
    if ( !info_inout.product_version )
    {
        const U16 version = SDL_GetGamepadProductVersionForID( id_in );
        if ( version != 0U )
        {
            info_inout.product_version = version;
        }
    }
}

void sampleGamepad( sGamepadObservation* p_observation_inout, sCachedGamepad* p_device_inout )
{
    auto& observation_inout = *p_observation_inout;
    auto& device_inout = *p_device_inout;
    if ( device_inout.handle == nullptr )
    {
        device_inout.handle.reset( SDL_OpenGamepad( observation_inout.native_id ) );
        if ( device_inout.handle == nullptr )
        {
            observation_inout.error = GamepadError( eGamepadErrorCode::OpenFailed );
            return;
        }
    }

    SDL_Gamepad* const p_gamepad = device_inout.handle.get();
    if ( !SDL_GamepadConnected( p_gamepad ) )
    {
        observation_inout.error = GamepadError( eGamepadErrorCode::ReadFailed );
        device_inout.handle.reset();
        return;
    }

    SDL_ClearError();
    for ( std::size_t index = 0; index < gamepad_buttons.size(); ++index )
    {
        const SDL_GamepadButton button = gamepad_buttons[index];
        if ( SDL_GamepadHasButton( p_gamepad, button ) )
        {
            const U32 mask = U32{1} << index;
            observation_inout.supported_buttons |= mask;
            if ( SDL_GetGamepadButton( p_gamepad, button ) )
            {
                observation_inout.down_buttons |= mask;
            }
        }
    }
    for ( std::size_t index = 0; index < gamepad_axes.size(); ++index )
    {
        const SDL_GamepadAxis axis = gamepad_axes[index];
        if ( SDL_GamepadHasAxis( p_gamepad, axis ) )
        {
            observation_inout.supported_axes |= static_cast< U8 >( U32{1} << index );
            observation_inout.axes[index] = SDL_GetGamepadAxis( p_gamepad, axis );
        }
    }
    if ( SDL_GetError()[0] != '\0' )
    {
        // The boolean and integer getters also use neutral values on failure.
        observation_inout.error = GamepadError( eGamepadErrorCode::ReadFailed );
        observation_inout.supported_buttons = 0U;
        observation_inout.supported_axes = 0U;
        observation_inout.down_buttons = 0U;
        observation_inout.axes.fill( 0 );
        device_inout.handle.reset();
        return;
    }
    observation_inout.capabilities_known = true;
}

class SdlGamepadBackend final : public GamepadBackend
{
public:
    explicit SdlGamepadBackend( const eGamepadRuntimeMode mode_in ) noexcept
        : m_standalone( mode_in == eGamepadRuntimeMode::Standalone )
    {
    }

    ~SdlGamepadBackend() override
    {
        m_devices.clear();
        if ( m_has_gamepad_lease )
        {
            SDL_QuitSubSystem( SDL_INIT_GAMEPAD );
        }
        if ( m_owns_runtime )
        {
            SDL_Quit();
        }
    }

    GamepadStatus initialize()
    {
        const SDL_InitFlags initialized = SDL_WasInit( 0U );
        const bool conflict = m_standalone ? initialized != 0U : ( initialized & SDL_INIT_EVENTS ) == 0U;
        if ( conflict )
        {
            return GamepadStatus::failure( GamepadError( eGamepadErrorCode::RuntimeConflict ) );
        }
        if ( m_standalone )
        {
            m_owns_runtime = true;
            SDL_SetMainReady();
        }
        if ( !SDL_InitSubSystem( SDL_INIT_GAMEPAD ) )
        {
            return GamepadStatus::failure( GamepadError( eGamepadErrorCode::BackendInitFailed ) );
        }
        m_has_gamepad_lease = true;
        return GamepadStatus::success();
    }

    GamepadStatus capture(
          std::vector< sGamepadObservation >* p_observations_out
        , const bool input_active_in ) override
    {
        auto& observations_out = *p_observations_out;
        observations_out.clear();

        constexpr SDL_InitFlags needed = SDL_INIT_GAMEPAD | SDL_INIT_EVENTS;
        if ( SDL_WasInit( needed ) != needed )
        {
            return GamepadStatus::failure( GamepadError( eGamepadErrorCode::EnumerationFailed ) );
        }

        const SdlEventPump pump( m_standalone );
        const SdlJoystickLock lock;
        int count = 0; // SDL_GetGamepads uses int for its count output.
        const std::unique_ptr< SDL_JoystickID, SdlJoystickListDeleter > ids( SDL_GetGamepads( &count ) );
        if ( ids == nullptr || count < 0 )
        {
            return GamepadStatus::failure( GamepadError( eGamepadErrorCode::EnumerationFailed ) );
        }

        SDL_JoystickID* const p_begin = ids.get();
        SDL_JoystickID* const p_end = p_begin + count;
        std::sort( p_begin, p_end );
        if ( count != 0 && ( *p_begin == 0U || std::adjacent_find( p_begin, p_end ) != p_end ) )
        {
            return GamepadStatus::failure( GamepadError( eGamepadErrorCode::EnumerationFailed ) );
        }

        observations_out.reserve( static_cast< std::size_t >( count ) );
        for ( const SDL_JoystickID* p_id = p_begin; p_id != p_end; ++p_id )
        {
            auto& device = m_devices.try_emplace( *p_id ).first->second;
            completeDeviceInfo( &device.info, *p_id );
            auto& observation = observations_out.emplace_back();
            observation.native_id = *p_id;
            observation.p_info = &device.info;
            if ( input_active_in )
            {
                sampleGamepad( &observation, &device );
            }
        }
        for ( auto device = m_devices.begin(); device != m_devices.end(); )
        {
            if ( std::binary_search( p_begin, p_end, device->first ) )
            {
                ++device;
            }
            else
            {
                device = m_devices.erase( device );
            }
        }
        return GamepadStatus::success();
    }

private:
    const bool m_standalone;
    bool m_owns_runtime = false;
    bool m_has_gamepad_lease = false;
    // Map nodes keep observation metadata addresses stable through device insertions.
    std::map< SDL_JoystickID, sCachedGamepad > m_devices;
};

} // namespace

GamepadStatus createGamepadBackend(
      std::unique_ptr< GamepadBackend >* p_backend_out
    , const eGamepadRuntimeMode mode_in )
{
    auto& backend_out = *p_backend_out;
    auto candidate = std::make_unique< SdlGamepadBackend >( mode_in );
    const GamepadStatus result = candidate->initialize();
    if ( result.succeeded() )
    {
        backend_out = std::move( candidate );
    }
    return result;
}

std::chrono::steady_clock::time_point gamepadObservationTime() noexcept
{
    return std::chrono::steady_clock::now();
}

} // namespace detail
} // namespace iui
} // namespace wse
