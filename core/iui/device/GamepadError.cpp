//! @file GamepadError.cpp
//! @brief \~japanese ゲームパッドの共通エラー. \~english Portable gamepad errors.
// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 WapitiStew. All rights reserved.

#include <iui/device/GamepadError.h>

namespace wse
{
namespace iui
{
namespace
{

struct sErrorDescription final
{
    eGamepadErrorCategory category;
    const char* message;
};

constexpr sErrorDescription ERROR_DESCRIPTIONS[] = {
      { eGamepadErrorCategory::None,              "" }
    , { eGamepadErrorCategory::InvalidArgument,   "Invalid gamepad options" }
    , { eGamepadErrorCategory::InvalidState,      "Gamepad is already initialized" }
    , { eGamepadErrorCategory::InvalidState,      "Gamepad is not initialized" }
    , { eGamepadErrorCategory::InvalidState,      "Gamepad runtime ownership conflict" }
    , { eGamepadErrorCategory::InputOutput,       "Gamepad backend initialization failed" }
    , { eGamepadErrorCategory::InputOutput,       "Gamepad enumeration failed" }
    , { eGamepadErrorCategory::InputOutput,       "Gamepad open failed" }
    , { eGamepadErrorCategory::InputOutput,       "Gamepad read failed" }
    , { eGamepadErrorCategory::ResourceExhausted, "Gamepad resources exhausted" }
    , { eGamepadErrorCategory::Unsupported,       "Gamepad operation is unsupported" }
    , { eGamepadErrorCategory::Internal,          "Internal gamepad failure" }
};

static_assert( sizeof( ERROR_DESCRIPTIONS ) / sizeof( sErrorDescription ) ==
               static_cast<U16>( eGamepadErrorCode::InternalFailure ) + 1U );

} // namespace

GamepadError::GamepadError() noexcept
    : GamepadError( eGamepadErrorCode::None )
{
}

GamepadError::GamepadError( const eGamepadErrorCode code_in, const S64 native_code_in ) noexcept
    : m_code( static_cast<U16>( code_in ) <= static_cast<U16>( eGamepadErrorCode::InternalFailure )
                  ? code_in : eGamepadErrorCode::InternalFailure )
    , m_native_code( native_code_in )
{
}

bool GamepadError::ok() const noexcept
{
    return m_code == eGamepadErrorCode::None;
}

eGamepadErrorCategory GamepadError::category() const noexcept
{
    return ERROR_DESCRIPTIONS[static_cast<U16>( m_code )].category;
}

eGamepadErrorCode GamepadError::code() const noexcept
{
    return m_code;
}

const char* GamepadError::message() const noexcept
{
    return ERROR_DESCRIPTIONS[static_cast<U16>( m_code )].message;
}

S64 GamepadError::nativeCode() const noexcept
{
    return m_native_code;
}

} // namespace iui
} // namespace wse
