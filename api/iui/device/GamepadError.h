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
//! @file GamepadError.h
//! @brief \~japanese ゲームパッド入力の共通エラー型.
//! \~english Portable gamepad error and status types.
#pragma once

#include "../../dynamic.h"
#include "../../wse/depend/wse_Typedef.h"
#include "../../wse/utility/wse_Result.h"

namespace wse
{
namespace iui
{

//! \~japanese エラーの共通分類. \~english Portable error categories.
enum class eGamepadErrorCategory : U8
{
      None              = 0U
    , InvalidArgument   = 1U
    , InvalidState      = 3U
    , InputOutput       = 4U
    , Unsupported       = 9U
    , ResourceExhausted = 10U
    , Internal          = 11U
};

//! \~japanese 分岐に利用できる安定コード. \~english Stable codes for programmatic handling.
enum class eGamepadErrorCode : U16
{
      None                 = 0U
    , InvalidOptions       = 1U
    , AlreadyInitialized   = 2U
    , NotInitialized       = 3U
    , RuntimeConflict      = 4U
    , BackendInitFailed    = 5U
    , EnumerationFailed    = 6U
    , OpenFailed           = 7U
    , ReadFailed           = 8U
    , ResourceExhausted    = 9U
    , Unsupported          = 10U
    , InternalFailure      = 11U
};

//! \~japanese 安定コードと、分岐に使わない診断値.
//! \~english Stable code and diagnostic fields for reporting.
class WSE_API GamepadError final
{
public:
    GamepadError() noexcept;
    //! @param [in] code_in Error code.
    //! @param [in] native_code_in Diagnostic code, or zero when unavailable.
    explicit GamepadError(
          const eGamepadErrorCode code_in
        , const S64 native_code_in = 0
    ) noexcept;

    bool ok() const noexcept;
    eGamepadErrorCategory category() const noexcept;
    eGamepadErrorCode code() const noexcept;
    //! @return A diagnostic string with process lifetime.
    const char* message() const noexcept;
    S64 nativeCode() const noexcept;

private:
    eGamepadErrorCode m_code;
    S64 m_native_code;
};

using GamepadStatus = Status< GamepadError >;

} // namespace iui
} // namespace wse
