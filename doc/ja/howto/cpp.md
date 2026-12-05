# 使い方

> Canonical source: [English C++ How-to](../../en/howto/cpp.md)
> Documentation version: WSE 1.1.0
> Last synchronized: 2026-12-06

C++プログラミングでの基本的な使い方を説明します。

## ヘッダのインクルード

```cpp
#include "wse/stew.h"
#include "tmr/stew.h"
```

## 関数の呼び出し

```cpp
 wse::double_xy points(10, 10);
```

## エラーハンドリング

* 関数は例外を投げる場合があります。必要に応じて `try/catch` で囲んでください。

```cpp
wse::registDefaultLog();
try
{
    /********/
} catch ( const std::exception& e )
{
    WLog() << "エラー: " << e.what();
}
```

### 例: 値を計算する関数

```cpp
 wse::double_xy pt1(10, 10);
 wse::double_xy pt2(50, 30);
double distance = pt1.distance( pt2 );
```

### 例: カメラデバイス操作

```cpp
using namespace wse::tmr;

const auto devices = WebCamera::enumerate();
if (!devices.succeeded() || devices.value().empty())
    return;
const auto capability = WebCamera::capabilities(devices.value().front());
if (!capability.succeeded() || capability.value().stream_profiles.empty())
    return;
const auto& profile = capability.value().stream_profiles.front();
if (profile.output_formats.empty()) return;

WebCamera camera;
const sCameraStreamConfiguration configuration{
    profile.native_format, profile.output_formats.front(), true};
if (!camera.open(devices.value().front(), configuration).succeeded())
    return;
if (!camera.start().succeeded())
    return;
const auto frame = camera.readFrame(1000U);
camera.stop();
camera.close();
```

Native形式とOutput形式を別々に選びます。ControlはCapabilityで`readable`／`writable`と対応Modeを確認し、
Extension Unitは広告されたSelectorと既知のPayload Schemaだけを使用してください。完全な例は
[`example/cpp/tmr/webcamera.cpp`](../../../example/cpp/tmr/webcamera.cpp)、旧Methodからの移行は
[WebCamera移行Guide](../WebCameraMigration.md)を参照してください。

### 例: キーボード

```cpp
bool is_runnable = true;
wse::iui::Keyboard   keyboard;
if( !keyboard.isAvailable() )
{
    return;
}
while( is_runnable )
{
    const int8_t key = keyboard.getASCII();

    if( key != wse::iui::ASCII_NULL )
    {
        switch( key )
        {
            case 'q' :
            {
                WLog() << "Press Q key";
                is_runnable = false;
            }break;
            case 'c' :
            {
                WLog() << "Press C key";
            } break;
            default  : { } break;
        }
    }
}
```

`isAvailable()`により、全Key Release状態とBackend利用不可／権限拒否／切断を区別します。LinuxはDeviceを
GrabせずPermissionも変更せずにevdevを読みます。ASCII値はUS Layout互換Projectionであり、Localize済み
Text／IME入力ではありません。


---

*詳細なAPI仕様は[API Reference](../API_REFERENCE.md)をご参照ください。*

### 例 ゲームパッド

IUIを[選択式のC++ Gamepad機能](../BuildGuide.md#選択式のc-gamepad)付きでビルドします。
[サンプル全体](../../../example/cpp/iui/gamepad.cpp)はメインスレッドで`wse::iui::Gamepad`を初期化し、
入力処理周期ごとに1回更新します。接続・切断ID、`South`ボタンの押下・解放、正規化済みのスティックと
トリガーの値を表示します。更新が成功しても、接続台数がゼロなら機器一覧は空です。

次のコードはアプリケーションのメインループで1回の更新を処理します。`input_active`はアプリケーションの
フォーカス方針に従って設定します。全体の更新が失敗したら使用中の操作を解除します。更新が成功した場合は、
入力休止中でも接続差分を処理できます。休止や失敗から復帰した最初の有効フレームでは、押し続けていたボタンを
`isDown()`で確認でき、押下・解放差分は空です。

```cpp
const auto status = gamepad.update(input_active);
const auto& frame = gamepad.frame();
if (status.succeeded() && frame.isFresh(std::chrono::steady_clock::now())) {
    for (const auto& sample : frame.gamepads) {
        if (sample.sample_state == wse::iui::eGamepadSampleState::Ready) {
            const bool accept = sample.wasPressed(wse::iui::eGamepadButton::South);
            const auto steer = sample.left_x;
            // Apply this device's actions here.
        }
    }
}
```

フレームの参照は次の更新または終了まで有効です。機器の入力が取得不能になったり、機器が切断されたりした場合は、
割り当てた操作を解除します。SDLホストで使う場合は`Hosted`を選び、[IUI Gamepad設計](../../design/ja/IuiGamepad.md)に
従ってWSEより先に同じSDLランタイムを更新します。

## 変更履歴


| 日付 | 変更内容 |
| --- | --- |
| 2026-12-06 | Gamepadのサンプルとアプリケーションループでの使い方を追加。 |
| 2026-10-15 | 文書のVersion表記をWSE 1.1.0へ同期。 |
| 2026-09-20 | 公開初版の仕様と手順を記載。 |
