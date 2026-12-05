// @file gamepad.cpp
// @brief Read gamepad frames and connection changes from a C++ application loop.

#include <iui/stew.h>

#include <chrono>
#include <iostream>
#include <thread>

int main()
{
    using namespace std::chrono_literals;
    using Button = wse::iui::eGamepadButton;
    using Clock = std::chrono::steady_clock;

    wse::iui::Gamepad gamepad;
    const auto initialized = gamepad.initialize();
    if ( !initialized.succeeded() )
    {
        std::cerr << "Gamepad initialization: " << initialized.error().message() << '\n';
        return 1;
    }

    for ( const auto deadline = Clock::now() + 3s; Clock::now() < deadline; )
    {
        const auto status = gamepad.update();
        if ( !status.succeeded() )
        {
            std::cerr << "Gamepad update: " << status.error().message() << '\n';
            return 1;
        }

        const auto& frame = gamepad.frame();
        for ( const auto& change : frame.connection_changes )
        {
            std::cout << "Gamepad " << change.id.value;
            if ( change.change == wse::iui::eGamepadConnectionChange::Disconnected )
            {
                std::cout << " disconnected\n";
                continue;
            }
            const auto* p_info = gamepad.findDeviceInfo( change.id );
            std::cout << " connected";
            if ( p_info && !p_info->name.empty() ) std::cout << ": " << p_info->name;
            std::cout << '\n';
        }

        if ( frame.isFresh( Clock::now() ) )
        {
            for ( const auto& sample : frame.gamepads )
            {
                if ( sample.sample_state != wse::iui::eGamepadSampleState::Ready ) continue;
                if ( sample.wasPressed( Button::South ) )
                {
                    std::cout << "Gamepad " << sample.id.value << " South pressed, left stick=("
                              << sample.left_x << ", " << sample.left_y
                              << "), right trigger=" << sample.right_trigger << '\n';
                }
                if ( sample.wasReleased( Button::South ) )
                {
                    std::cout << "Gamepad " << sample.id.value << " South released\n";
                }
            }
        }
        std::this_thread::sleep_for( 16ms );
    }

    // The owner also shuts down automatically on early returns.
    gamepad.shutdown();
    return 0;
}
