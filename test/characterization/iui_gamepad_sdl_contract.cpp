// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#include <iui/device/Gamepad.h>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

#ifdef __linux__
#include <filesystem>
#include <system_error>
#endif

namespace
{

using namespace wse::iui;

constexpr char virtual_name[] = u8"WSE virtual \uFFFD gamepad";
constexpr Uint16 virtual_vendor = 0x1209U;
constexpr Uint16 virtual_product = 0x0031U;

void check( const bool condition_in, const char* p_check_in )
{
    if ( !condition_in )
    {
        throw std::runtime_error( p_check_in );
    }
}

bool virtualOnlyEnvironment()
{
#ifdef __linux__
    namespace fs = std::filesystem;
    std::error_code error;
    // Physical device access is opt-in. Inspect names only, before initializing SDL.
    for ( const auto& entry : fs::directory_iterator( "/dev", error ) )
    {
        const auto name = entry.path().filename().string();
        if ( name == "input" || name.rfind( "hidraw", 0 ) == 0 )
        {
            return false;
        }
    }
    return !error;
#else
    return true;
#endif
}

void configureVirtualRuntime( const bool auto_update_in )
{
    const char* const disabled_hints[] = {
          SDL_HINT_JOYSTICK_DIRECTINPUT
        , SDL_HINT_XINPUT_ENABLED
        , SDL_HINT_JOYSTICK_WGI
        , SDL_HINT_JOYSTICK_GAMEINPUT
        , SDL_HINT_JOYSTICK_GAMEINPUT_RAW
        , SDL_HINT_JOYSTICK_RAWINPUT
        , SDL_HINT_JOYSTICK_HIDAPI
        , SDL_HINT_JOYSTICK_HIDAPI_STEAM
    };
    for ( const char* p_hint : disabled_hints )
    {
        check( SDL_SetHintWithPriority( p_hint, "0", SDL_HINT_OVERRIDE ), "isolate native SDL backends" );
    }
    check( SDL_SetHintWithPriority( SDL_HINT_JOYSTICK_DEVICE, "", SDL_HINT_OVERRIDE ),
           "ignore custom device paths" );
    check( SDL_SetHintWithPriority( SDL_HINT_AUTO_UPDATE_JOYSTICKS,
            auto_update_in ? "1" : "0", SDL_HINT_OVERRIDE ), "set SDL joystick update mode" );
}

class VirtualGamepad final
{
public:
    explicit VirtualGamepad( const char* p_name_in = virtual_name, const Uint16 product_in = virtual_product )
    {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE( &desc );
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.vendor_id = virtual_vendor;
        desc.product_id = product_in;
        desc.axis_mask = ( Uint32{1} << SDL_GAMEPAD_AXIS_COUNT ) - 1U;
        desc.button_mask = ( Uint32{1} << SDL_GAMEPAD_BUTTON_COUNT ) - 1U;
        desc.name = p_name_in;
        m_id = SDL_AttachVirtualJoystick( &desc );
        check( m_id != 0U && SDL_IsJoystickVirtual( m_id ), "attach virtual controller" );
    }

    ~VirtualGamepad()
    {
        m_input.reset();
        if ( m_id != 0U )
        {
            SDL_DetachVirtualJoystick( m_id );
        }
    }

    VirtualGamepad( const VirtualGamepad& other_in ) = delete;
    VirtualGamepad& operator=( const VirtualGamepad& other_in ) = delete;

    void detach()
    {
        m_input.reset();
        check( SDL_DetachVirtualJoystick( m_id ), "detach virtual controller" );
        m_id = 0U;
    }

    SDL_JoystickID id() const noexcept { return m_id; }

    void button( const SDL_GamepadButton button_in, const bool down_in )
    {
        check( SDL_SetJoystickVirtualButton( input(), button_in, down_in ), "set virtual button" );
    }

    void axis( const SDL_GamepadAxis axis_in, const Sint16 value_in )
    {
        check( SDL_SetJoystickVirtualAxis( input(), axis_in, value_in ), "set virtual axis" );
    }

private:
    SDL_Joystick* input()
    {
        if ( m_input == nullptr )
        {
            m_input.reset( SDL_OpenJoystick( m_id ) );
            check( m_input != nullptr, "open virtual joystick for test injection" );
        }
        return m_input.get();
    }

    SDL_JoystickID m_id = 0U;
    std::unique_ptr< SDL_Joystick, decltype( &SDL_CloseJoystick ) > m_input{ nullptr, SDL_CloseJoystick };
};

void checkConflict( const GamepadStatus& status_in )
{
    check( !status_in.succeeded() && status_in.error().code() == eGamepadErrorCode::RuntimeConflict,
           "report conflicting SDL runtime ownership" );
}

const sGamepadState& view( const Gamepad& gamepad_in, const sGamepadId id_in )
{
    const auto* const p_state = gamepad_in.frame().findState( id_in );
    check( p_state != nullptr, "look up a listed connection" );
    return *p_state;
}

void testStandalone()
{
    configureVirtualRuntime( false );
    Gamepad gamepad;
    sGamepadOptions options;
    options.runtime_mode = eGamepadRuntimeMode::Hosted;
    checkConflict( gamepad.initialize( options ) );
    options.runtime_mode = eGamepadRuntimeMode::Standalone;
    options.max_sample_age = std::chrono::minutes( 1 );
    check( gamepad.initialize( options ).succeeded(), "initialize Standalone" );
    check( SDL_WasInit( SDL_INIT_VIDEO ) == 0U, "leave video uninitialized" );
    check( gamepad.update().succeeded() && gamepad.frame().gamepads.empty(), "publish an empty initial frame" );

    Gamepad another_standalone;
    checkConflict( another_standalone.initialize() );
    VirtualGamepad first;
    check( gamepad.update().succeeded() && gamepad.frame().connection_changes.size() == 1U,
           "enumerate first virtual controller" );
    const sGamepadId first_id = gamepad.frame().connection_changes.front().id;
    const auto* const p_info = gamepad.findDeviceInfo( first_id );
    check( p_info != nullptr && p_info->name == virtual_name && p_info->vendor_id == virtual_vendor
           && p_info->product_id == virtual_product, "copy virtual device metadata" );

    VirtualGamepad second;
    check( gamepad.update( false ).succeeded() && gamepad.frame().state == eGamepadFrameState::Paused
           && gamepad.frame().gamepads.size() == 2U && gamepad.frame().connection_changes.size() == 1U,
           "enumerate while paused" );
    const sGamepadId second_id = gamepad.frame().connection_changes.front().id;
    check( first_id.value != second_id.value && SDL_GetGamepadFromID( second.id() ) == nullptr,
           "pause opens no new device and assigns independent IDs to the same model" );

    first.button( SDL_GAMEPAD_BUTTON_SOUTH, true );
    first.button( SDL_GAMEPAD_BUTTON_DPAD_LEFT, true );
    first.axis( SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN );
    first.axis( SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MIN );
    check( gamepad.update().succeeded(), "sample after pause with SDL automatic updates disabled" );
    const auto& resumed = view( gamepad, first_id );
    check( resumed.isDown( eGamepadButton::South ) && !resumed.wasPressed( eGamepadButton::South )
           && resumed.isDown( eGamepadButton::DpadLeft )
           && resumed.axis_value( eGamepadAxis::LeftY ) == 1.0f
           && resumed.axis_value( eGamepadAxis::LeftTrigger ) == 0.0f
           && !view( gamepad, second_id ).isDown( eGamepadButton::South ),
           "publish resumed baseline, normalized Y and independent controller input" );

    first.button( SDL_GAMEPAD_BUTTON_SOUTH, false );
    first.axis( SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MAX );
    check( gamepad.update().succeeded(), "sample a release and full trigger" );
    check( view( gamepad, first_id ).wasReleased( eGamepadButton::South )
           && view( gamepad, first_id ).axis_value( eGamepadAxis::LeftTrigger ) == 1.0f,
           "publish release edge and full trigger" );
    for ( unsigned step = 0; step < 256U; ++step )
    {
        const bool down = ( step % 2U ) == 0U;
        first.button( SDL_GAMEPAD_BUTTON_SOUTH, down );
        check( gamepad.update().succeeded(), "sample repeated standalone input" );
        check( view( gamepad, first_id ).isDown( eGamepadButton::South ) == down
               && !SDL_HasEvents( SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE )
               && !SDL_HasEvents( SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED ),
               "drain both owned input queue ranges on every update" );
    }

    first.button( SDL_GAMEPAD_BUTTON_SOUTH, true );
    check( gamepad.update().succeeded() && view( gamepad, first_id ).wasPressed( eGamepadButton::South ),
           "publish press edge before disconnect" );
    first.detach();
    VirtualGamepad reattached;
    check( gamepad.update().succeeded() && gamepad.frame().gamepads.size() == 2U
           && gamepad.frame().connection_changes.size() == 2U, "observe simultaneous removal and arrival" );
    const auto& changes = gamepad.frame().connection_changes;
    check( changes[0].change == eGamepadConnectionChange::Disconnected && changes[0].id.value == first_id.value
           && changes[1].change == eGamepadConnectionChange::Connected && changes[1].id.value > second_id.value
           && gamepad.frame().findState( first_id ) == nullptr && gamepad.findDeviceInfo( first_id ) == nullptr,
           "invalidate old ID and report disconnect before reconnect" );
    VirtualGamepad malformed_name( "WSE virtual gamepad \xFF", virtual_product + 1U );
    check( gamepad.update().succeeded() && gamepad.frame().connection_changes.size() == 1U,
           "enumerate a controller with malformed description bytes" );
    const auto* const p_malformed = gamepad.findDeviceInfo( gamepad.frame().connection_changes.front().id );
    check( p_malformed != nullptr && p_malformed->name.find( '\xFF' ) == std::string::npos,
           "do not expose malformed UTF-8 from a controller name" );

    malformed_name.detach();
    reattached.detach();
    second.detach();
    gamepad.shutdown();
    check( SDL_WasInit( 0U ) == 0U, "release standalone SDL runtime" );
    configureVirtualRuntime( true );
    check( gamepad.initialize().succeeded() && gamepad.update().succeeded()
           && gamepad.frame().gamepads.empty(), "initialize cleanly after shutdown" );
}

class HostLease final
{
public:
    explicit HostLease( const SDL_InitFlags flags_in )
        : m_flags( flags_in )
    {
        SDL_SetMainReady();
        check( SDL_InitSubSystem( m_flags ), "initialize host SDL" );
    }

    ~HostLease()
    {
        SDL_QuitSubSystem( m_flags );
        SDL_Quit();
    }

    HostLease( const HostLease& other_in ) = delete;
    HostLease& operator=( const HostLease& other_in ) = delete;

private:
    SDL_InitFlags m_flags;
};

void testHosted( const bool host_owns_gamepad_in )
{
    configureVirtualRuntime( true );
    const HostLease host( host_owns_gamepad_in ? SDL_INIT_GAMEPAD : SDL_INIT_EVENTS );
    Gamepad gamepad;
    checkConflict( gamepad.initialize() );
    const Uint32 marker_type = SDL_RegisterEvents( 1 );
    check( marker_type != 0U, "allocate host event type" );
    SDL_Event marker{};
    marker.type = marker_type;
    marker.user.code = 91;
    check( SDL_PushEvent( &marker ), "queue host event" );
    sGamepadOptions options;
    options.runtime_mode = eGamepadRuntimeMode::Hosted;
    check( gamepad.initialize( options ).succeeded(), "acquire hosted gamepad lease" );

    Gamepad second_manager;
    check( second_manager.initialize( options ).succeeded(), "acquire a second hosted lease" );
    VirtualGamepad device;
    device.button( SDL_GAMEPAD_BUTTON_SOUTH, true );
    SDL_PumpEvents();
    check( SDL_HasEvent( SDL_EVENT_GAMEPAD_ADDED ), "queue a host-owned gamepad event" );
    check( gamepad.update().succeeded() && gamepad.frame().gamepads.size() == 1U
           && gamepad.frame().gamepads.front().isDown( eGamepadButton::South )
           && second_manager.update().succeeded() && second_manager.frame().gamepads.size() == 1U,
           "sample SDL state after the host pumps events" );
    check( SDL_HasEvent( marker_type ) && SDL_HasEvent( SDL_EVENT_GAMEPAD_ADDED ),
           "hosted capture preserves host user and gamepad events" );

    gamepad.shutdown();
    check( SDL_WasInit( SDL_INIT_GAMEPAD ) != 0U && second_manager.update().succeeded(),
           "shutting down one hosted owner preserves the other lease" );
    device.detach();
    second_manager.shutdown();
    check( SDL_WasInit( SDL_INIT_EVENTS ) != 0U
           && ( SDL_WasInit( SDL_INIT_GAMEPAD ) != 0U ) == host_owns_gamepad_in,
           "retain exactly the host's own subsystem references" );
    SDL_Event observed{};
    check( SDL_PeepEvents( &observed, 1, SDL_GETEVENT, marker_type, marker_type ) == 1
           && observed.user.code == marker.user.code, "host event survives WSE shutdown" );
}

} // namespace

int main()
{
    try
    {
        if ( !virtualOnlyEnvironment() )
        {
            std::fputs( "SKIP: native Linux input device paths are present or cannot be assessed\n", stderr );
            return 77;
        }
        testStandalone();
        testHosted( false );
        testHosted( true );
        return 0;
    }
    catch ( const std::exception& error )
    {
        std::fprintf( stderr, "SDL Gamepad contract: %s\n", error.what() );
        return 1;
    }
}
