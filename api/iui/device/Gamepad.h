//*****************************************************************************************************************
//! @author WapitiStew.
//! @par Character Code: UTF-8N
//! @par Return Code: LF
//! @date Dec-06, 2026 Create New.
//!
//! @copyright
//!   Copyright (C) 2026 WapitiStew. All rights reserved.
//!   SPDX-License-Identifier: Apache-2.0
//!   Licensed under the Apache License, Version 2.0; see the LICENSE
//!   file at the repository root.
//*****************************************************************************************************************
//! @file Gamepad.h
//! @brief \~japanese アプリケーションのループで更新するゲームパッド入力.
//! \~english Gamepad input advanced by the application loop.
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "GamepadError.h"

namespace wse
{
namespace iui
{

enum class eGamepadButton : U8
{
      South         = 0U
    , East          = 1U
    , West          = 2U
    , North         = 3U
    , DpadUp        = 4U
    , DpadDown      = 5U
    , DpadLeft      = 6U
    , DpadRight     = 7U
    , LeftShoulder  = 8U
    , RightShoulder = 9U
    , LeftStick     = 10U
    , RightStick    = 11U
    , Start         = 12U
    , Back          = 13U
    , Guide         = 14U
};

enum class eGamepadAxis : U8
{
      LeftX        = 0U
    , LeftY        = 1U
    , RightX       = 2U
    , RightY       = 3U
    , LeftTrigger  = 4U
    , RightTrigger = 5U
};

enum class eGamepadRuntimeMode : U8
{
      Standalone = 0U //!< \~japanese WSEがランタイムを単独管理する. \~english WSE owns the input runtime.
    , Hosted     = 1U //!< \~japanese アプリがランタイムを管理する. \~english The application owns the shared runtime.
};

enum class eGamepadConnectionChange : U8
{
      Connected    = 0U
    , Disconnected = 1U
};

enum class eGamepadFrameState : U8
{
      NotUpdated  = 0U
    , Ready       = 1U
    , Paused      = 2U
    , Unavailable = 3U
};

enum class eGamepadSampleState : U8
{
      Unavailable = 0U
    , Paused      = 1U
    , Ready       = 2U
};

//! \~japanese 同一manager内の接続世代。ゼロは無効.
//! \~english Connection identity scoped to one manager. Zero is invalid.
struct sGamepadId final
{
    uint64_t value{};
};

//! \~japanese 接続中の機器情報。モデル属性は取得できた場合だけ設定する.
//! \~english Metadata for a listed connection. Optional model fields never identify a physical unit uniquely.
struct sGamepadDeviceInfo final
{
    sGamepadId                   id;
    std::string                  name;
    std::optional<U16> vendor_id;
    std::optional<U16> product_id;
    std::optional<U16> product_version;
};

//! \~japanese 一台分の状態。軸は右・上が正、トリガーは0から1.
//! \~english One device sample. Stick X is positive right, Y is positive up, and triggers range from 0 to 1.
//! @details
//! \~japanese 押下・解放は同一接続の連続した有効観測の差分。非有効サンプルの入力は中立.
//! \~english Edges compare consecutive valid observations of one connection. Invalid input samples are neutral.
struct WSE_API sGamepadState final
{
    sGamepadId          id;
    eGamepadSampleState sample_state{ eGamepadSampleState::Unavailable };
    GamepadError        error;
    bool                capabilities_known{};
    U32                 supported_buttons{};
    U8                  supported_axes{};
    U32                 down_buttons{};
    U32                 pressed_buttons{};
    U32                 released_buttons{};
    float32_t           left_x{};
    float32_t           left_y{};
    float32_t           right_x{};
    float32_t           right_y{};
    float32_t           left_trigger{};
    float32_t           right_trigger{};

    //! @param [in] button_in Standard button position.
    bool hasButton( const eGamepadButton button_in ) const noexcept;
    //! @param [in] axis_in Standard axis.
    bool hasAxis( const eGamepadAxis axis_in ) const noexcept;
    //! @param [in] button_in Standard button position.
    bool isDown( const eGamepadButton button_in ) const noexcept;
    //! @param [in] button_in Standard button position.
    bool isUp( const eGamepadButton button_in ) const noexcept;
    //! @param [in] button_in Standard button position.
    bool wasPressed( const eGamepadButton button_in ) const noexcept;
    //! @param [in] button_in Standard button position.
    bool wasReleased( const eGamepadButton button_in ) const noexcept;
    //! @param [in] axis_in Standard axis.
    //! @return Normalized value, or zero for an unavailable or unsupported axis.
    float32_t axis_value( const eGamepadAxis axis_in ) const noexcept;
};

//! \~japanese 連続する確定一覧から観測した接続差分.
//! \~english Connection change observed between confirmed inventories.
struct sGamepadConnectionEvent final
{
    sGamepadId               id;
    eGamepadConnectionChange change{ eGamepadConnectionChange::Connected };
};

//! \~japanese 単一更新のスナップショット。コピーは独立して保持できる.
//! \~english One update snapshot. Copies remain independent of the original owner.
struct WSE_API sGamepadFrame final
{
    uint64_t                             sequence{};
    std::chrono::steady_clock::time_point observed_at{};
    std::chrono::milliseconds            max_sample_age{};
    eGamepadFrameState                   state{ eGamepadFrameState::NotUpdated };
    std::vector<sGamepadState>           gamepads;
    std::vector<sGamepadConnectionEvent> connection_changes;

    //! @param [in] now_in Reading from the same monotonic clock.
    //! @return True for a fresh frame that permits input. Per-device state is checked separately.
    bool isFresh( const std::chrono::steady_clock::time_point& now_in ) const noexcept;

    //! @param [in] id_in A connection ID belonging to the originating manager.
    //! @return A view into this frame, or nullptr when absent.
    const sGamepadState* findState( const sGamepadId id_in ) const noexcept;
};

//! \~japanese セッション内で固定する設定.
//! \~english Settings copied at initialization and fixed until shutdown.
struct sGamepadOptions final
{
    float32_t                 stick_dead_zone;
    float32_t                 trigger_dead_zone;
    std::chrono::milliseconds max_sample_age;
    eGamepadRuntimeMode       runtime_mode;

    sGamepadOptions() noexcept
        : stick_dead_zone   ( 0.15f )
        , trigger_dead_zone ( 0.05f )
        , max_sample_age    ( 250 )
        , runtime_mode      ( eGamepadRuntimeMode::Standalone )
    {
    }
};

//! \~japanese 単一メインスレッドで所有・更新する標準ゲームパッド入力.
//! \~english Standard gamepad input owned and updated on one main thread.
//! @details
//! \~japanese 全操作と破棄は同一メインスレッドで行い、再入しないこと。Hostedではホストが
//! 同じSDL実体のイベントを先に初期化し、各更新前にポンプして、Gamepad終了後に全体を解放する.
//! \~english Use and destroy on one main thread, with no re-entry. In Hosted mode, the host must
//! initialize events on the same SDL instance first, pump it before updates, and outlive this session.
class WSE_API Gamepad final
{
public:
    Gamepad() noexcept;
    ~Gamepad() noexcept;
    Gamepad( const Gamepad& other_in ) = delete;
    Gamepad& operator=( const Gamepad& other_in ) = delete;
    Gamepad( Gamepad&& other_inout ) = delete;
    Gamepad& operator=( Gamepad&& other_inout ) = delete;

    //! \~japanese 設定を検証し、入力ランタイムを初期化する.
    //! \~english Validates options and initializes the input runtime.
    //! @param [in] options_in Session options.
    //! @return Success or a gamepad error. A failed first initialization leaves the manager unopened.
    //! @pre In Standalone mode this manager is the sole user of its SDL runtime for the session.
    GamepadStatus initialize( const sGamepadOptions& options_in = sGamepadOptions{} );

    //! \~japanese 1回分の観測と差分を発行する.
    //! \~english Publishes one observation and its differences.
    //! @param [in] input_active_in Whether input may be used in the application.
    //! @return Overall observation status. Individual read/open failures are recorded per device.
    //! @post After an overall observation failure the frame is Unavailable, with no usable input.
    GamepadStatus update( const bool input_active_in = true );

    //! @return True after successful initialization until shutdown.
    bool isInitialized() const noexcept;

    //! @return The latest frame. Copy any content needed beyond the next update or shutdown.
    const sGamepadFrame& frame() const noexcept;

    //! @param [in] id_in A connection ID belonging to this manager.
    //! @return A view for a listed connection, or nullptr when absent or topology is unknown.
    const sGamepadDeviceInfo* findDeviceInfo( const sGamepadId id_in ) const noexcept;

    //! \~japanese デバイスを閉じ、所有するランタイムを解放する。再呼び出し可.
    //! \~english Closes devices and releases the owned runtime. Idempotent.
    void shutdown() noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
    uint64_t m_last_id;
    uint64_t m_last_sequence;
};

} // namespace iui
} // namespace wse
