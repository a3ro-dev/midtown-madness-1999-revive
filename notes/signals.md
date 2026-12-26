# Vehicle Signals & Driving School Integration

Documents [signals.h](/home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/signals.h),
[school.py](/home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/school.py),
and how the lead should wire them into `driving.h`, `agent.h`, the HUD/coach overlay, and host audio.

## 1. State Diagram Summary (`signals.h`)

```text
Turn Indicators (1.5 Hz = 666.7 ms period, 50% duty; ON="tick" [0,0.5), OFF="tock" [0.5,1)):
  OFF --(tap <280ms / cmd_lane_*)--------> LANE (left|right, 3 full ON+OFF flashes) --(3rd cycle)--> OFF
  OFF --(hold >=280ms / cmd_latch_*)-----> LATCH (left|right) --(armed + straight / counter-steer)--> OFF
  LANE --(hold >=280ms)------------------> LATCH
  ANY  --(same-dir press / cmd_cancel)---> OFF
  ANY  --(cmd_hazard_toggle)-------------> HAZARD (both lamps; survives IGN_OFF)
  HAZARD --(toggle off, saved LATCH & IGN>=ACC)--> LATCH (restored)
  HAZARD --(toggle off otherwise)----------------> OFF
  Auto-cancel guard: requires speed >= 1.5 m/s (never cancels stopped at an intersection).

Headlights:
  OFF --(cycle)--> PARKING --(cycle)--> LOW --(cycle)--> OFF
  LOW <--(highbeam_toggle)--> HIGH --(cycle)--> OFF
  Flash-to-pass (momentary hold): forces lamp_high=1, lamp_flash=1 regardless of switch/ignition.
  When IGN_OFF: parking stays energized, low/high drop out, warn_lights_left_on=1 (+ chime).

Wipers & Washer:
  OFF --(cycle)--> INT (1 sweep / 4.0s) --> LOW (1.1s sweep) --> HIGH (0.67s sweep) --> OFF
  Washer (hold): sets washer_spray=1 + 2.0s wipe tail (min LOW sweep). Parks when IGN_OFF.

Ignition, Engine, Park & Handbrake:
  OFF --(ign_cycle)--> ACC --(ign_cycle)--> ON --(ign_cycle if speed<1.5m/s, or hold 1s)--> OFF
  (OFF/ACC/ON) --(ign_start_held >=450ms if P || N || clutch>=0.5)--> START -> ON (engine_running=1)
  Manual stall: engine_running && !auto_gear && !park && gear!=1 && clutch<0.35 && v<0.8 && rpm<450 (350ms)
                (or force_stall=1) -> engine_running=0, stalled=1, ignition stays ON.
  Park latch: engage only when speed < 0.8 m/s; release requires brake > 0.10 (configurable).
  Handbrake latch: independent of momentary IOID_HAND; speed > 1.4 m/s raises warn_handbrake_driving.

Brake / Reverse / Horn:
  lamp_brake: hysteresis on foot brake (>0.05 on, <0.02 off). lamp_emergency_stop when brake>=0.85 & decel>=7.5 m/s^2.
  lamp_reverse: ignition ON/START && !park_gear && gear == 0 (Open1560 0=R, 1=N, 2+=fwd).
  horn_active: momentary (mirrors IOID_HORN / mmCarSim::HornPlaying @ +7948).
```

## 2. Sign-Convention Finding (Verify In-Game)

- `notes/BRIEF.md` and `mcb.py` comments state `+steering = left` and `r_left = -AngularVelocity.y`.
- However, the live Open1560 capture in `/tmp/opencode/user-play-1.json` shows the **opposite**:
  - `t=0.00`: `steering=+0.145`, `yaw_rate=-0.738`, `heading_deg: -90.37 -> -92.03` (turning RIGHT).
  - `t=0.32..0.44`: `steering=-0.045..-0.071`, `yaw_rate=+0.160..+0.521`, `heading_deg: -92.74 -> -89.40` (turning LEFT; CCW viewed from +Y).
- Therefore `signals.h` uses explicit `steer_left` (+ = LEFT) and `yaw_rate_left` (+ = LEFT) inputs:
  ```c
  in.steer_left    = -F(s, 6156); /* verify on live pad */
  in.yaw_rate_left =  F(s, 300);  /* ICS.AngularVelocity.y */
  ```
  `school.py` likewise uses live `yaw_rate > 0` = LEFT for indicator/mirror turn matching.

## 3. Conflict Analysis & Control Map

From `pcwindis/sdldinput.cpp`, `eventq7/sdlevent.cpp`, `mminput/input.cpp`, `mmgame/game.cpp`, and `guide.py`:
- `sdldinput.cpp` maps SDL buttons `0..3` (A/B/X/Y), `9/10` (LB/RB), `4/6` (Back/Start), `7/8` (L3/R3) to `rgbButtons[0..9]` (`kJButton1..10`) and D-pad `11..14` to `POVaxis` (`IOID_PAN` while driving, menu nav in `driving.h`). Button `5` (Guide) is unmapped in `sdldinput.cpp` and should be avoided (OS/Steam intercepts it).
- Active `player0.cfg` bindings (per `guide.py` / `mcb.py`): `A`=Handbrake (`IOID_HAND`), `B`=Look back (`IOID_LOKB`), `X`=Horn (`IOID_HORN`), `Y`=Camera (`IOID_CAM`), `LB`=Shift down (`IOID_DWNS`; also `SetReverse()` in automatic!), `RB`=Shift up (`IOID_UPSH`; also `SetDrive()` in automatic!).
- Therefore `sigDecodeGamepad()` uses **chord-gated `LB`/`RB` combos**: holding `LB`/`RB` suppresses the modifier and chord button from Open1560 via `*out_suppress_mask`; releasing `LB`/`RB` cleanly within `300 ms` with no chord emits a `70 ms` synthetic shift pulse via `*out_synthetic_mask`. In menus (`in_menu=1`), all chords and suppressions are disabled.

### Gamepad Map (SDL3 `SDL_GamepadButton` IDs)

| Function | Combo | SDL IDs | Stock Conflict Guard |
|---|---|---|---|
| Turn Left (tap: 3-flash, hold: latch) | `LB + D-pad Left` | `9 + 13` | `LB` & POV suppressed during chord |
| Turn Right (tap: 3-flash, hold: latch) | `LB + D-pad Right` | `9 + 14` | `LB` & POV suppressed |
| Headlights cycle (Off/Park/Low) | `LB + D-pad Up` | `9 + 11` | `LB` & POV suppressed |
| Hazards toggle | `LB + D-pad Down` | `9 + 12` | `LB` & POV suppressed |
| Handbrake latch toggle | `LB + A` | `9 + 0` | `LB` & `A` suppressed |
| Ignition cycle (hold 1s moving: kill) | `LB + B` | `9 + 1` | `LB` & `B` suppressed |
| Mirror/shoulder check Left | `LB + X` | `9 + 2` | `LB` & `X` (horn) suppressed |
| Rear-view mirror check | `LB + Y` | `9 + 3` | `LB` & `Y` (camera) suppressed |
| High beam toggle (Low/High) | `RB + D-pad Up` | `10 + 11` | `RB` & POV suppressed |
| Flash-to-pass (hold) | `RB + D-pad Down` | `10 + 12` | `RB` & POV suppressed |
| Wipers cycle (Off/Int/Low/High) | `RB + D-pad Right` | `10 + 14` | `RB` & POV suppressed |
| Washer (hold) | `RB + D-pad Left` | `10 + 13` | `RB` & POV suppressed |
| Park gear toggle | `RB + A` | `10 + 0` | `RB` & `A` suppressed |
| Ignition start / crank (hold) | `RB + B` | `10 + 1` | `RB` & `B` suppressed |
| Mirror/shoulder check Right | `RB + X` | `10 + 2` | `RB` & `X` suppressed |
| Cancel turn signal | `RB + Y` | `10 + 3` | `RB` & `Y` suppressed |
| Horn (native) | `X` | `2` | None (native `IOID_HORN`) |

Optional aliases (unmapped in `player0.cfg`, though bound to `IOID_TRANS`/`IOID_REV` in `mmiJOYSTICK` default): `L3 (7)` / `R3 (8)` for mirror checks on wheels/pads if desired.

### Keyboard Map (SDL3 Scancodes; conflict-free vs `mminput/input.cpp` & `mmgame/game.cpp`)

| Function | Key | SDL Scancode | Notes |
|---|---|---|---|
| Turn Left / Right | `[` / `]` (alt `,` / `.`) | `47` / `48` (`54` / `55`) | Unused in release builds |
| Hazards | `G` (alt `\`) | `10` (`49`) | Unused |
| Headlights cycle | `L` | `15` | `H` is stock HUD |
| High beam toggle | `K` | `14` | Unused |
| Flash-to-pass (hold) | `F` | `9` | Unused |
| Wipers cycle / Washer (hold) | `U` / `O` | `24` / `18` | Unused |
| Ignition cycle / Start (hold) | `J` / `N` | `13` / `17` | Unused |
| Handbrake latch / Park toggle | `B` / `P` | `5` / `19` | `Space` stays momentary `IOID_HAND` |
| Horn (native) | `Enter` | `40` | Native `IOID_HORN` |
| Mirror checks (Rear / L / R) | `8` / `9` / `0` | `37` / `38` / `39` | CD player uses `2..5` |

Note: `sdlevent.cpp` omits explicit `EQ_VK_*` for `[`, `]`, `\` (falls back to `MapVirtualKeyA`). Reading keyboard state via `SDL_GetKeyboardState` in the DLL avoids depending on `sdlevent.cpp`.

## 4. Exact Integration Contract

### `driving.h` (DLL frame hook + `button()` gating)
1. `#include "signals.h"` after `U` / `Byte` typedefs and `suspension.h` (no name clashes; all prefixed `sig*`/`Sig*`/`SIG_*`).
2. Keep module globals: `static SigState gSig; static SigChordState gChord; static SigOutput gSigOut; static U gSigSuppress, gSigSynth, gSigRawBtns;`. Call `sigInit(&gSig)` (or `sigInitCold(&gSig)` when starting an exam) and `sigChordInit(&gChord)` on car reset.
3. In `updateCar()`, before `agentCar()`:
   - Build `SigInput in = {0};` with `now_ms`, `dt_ms`, `speed_ms`, `prev_speed_ms`, `steer_left = -F(s, 6156)`, `yaw_rate_left = F(s, 300)`, `brake = F(s, 6148)`, `throttle = F(s, 5852)`, `rpm`, `gear = next`, `auto_gear = I(s, 5920)`. Also OR `in.horn_held |= (I(s, 7948) != 0);` (`mmCarSim::HornPlaying` @ offset `7948`, verified in `pdb-types.txt`).
   - Run `sigDecodeGamepad(&gChord, gSigRawBtns, now, menu, &in, &gSigSuppress, &gSigSynth);` (sample raw buttons inside `updateCar()` via `originalButton` or maintain bitmask in `button()`).
   - Run `sigStep(&gSig, &in, 0, &gSigOut);`.
   - If `gSigOut.haptic.triggered`, forward straight into `suspension.h`:
     ```c
     addPulse(now, gSigOut.haptic.hold_ms, gSigOut.haptic.total_ms,
              gSigOut.haptic.low, gSigOut.haptic.high, 0.f, 0.f);
     ```
   - Optional physics enforcement:
     - When `gSigOut.park_gear`, write `I(s, 6080) = 1;` (`mmTransmission::InPark`) and apply `F(s, 6152) = 1.f;`.
     - When `gSigOut.handbrake_latched`, force `F(s, 6152) = 1.f;` (OR with momentary `IOID_HAND`).
     - When `!gSigOut.engine_running`, cut `F(s, 5852) = 0.f;` (throttle cut) so cold-start/stall actually prevents driving off.
4. In `button(void *pad, int id)`:
   - Sample raw state into `gSigRawBtns` bit `id` (when `!menu && id >= 0 && id < 32`).
   - Return `0` if `(gSigSuppress >> id) & 1u`, or `1` if `(gSigSynth >> id) & 1u`; otherwise pass through as before.

### `agent.h` (`agent.bin` `pad[0..19]`, bytes `176..255`)
Zero existing offsets `0..175` change. Proposed layout (also printed by `python3 school.py schema`):
- `pad[0]` (`@176`, `u32`): `sig_bits = gSigOut.packed_bits` (see bit map in `signals.h`).
- `pad[1]` (`@180`, `f32`): `wiper_pos` (`0..1`).
- `pad[2..6]` (`@184..200`, `f32`): `lane_offset_m`, `lane_width_m`, `road_heading_deg`, `road_curvature`, `lane_confidence`.
- `pad[7]` (`@204`, `f32`): `speed_limit_kmh`.
- `pad[8..9]` (`@208..212`, `f32`): `lead_dist_m` (`<0` none), `lead_speed_ms`.
- `pad[10]` (`@216`, `f32`): `stop_sign_dist_m` (`<0` none).
- `pad[11]` (`@220`, `f32`): `grade_pct`.
- `pad[12]` (`@224`, `u32`): `road_flags` (`bit0=off_road, bit1=stop_zone, bit2=in_intersection, bit3=wrong_way`).
- `pad[13]` (`@228`, `u32`): `weather` (`mmWeather`: 0=Sun, 1=Fog, 2=Rain, 3=Snow).
- `pad[14]` (`@232`, `u32`): `wheel_surface` (4x8-bit codes).
- `pad[15..16]` (`@236..240`, `f32`): `clutch`, `steer_cmd`.
- `pad[17]` (`@244`, `u32`): `mirror_events` (rolling counter/mask so short taps aren't missed between Python polls).
- `pad[18]` (`@248`, `f32`): `target_heading_deg`.
- `pad[19]` (`@252`, `u32`): `schema_ver = 1`.

**Note on short pulses:** `check_left`/`check_right`/`check_rear` bits in `pad[0]` are 1-frame pulses. For reliable Python polling at 30–60 Hz, either latch them in `agent.h` for ~150 ms or increment a rolling byte counter in `pad[17]`.

### Overlay / `coach.h` / `renderer.c`
- Pass `gSigOut.packed_bits` (or a small cluster uniform) to the HUD shader for dashboard telltales: `dash_turn_left`, `dash_turn_right`, `dash_highbeam`, `dash_handbrake`, `dash_park`, `dash_battery`, `dash_check_engine`, `dash_stall`, `lamp_hazard`.
- When `gSigOut.wiper_pos > 0` or `washer_spray`, render a subtle windshield wiper arc in cockpit view.
- Feed `school.live_coach_hint(samples, curriculum)` (capped at 56 chars) into a dynamic text texture or extend `coach.h`'s `tips[]` strip (`600x64` px).

### Audio Recommendation (for the lead)
- **Relay tick/tock via gamepad haptics alone is NOT sufficient** for authentic driver training: Xbox/DualSense motors can't produce crisp 880/660 Hz relay clicks distinctly over road rumble, and keyboard/no-rumble users get zero feedback.
- **Recommended host audio trigger**: add a lightweight `SDL_OpenAudioDeviceStream` (or Linux host process watching `agent.bin` `pad[0]` transitions — simpler and zero DLL import changes!) that synthesizes:
  1. **Turn relay tick / tock**: triggered on `gSigOut.tick.has_event` (`880 Hz / 18 ms` gain `0.45` on ON edge, `660 Hz / 14 ms` gain `0.32` on OFF edge, fast 1 ms attack + exponential decay — sounds like a crisp electromechanical relay).
  2. **Stalk / switch click & cancel snap**: short bandpass noise/impulse (`15 ms` click).
  3. **Seatbelt/handbrake/lights-on chimes**: `SIG_EVT_CHIME_HANDBRAKE` / `SIG_EVT_CHIME_LIGHTS` (`1200 Hz` soft ding every 0.9–1.2 s).
  4. **Horn**: `IOID_HORN` already plays stock Open1560 horn audio; only synthesize dual-tone `410 Hz + 510 Hz` if replacing stock horn.
  5. **Wiper swoosh & starter crank**: optional filtered pink noise burst on `SIG_EVT_WIPER_SWEEP` and low chug during `SIG_IGN_START`.
- If running strictly through pad haptics + overlay as a temporary v0, `gSigOut.haptic` already provides subtle tactile clicks (`low=0.05/high=0.14`, `22 ms`) alongside blinking dash arrows — workable temporarily, but add host audio before calling driver-training UX complete.

## 5. `school.py` Usage & Open Questions

- `python3 school.py evaluate LOG.json --curriculum idp_city [--speed-limit 50] [--strict] [--json] [--verbose]`
- `python3 school.py live --curriculum idp_city --seconds 60 --out session.json` (read-only `mcb.Bridge(heartbeat=False)`)
- `python3 school.py curricula` / `python3 school.py schema`

### Open questions for lead
1. Confirm live steering/yaw signs with a quick left/right pad tap (`user-play-1.json` contradicts `BRIEF.md` comments).
2. Decide whether `driving.h` should start in warm mode (`sigInit`) or cold-start exam mode (`sigInitCold`) by default (maybe gated by a `agent.bin` flag or CLI switch).
3. Wire AI-map queries (`aiMap::Paths`, `aiVehicleMGR`, `aiTrafficLightSet`) for `lane_offset_m`, `speed_limit_kmh`, `lead_dist_m`, and `stop_sign_dist_m` so `school.py` leaves heuristic fallbacks behind.
4. Decide host audio path: in-DLL `SDL_AudioStream` vs external Python/C audio daemon tailing `agent.bin`.
5. Confirm whether `player0.cfg` binds `L3`/`R3` or `Back` on the user's physical controller before enabling any optional alias bindings.
