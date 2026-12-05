# WSE IUI Gamepad Design

> Canonical language: English
> Documentation version: WSE 1.1.0
> Last synchronized: 2026-12-06

## Public boundary

`wse::iui::Gamepad` offers C++17 input for devices with a standard SDL3 gamepad mapping.
Link `WSE::Iui` and include `<iui/stew.h>` in builds with `WSE_ENABLE_IUI_GAMEPAD=ON`.
The target defines `WSE_HAS_IUI_GAMEPAD=1` for those builds. The option defaults to `OFF`.
The public contracts are in [Gamepad.h](../../../api/iui/device/Gamepad.h) and
[GamepadError.h](../../../api/iui/device/GamepadError.h). `GamepadStatus` uses the Core
[Result contract](ResultContract.md), and public data uses Core types such as `uint64_t` and
`float32_t`. Third-party and OS types stay private. [Keyboard](IuiKeyboard.md) retains its own
owner and update model.

SDL maps controls by physical position. `South` means the bottom face button. Its printed
label and its in-game action depend on the controller and application. Xbox, PlayStation,
Switch Pro and generic USB or Bluetooth devices may expose standard mappings, depending on
the model, firmware, transport, driver and SDL mapping database. The standard device list
contains mapped controllers. Applications assign actions and manage player selection. The
initial API covers standard buttons and axes, connection changes, and device information.
Rumble, sensors, touchpad, LEDs, battery, raw reports, mapping edits and bindings are future
scope. Applications implement repeat, hold timing and custom input settings.

```text
Application main loop
  ├─ calls ─> wse::iui::Gamepad
  │             ├─ returns ─> Core status and types
  │             ├─ owns ────> State and connection frame
  │             └─ owns ────> Private SDL3 adapter ── uses ──> OS drivers
  └─ calls ─> Separate Keyboard owner
```

## Owner and runtime

Use one main thread for construction, initialization, updates, reads, shutdown and
destruction. Calls must be serialized and non-reentrant. The owner is non-copyable and
non-movable. Default construction leaves the runtime unopened. `initialize(options)`
validates and copies the session settings, then acquires the runtime. Zero connected
devices is a valid initialized state. A failed first initialization leaves the owner
uninitialized. An initialization call on an open owner returns `AlreadyInitialized` and
preserves its session. `shutdown()` is idempotent and releases the devices and its runtime
ownership. Destruction does the same cleanup. `update()` before initialization returns
`NotInitialized`. WSE creates no Gamepad worker or input callbacks.

| Mode | Ownership and update requirements |
| --- | --- |
| `Standalone` (default) | The application gives this owner exclusive use of the SDL runtime, including its event pump, for the session. An already active SDL subsystem produces `RuntimeConflict`. The owner closes its gamepads and shuts down its runtime. |
| `Hosted` | The host initializes SDL events first and uses the same shared SDL runtime instance as WSE. On the same main thread, the host updates SDL events and, when manual gamepad updates are in use, gamepad data before each WSE update. WSE acquires its gamepad subsystem reference and reads the state. Shut down WSE owners before the host shuts down SDL. Keep mappings stable while WSE owners are active. Avoid WSE re-entry from SDL filters or event watches. |

Standalone pumps events and drains its private input queue. Hosted leaves the host event
queue intact. Hosted initialization returns `RuntimeConflict` when WSE cannot observe an
active SDL events subsystem.

## Observation and lifetime

Call `update()` once per application input tick. Each initialized call publishes a frame
that contains a sequence, a monotonic observation time, per-device samples and connection
changes. The frame is the observation unit across devices. An edge reports a change
between observed samples. Short taps or brief connections that end between updates can be
missed. Consume each edge and connection change once per frame sequence.

```text
Application                 Gamepad                  Private SDL3 adapter
  ├─ initialize(options) ───> ├─ acquire runtime ─────────> │
  │                                                        │
  │  On each tick, pump host SDL in Hosted mode.            │
  ├─ update(input_active) ──> ├─ capture ─────────────────> │
  │                           ├<─ status and samples ───────┘
  │                           ├─ reconcile, normalize and publish
  ├<─ overall status ─────────┤
  ├─ read frame and metadata >│
  │
  └─ shutdown() ─────────────>└─ close devices and release runtime
```

`frame()` and `findDeviceInfo()` return borrowed views, usable up to the next `update()`,
`shutdown()` or destruction. Copy needed frame or device data before then. Transfer owned
copies to another thread using application synchronization. Forward pause, failed updates
and shutdown through the same synchronization path so consumers can clear active input.

`sGamepadId` identifies one connection within one `Gamepad` owner. Zero is invalid. A
reconnection gets a new ID, even on the same physical device. IDs and frame sequences are
monotonic within the owner's lifetime, including after reinitialization. Device names and optional
vendor, product and product-version IDs are descriptive metadata. They may be absent or
change across transports, and equivalent devices may share them. Avoid persisting a
connection ID as a player or hardware identifier. States are in ascending ID order.
Connection differences list disconnections before connections, each in ascending ID order.
Differences report changes in observed mapped devices and carry no OS event ordering.

```text
Absent ── confirmed appearance / Connected, new ID ──> Listed
Listed ── valid input / baseline, then continuous edges ──> Listed
Listed ── pause or sample failure / neutral, discard baseline ──> Listed
Listed ── overall failure / no public sample or difference ─────> Listed*
Listed ── confirmed disappearance / Disconnected ──────> Absent

* Retain the last confirmed topology internally for the next successful observation.
```

## Frame, continuity and errors

| Observation | Frame and application behavior |
| --- | --- |
| Before the first update or after shutdown | `NotUpdated`, sequence zero and no input. Shutdown invalidates every connection ID without emitting connection changes. |
| First ready sample, reconnection, resume, or recovery from failure or a freshness gap | Establish a baseline. Held buttons are down. Pressed and released edges are clear. |
| Continuous ready samples for the same connection and capabilities | Detect presses with `current & ~previous` and releases with `previous & ~current`. Compare against the preceding valid sample within the freshness limit. |
| Per-device open or read failure | The per-device sample is `Unavailable` with neutral input and an error. The connection can still appear in a successful observation. Consume other ready samples normally. |
| Device disappears from a confirmed list | Publish `Disconnected`, remove its state and discard its comparison baseline. Cancel actions assigned to the ID. No synthetic button-release edge is emitted. |
| Overall observation failure | `update()` returns an error and publishes an empty `Unavailable` frame. The last confirmed topology is used for reconciliation after recovery. No connection change is inferred from missing observations. |
| `update(false)` | Suspend input and clear continuity. When enumeration succeeds, the frame is `Paused` with neutral samples and connection changes. The application controls the focus policy. |
| Updates stop | Existing values remain in memory. Consult `isFresh(std::chrono::steady_clock::now())` before use and clear actions when the frame expires. |

A consumable sample requires a fresh `Ready` frame and a per-device `Ready` sample.
`isFresh()` includes the age limit and rejects times earlier than the observation. The
observation timestamp is from the application-side monotonic clock and gives the age of
the WSE observation. Driver-side report delays can occur without a detectable error.
`GamepadError::code()` and `category()` are for branching. `message()` and `nativeCode()`
are diagnostic fields. The frame's device information is available through
`findDeviceInfo()` while the topology is known. On per-device failure inspect the sample's
`error` even if the overall update succeeds.

## Controls and normalization

| Input | Range and interpretation |
| --- | --- |
| Face, directional pad, shoulder, stick clicks, Start, Back and Guide | Standard positions or roles. A supported ready button can be down or up and has frame-local pressed/released edges. |
| Left and right sticks | Each component is in `[-1, 1]`, positive right and up. Each pair is radially clamped to unit length. Neutral is zero. |
| Left and right triggers | Each value is in `[0, 1]`, with zero released. |

Use `hasButton()` and `hasAxis()` for known capabilities, and `capabilities_known` to
distinguish unavailable capability information. Unsupported or unavailable buttons return
false from the state and edge queries. `axis_value()` returns zero for unsupported or
unavailable axes. The normalized public fields carry the same neutral value. Missing
components contribute zero to their stick pair.

The initial settings use a radial stick dead zone of `0.15`, a trigger dead zone of `0.05`
and a sample age limit of 250 ms. An option requires a finite dead zone in `[0, 1)` and a
positive age limit representable by the observation clock. For a normalized stick vector `v`,
let `r = hypot(v.x, v.y)` and let `d`
be its dead zone. For `r <= d` use zero, otherwise use
`(v / r) * ((min(r, 1) - d) / (1 - d))`. For a trigger `t`, use zero up to `d` and
`(t - d) / (1 - d)` above `d`. Settings are fixed for the session. To change them, shut
down and reinitialize. The application controls polling cadence and any further sensitivity,
inversion, calibration or action mapping.

## Build, distribution and evidence

Select `--component iui-gamepad` via Bootstrap before configuring with the feature enabled.
It selects IUI and the pinned SDL3 dependency for the target. Use an explicit Bootstrap
step and an offline CMake configure. `WSE::Iui` remains the consumer link target with either
SHARED or STATIC WSE. See [Build and packaging](BuildPackaging.md) for runtime placement,
offline selection, the generated SBOM and third-party notices. See the
[C++ usage example](../../en/howto/cpp.md) for initialization and frame consumption.

The `wse.iui.gamepad_contract` test uses a fake backend for sample transitions,
normalization and recovery. `wse.iui.gamepad_sdl_contract` uses SDL virtual devices. On Linux
it skips when `/dev/input` or `/dev/hidraw*` is visible or `/dev` inspection fails.
Package checks verify feature isolation and distribution metadata. The `wse.iui.gamepad_example`
target builds the example. These checks support build and software-contract claims in the
tested configurations.
Physical device verification is **`HARDWARE_ON_HOLD`**. Model and transport coverage,
latency, drift, and platform-specific performance await authorized equipment and test runs.
See [Hardware validation](HardwareValidation.md) for evidence levels.

## Change history

| Date | Change |
| --- | --- |
| 2026-12-06 | Record the opt-in C++ Gamepad contract, SDL runtime ownership, sample semantics and validation scope. |
