# Controls, Steering Wheel, Shifter, FFB & Assists Notes

Design and integration spec for [controls.h](../controls.h) (tested by [controls_test.c](../controls_test.c)).

---

## 1. SDL3 API Verification & `build/base.def` Import List

All symbols below were **verified directly** in the export table of `~/Games/MidtownMadness/remix/base.dll` (`objdump -p`) AND checked against SDL3 official docs (`<SDL3/SDL_joystick.h>`, `<SDL3/SDL_haptic.h>`, `<SDL3/SDL_keyboard.h>`, `<SDL3/SDL_init.h>`).

### Joystick / Wheel / Keyboard imports (all present in `base.dll`)

| Function | SDL3 signature | Purpose |
|---|---|---|
| `SDL_GetJoysticks` | `SDL_JoystickID *SDL_GetJoysticks(int *count)` | Enumerate connected wheels/pedals/shifters (free with `SDL_free`) |
| `SDL_OpenJoystick` | `SDL_Joystick *SDL_OpenJoystick(SDL_JoystickID id)` | Open raw wheel, pedal, or H-shifter device |
| `SDL_CloseJoystick` | `void SDL_CloseJoystick(SDL_Joystick *j)` | Close on disconnect/shutdown (after closing `SDL_Haptic`!) |
| `SDL_JoystickConnected` | `bool SDL_JoystickConnected(SDL_Joystick *j)` | Hotplug liveness check |
| `SDL_GetJoystickNameForID` | `const char *SDL_GetJoystickNameForID(SDL_JoystickID id)` | Classify wheels, pedals, standalone shifters |
| `SDL_GetJoystickPathForID` | `const char *SDL_GetJoystickPathForID(SDL_JoystickID id)` | Correlate SDL device to `/dev/input/eventX` (evdev helper) |
| `SDL_GetJoystickTypeForID` | `SDL_JoystickType SDL_GetJoystickTypeForID(SDL_JoystickID id)` | Detect `SDL_JOYSTICK_TYPE_WHEEL` (`2`) / `GAMEPAD` (`1`) |
| `SDL_GetJoystickVendorForID` | `Uint16 SDL_GetJoystickVendorForID(SDL_JoystickID id)` | USB VID fallback detection |
| `SDL_GetJoystickProductForID` | `Uint16 SDL_GetJoystickProductForID(SDL_JoystickID id)` | USB PID fallback detection |
| `SDL_IsGamepad` | `bool SDL_IsGamepad(SDL_JoystickID id)` | Distinguish Xbox/PS pads from raw HID wheels |
| `SDL_GetNumJoystickAxes` | `int SDL_GetNumJoystickAxes(SDL_Joystick *j)` | Bounds-check calibration / axis reads |
| `SDL_GetNumJoystickButtons` | `int SDL_GetNumJoystickButtons(SDL_Joystick *j)` | Bounds-check H-shifter gate / wheel button reads |
| `SDL_GetNumJoystickHats` | `int SDL_GetNumJoystickHats(SDL_Joystick *j)` | Optional D-pad hat reads |
| `SDL_GetJoystickAxis` | `Sint16 SDL_GetJoystickAxis(SDL_Joystick *j, int axis)` | Raw `-32768..32767` wheel & pedal positions |
| `SDL_GetJoystickButton` | `bool SDL_GetJoystickButton(SDL_Joystick *j, int button)` | Wheel buttons, paddles, H-shifter gates |
| `SDL_GetJoystickHat` | `Uint8 SDL_GetJoystickHat(SDL_Joystick *j, int hat)` | Wheel D-pad POV hat |
| `SDL_RumbleJoystick` | `bool SDL_RumbleJoystick(SDL_Joystick *j, Uint16 lo, Uint16 hi, Uint32 ms)` | Graceful FFB rumble fallback |
| `SDL_GetKeyboardState` | `const bool *SDL_GetKeyboardState(int *numkeys)` | Keyboard fallback + assist/calibration hotkeys (do NOT free!) |
| `SDL_InitSubSystem` | `bool SDL_InitSubSystem(SDL_InitFlags flags)` | Ensure `SDL_INIT_HAPTIC` (`0x1000u`) & `SDL_INIT_JOYSTICK` (`0x0200u`) |
| `SDL_WasInit` | `SDL_InitFlags SDL_WasInit(SDL_InitFlags flags)` | Check before initializing haptic subsystem |

### Optional SDL3 Haptic (true FFB) imports (also all present in `base.dll`)

| Function | SDL3 signature |
|---|---|
| `SDL_IsJoystickHaptic` | `bool SDL_IsJoystickHaptic(SDL_Joystick *j)` |
| `SDL_OpenHapticFromJoystick` | `SDL_Haptic *SDL_OpenHapticFromJoystick(SDL_Joystick *j)` |
| `SDL_CloseHaptic` | `void SDL_CloseHaptic(SDL_Haptic *h)` *(MUST close before `SDL_CloseJoystick`!)* |
| `SDL_GetHapticFeatures` | `Uint32 SDL_GetHapticFeatures(SDL_Haptic *h)` |
| `SDL_SetHapticAutocenter` | `bool SDL_SetHapticAutocenter(SDL_Haptic *h, int autocenter)` *(0 disables firmware spring)* |
| `SDL_SetHapticGain` | `bool SDL_SetHapticGain(SDL_Haptic *h, int gain)` *(0..100)* |
| `SDL_CreateHapticEffect` | `SDL_HapticEffectID SDL_CreateHapticEffect(SDL_Haptic *h, const SDL_HapticEffect *e)` *(returns `int`, `< 0` on error)* |
| `SDL_UpdateHapticEffect` | `bool SDL_UpdateHapticEffect(SDL_Haptic *h, SDL_HapticEffectID id, const SDL_HapticEffect *data)` |
| `SDL_RunHapticEffect` | `bool SDL_RunHapticEffect(SDL_Haptic *h, SDL_HapticEffectID id, Uint32 iterations)` |
| `SDL_StopHapticEffect` | `bool SDL_StopHapticEffect(SDL_Haptic *h, SDL_HapticEffectID id)` |
| `SDL_DestroyHapticEffect` | `void SDL_DestroyHapticEffect(SDL_Haptic *h, SDL_HapticEffectID id)` |

### Lines for the lead to append to `build/base.def` (in `build.sh`)

```def
SDL_GetJoysticks
SDL_OpenJoystick
SDL_CloseJoystick
SDL_JoystickConnected
SDL_GetJoystickNameForID
SDL_GetJoystickPathForID
SDL_GetJoystickTypeForID
SDL_GetJoystickVendorForID
SDL_GetJoystickProductForID
SDL_IsGamepad
SDL_GetNumJoystickAxes
SDL_GetNumJoystickButtons
SDL_GetNumJoystickHats
SDL_GetJoystickAxis
SDL_GetJoystickButton
SDL_GetJoystickHat
SDL_RumbleJoystick
SDL_GetKeyboardState
SDL_InitSubSystem
SDL_WasInit
SDL_IsJoystickHaptic
SDL_OpenHapticFromJoystick
SDL_CloseHaptic
SDL_GetHapticFeatures
SDL_SetHapticAutocenter
SDL_SetHapticGain
SDL_CreateHapticEffect
SDL_UpdateHapticEffect
SDL_RunHapticEffect
SDL_StopHapticEffect
SDL_DestroyHapticEffect
```

Note on `SDL_HapticEffect` binary ABI (32-bit Windows, freestanding DLL without SDL3 headers):
- `SDL_HapticEffectType` is `Uint16` (`SDL_HAPTIC_CONSTANT = 0x0001`, `SINE = 0x0002`, `SPRING = 0x0080`, `DAMPER = 0x0100`, `INERTIA = 0x0200`, `FRICTION = 0x0400`, `LEFTRIGHT = 0x0800`).
- `SDL_HapticDirection` is `{ Uint8 type; /* 3B pad */ Sint32 dir[3]; }` (16 bytes, alignment 4; `SDL_HAPTIC_POLAR = 0`, `CARTESIAN = 1`, `STEERING_AXIS = 3`).
- `SDL_HapticConstant` = 44 bytes; `SDL_HapticCondition` = 68 bytes (largest member on both 32-bit and 64-bit). Zero a 68-byte aligned struct (or exact shadow union matching SDL3's `SDL_HapticEffect`) and verify against `SDL_GetHapticFeatures` before calling `SDL_CreateHapticEffect`.
- **Important**: `SDL_InitSubSystem(SDL_INIT_HAPTIC)` is NOT called by `Open1560.exe` (verified: `base.dll` exports it, `Open1560.exe` calls `SDL_Init` / `SDL_InitSubSystem` with unknown flags — check at runtime with `SDL_WasInit(CTRL_INIT_HAPTIC)`).

---

## 2. Force Feedback Reality: SDL3 Haptic vs Raw Linux `evdev` Host Helper

### What SDL3 genuinely offers for wheels
SDL3 **does** support true force feedback via `SDL_haptic.h`:
- `SDL_HAPTIC_CONSTANT` (self-aligning torque, soft-lock end stop, shift/kerb/impact jolts)
- `SDL_HAPTIC_SPRING` / `SDL_HAPTIC_DAMPER` / `SDL_HAPTIC_FRICTION` / `SDL_HAPTIC_INERTIA` (`SDL_HapticCondition`)
- `SDL_HAPTIC_SINE` (`SDL_HapticPeriodic` for ABS pulse / kerb rumble)
- `SDL_HAPTIC_STEERING_AXIS` (`direction.type = 3`, added in SDL3 to avoid axis-index mismatch)
- `SDL_SetHapticAutocenter(h, 0)` and `SDL_SetHapticGain(h, 0..100)`
- Simple fallback: `SDL_RumbleJoystick(j, low, high, ms)`

### Why Wine + Windows `base.dll` may still fail true FFB
Even though `base.dll` exports every `SDL_Haptic*` symbol, the game runs the **Windows** build of SDL3 under **Wine** (`winebus.sys` -> DirectInput -> host SDL/evdev/hidraw). Under Wine:
1. Windows SDL3 talks to DirectInput/HID rather than Linux `evdev` directly; `SDL_IsJoystickHaptic` often returns `false` or omits `SDL_HAPTIC_CONSTANT` / `SDL_HAPTIC_SPRING` depending on Wine version, `winebus` backend (`Enable SDL`, `DisableHidraw`), and wheel kernel driver (`hid-lg4ff`, `hid-tmff2`, `hid-fanatec`, etc.).
2. `SDL_RumbleJoystick` may succeed only as dual-motor rumble (no directional torque) or return `false` on raw wheels.

### Proposed fallback: Linux `evdev` host helper (`ffb-helper`, future)
Because `remix-play` runs bwrap with `--ro-bind "$root" "$root"` (and `--bind "$root/remix" "$root/remix"`, `--dev-bind /dev /dev`, `--unshare-net`, `--unshare-pid`), **a tiny host Python/C daemon can share a memory-mapped page in `remix/ffb.bin`** (exact same pattern as `agent.bin`!):
1. DLL writes a seqlock-protected `CtrlFfbRequest` + wheel `vendorId`/`productId`/name/lease timestamp into `remix/ffb.bin`.
2. Host helper opens the matching `/dev/input/eventX` (found via `EVIOCGBIT(EV_FF)` checking `FF_CONSTANT`, `FF_SPRING`, `FF_DAMPER`, `FF_FRICTION`, `FF_PERIODIC`, verified present in `/usr/include/linux/input.h`).
3. Helper uploads/updates kernel effects using `EVIOCSFF` (`_IOW('E', 0x80, struct ff_effect)`), removes with `EVIOCRMFF`, writes `EV_FF` gain (`FF_GAIN=0x60`) / autocenter (`FF_AUTOCENTER=0x61`) events, and zeros all torque if the DLL lease expires (> 250 ms) so a crashed game can never hold a wheel at full torque!
4. **Device permission caveat verified on this host**: user `a3ro-dev` is in groups `a3ro-dev,wheel` (NOT `input`), and `/dev/input/event*` is `crw-rw---- root input` while `/dev/hidraw0` is `crw------- root root`. When a wheel is attached, either logind `uaccess` ACL grants user access or a udev rule (`MODE="0660", TAG+="uaccess"` / adding user to `input`) will be required for `evdev` write access.

### Recommended runtime backend order
1. `ffb-helper` (`remix/ffb.bin` -> Linux `evdev` `FF_CONSTANT` + conditions) if helper lease is live.
2. SDL3 `SDL_Haptic*` (`SDL_OpenHapticFromJoystick` + `SDL_HAPTIC_CONSTANT` / `SPRING` / `DAMPER`) if `SDL_IsJoystickHaptic` reports `CTRL_HAPTIC_CONSTANT` under Wine.
3. `SDL_RumbleJoystick(wheelJoy, rumbleLow*65535, rumbleHigh*65535, 170)` (uses `CtrlFfbRequest.rumbleLow/High`).
4. Existing `suspension.h` gamepad rumble if gamepad is active.

---

## 3. Integration Points into `driving.h` (`axis()` / `button()` / `motors()`)

Include `#include "controls.h"` right after `typedef unsigned char Byte;` / `static float bounded(...)` (or right alongside `#include "suspension.h"`). Zero symbol clashes — every helper uses `ctrl*`.

### Global state (added in `driving.h` by the lead)
```c
static CtrlDeviceManager ctrlDM;
static CtrlWheelCal ctrlWheelCal;
static CtrlWheelInputState ctrlWheelIn;
static CtrlGamepadState ctrlPad;
static CtrlKeyboardState ctrlKb;
static CtrlShifterState ctrlShifter;
static CtrlAssists ctrlAssists;
static CtrlFfbState ctrlFfb;
static ControlsState ctrlNow;
static CtrlFfbRequest ctrlFfbOut;
static void *ctrlWheelJoy, *ctrlShifterJoy;
```

### Per-frame hook in `updateCar()` (once per presented frame)
1. Call `ctrlDevManagerRefresh(&ctrlDM, devs, n, now, 0)` (probes at 350 ms cadence; closes/opens `SDL_Joystick*` when `wheelId` changes, closing any `SDL_Haptic*` first).
2. Read `const ctrlU8 *keys = (const ctrlU8 *)SDL_GetKeyboardState(&numKeys);` and call:
   ```c
   ctrlU32 evt = ctrlPollAssistKeys(&ctrlAssists, &ctrlWheelCal, &ctrlShifter,
                                    &ctrlDM, &ctrlKb, keys, numKeys);
   ```
   (Log toggled assist/preset/range changes or display HUD toast.)
3. Sample the active device (unless `agentDriving()` owns input):
   - **`CTRL_DEV_WHEEL`**: read `SDL_GetJoystickAxis` / `SDL_GetJoystickButton` into stack arrays (`CTRL_MAX_AXES`, `CTRL_MAX_BUTTONS`); if `ctrlWheelCal.learner.active`, call `ctrlCalObserve`; call `ctrlSampleWheel(...)`. Notify activity if steer moved > 0.08 or any pedal > 0.1 or button pressed.
   - **`CTRL_DEV_GAMEPAD`**: keep calling `originalAxis(pad, i)` / `originalButton(pad, i)` on `livePad(pad)`; call `ctrlSampleGamepad(...)`. **Zero breakage of current pad path.**
   - **`CTRL_DEV_KEYBOARD`**: call `ctrlSampleKeyboard(...)`.
4. Feed telemetry into `CtrlFfbInput` and call `ctrlFfbCompute(&ctrlFfb, &ctrlAssists, &fin, &ctrlFfbOut)`.
   - Push `ctrlFfbOut` to `evdev` helper / `SDL_Haptic` / `SDL_RumbleJoystick` when wheel is active.
   - Keep `suspension.h` `haptics()` driving `originalRumble(pad, ...)` when gamepad is active.
5. Pass `ctrlNow.clutch`, `ctrlNow.gearRequest`, `ctrlNow.lights`, `ctrlNow.indicator`, `ctrlNow.hazard`, `ctrlNow.wiper`, `ctrlNow.reset`, `ctrlNow.clutchGrind`, and `ctrlAssists` to `vehicle.h` / `mmCarSim` / overlay logic.

### `axis(void *pad, int id)`
- Keep `agentDriving()` override first (unchanged).
- Keep menu stick -> D-pad logic unchanged (also allow wheel D-pad hat if desired).
- If `ctrlDM.activeKind == CTRL_DEV_GAMEPAD`: **preserve exact existing pad reads** (or optionally apply `ctrlNow.steer` instead of the legacy cubic hack `mag - (mag*(32768-mag)/32768)*...`).
- If `ctrlDM.activeKind == CTRL_DEV_WHEEL || ctrlDM.activeKind == CTRL_DEV_KEYBOARD`: return `ctrlEncodeGamepadAxis(&ctrlNow, id)` (`LX`, `LT`, `RT`) — **wheel cleanly overrides gamepad without altering `player0.cfg`!**

### `button(void *pad, int id)`
- Keep `agentDriving()` override first (unchanged).
- Keep menu stick synthesis (`id 11..14`) unchanged.
- If `ctrlDM.activeKind == CTRL_DEV_WHEEL || ctrlDM.activeKind == CTRL_DEV_KEYBOARD`: return `ctrlEncodeGamepadButton(&ctrlNow, id)` (maps `A=handbrake`, `B=lookBack`, `X=horn`, `Y=camera`, `Start=pause`, `RB=shiftUp`, `LB=shiftDown`).
- Else return `originalButton(pad, id)` (exact current behavior).

### `motors(void *pad, unsigned short low, unsigned short high, U ms)`
- Unchanged: still suppresses Open1560's legacy continuous rumble while our `haptics()` / `ctrlFfbCompute()` owns feedback.

### Sign-convention discrepancy to check live (important!)
- [BRIEF.md](BRIEF.md) states `mmCarSim::Steering` `+` = left, and `mcb.py` comments `+steer turns left, yaw_rate < 0 in a left turn`.
- However, checking `/tmp/opencode/user-play-1.json` (`t=0.36s -> t=0.40s`, `+Y` up, camera behind car looking `-X` so `+Z` is left):
  - `steering = -0.0566 -> -0.0710`, `yaw_rate = +0.2932 -> +0.3883 rad/s`, `heading_deg = -92.16 -> -91.32` (Δheading `+0.84°` in `0.041s` ≈ `+0.358 rad/s`, turning toward `+Z` = **LEFT**).
- `controls.h` defines `ControlsState.steer`: **`-1.0 = full LEFT`, `+1.0 = full RIGHT`** (matching SDL `LX` and `user-play-1.json`). Lead should verify live on the first wheel/pad run; if Open1560 expects negated `LX`, flip `steer.invert = 1` or negate in `ctrlEncodeGamepadAxis`.

---

## 4. Keyboard Mapping Table (Fallback + Assist/Wheel Hotkeys)

All scancodes are USB HID / SDL3 `SDL_SCANCODE_*` constants (verified).

### Driving fallback (active when no wheel/pad is selected)
| Key(s) | SDL3 Scancode | Action |
|---|---|---|
| `W` / `Up` | `26` / `82` | Throttle (ramped) |
| `S` / `Down` | `22` / `81` | Brake (ramped) |
| `A` / `Left` | `4` / `80` | Steer left (ramped + return-to-center) |
| `D` / `Right` | `7` / `79` | Steer right (ramped + return-to-center) |
| `Space` | `44` | Handbrake |
| `Left Shift` | `225` | Clutch (manual clutch mode) |
| `Q` / `E` | `20` / `8` | Sequential shift down / up |
| `0` | `39` | Direct gear: Neutral |
| `1`..`6` | `30`..`35` | Direct gear: 1st..6th |
| `H` | `11` | Horn |
| `C` | `6` | Cycle camera |
| `V` | `25` | Look back |
| `L` | `15` | Headlights toggle/cycle |
| `Z` / `X` | `29` / `27` | Left / right indicator |
| `N` | `17` | Hazard flashers |
| `K` | `14` | Wipers cycle |
| `R` | `21` | Reset / recover car |
| `Enter` | `40` | Start / pause |

### Global assist, calibration & device hotkeys (work with any active device)
| Key | SDL3 Scancode | Action |
|---|---|---|
| `F1` | `58` | Start / commit wheel axis learning |
| `F2` | `59` | Toggle wheel range `900°` / `180°` |
| `F3` | `60` | Cycle shifter mode (`Auto` / `Sequential` / `H-pattern`) |
| `F4` | `61` | Cycle device override (`Auto` / `Keyboard` / `Gamepad` / `Wheel`) |
| `F5` | `62` | Toggle ABS |
| `F6` | `63` | Cycle Traction Control (`Off` / `Sport` / `Full`) |
| `F7` | `64` | Cycle Stability (`Off` / `Sport` / `Full`) |
| `F8` | `65` | Toggle Auto-blip |
| `F9` | `66` | Toggle Auto-clutch |
| `F10` | `67` | Toggle Auto gearbox |
| `F11` | `68` | Cycle Steering assist (`0.00` / `0.35` / `0.70`) |
| `F12` | `69` | Cycle Preset (`Simulation` / `Realistic` / `Casual`) |
| `-` / `=` | `45` / `46` | FFB strength `-5%` / `+5%` |
| `[` / `]` | `47` / `48` | Steering linearity `-0.10` / `+0.10` |

---

## 5. Presets Summary

| Setting | Simulation | Realistic (default) | Casual |
|---|---|---|---|
| ABS | Off | On | On |
| Traction Control | Off | Sport (1) | Full (2) |
| Stability | Off | Sport (1) | Full (2) |
| Auto-blip | Off | Off | On |
| Auto-clutch | Off | On | On |
| Anti-grind | On (blocks shift) | On | On |
| Auto gearbox | Off | Off | On |
| Steer assist | `0.00` | `0.25` | `0.70` |
| Steer linearity | `1.00` | `1.00` | `1.45` |
| FFB strength | `0.90` | `0.75` | `0.50` |
| FFB damping | `0.18` | `0.22` | `0.30` |
| FFB spring | `0.15` | `0.25` | `0.35` |

---

## 6. Verified vs Unverified

### Verified
- All 31 SDL3 joystick/haptic/keyboard functions listed in Section 1 exist in `~/Games/MidtownMadness/remix/base.dll` (`objdump -p`).
- SDL3 function signatures, `SDL_JoystickType` enum values, `SDL_HAPTIC_*` flags, `SDL_HapticEffect` / `Constant` / `Condition` / `Direction` / `Periodic` / `LeftRight` layouts, `SDL_INIT_JOYSTICK` / `HAPTIC` / `GAMEPAD` flags, and `SDL_SCANCODE_*` constants verified against SDL3 docs / headers via web search.
- Linux `evdev` constants (`EVIOCGBIT`, `EVIOCSFF`, `EVIOCRMFF`, `FF_CONSTANT`, `FF_SPRING`, `FF_DAMPER`, `FF_FRICTION`, `FF_INERTIA`, `FF_PERIODIC`, `FF_RUMBLE`, `FF_GAIN`, `FF_AUTOCENTER`) verified in `/usr/include/linux/input.h` and `/usr/include/linux/input-event-codes.h`.
- Host permissions verified: `a3ro-dev` is NOT in group `input`; `/dev/input/event*` is `0660 root:input`; `/dev/hidraw0` is `0600 root:root`.
- `controls.h` compiles cleanly and passes all unit tests in `controls_test.c` with `gcc -O2 -Wall -Wextra -lm` (0 warnings).
- `clang --target=i686-windows-msvc -Os -ffreestanding -fno-stack-protector` compiles `controls.h` with **zero** undefined symbols (`llvm-nm -u` empty — no `_memset`, `_memcpy`, or `libm` calls).

### Unverified (requires physical wheel attached + live Wine run)
- Whether Wine's `winebus.sys` + Windows `base.dll` exposes a real wheel as `SDL_JOYSTICK_TYPE_WHEEL`, marks `SDL_IsJoystickHaptic() == true`, and delivers `SDL_HAPTIC_CONSTANT` / `SPRING` / `DAMPER` forces smoothly (or requires the `evdev` host helper).
- Whether `SDL_RumbleJoystick()` produces any vibration on a given wheel under Wine.
- Actual axis/button indices for specific wheel/pedal/shifter hardware (designed to be learned dynamically via `ctrlCalBeginLearn` / `ctrlCalCommitLearn`).
- Whether `Open1560.exe` initializes `SDL_INIT_HAPTIC` or needs `SDL_InitSubSystem(CTRL_INIT_HAPTIC)` from our DLL.
- Live left/right steering polarity between `ControlsState.steer`, `ctrlEncodeGamepadAxis(LX)`, and `mmCarSim::Steering` (see discrepancy note in Section 3).
- Full DLL link once integrated into `driving.h` and `build/base.def` (existing files not touched per task constraints).
