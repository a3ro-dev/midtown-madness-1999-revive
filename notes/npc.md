# NPC AI Recon, Runtime Overlay & Decision-Model Design

Target binary: **Open1560 build 104** (`remix/Open1560.exe`, image base `0x400000`, `.text` at `0x401000`, `/tmp/opencode/text.bin`).
All owned deliverables:
- [ai_overlay.h](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/ai_overlay.h) — freestanding 32-bit-friendly C lateral+longitudinal controller + save/restore helpers
- [npc.py](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/npc.py) — async, cached, safety-clamped tactical advisor for `http://127.0.0.1:9931/v1/systemone`
- [notes/npc_test.py](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/notes/npc_test.py) — host test suite (`gcc -O2 -Wall -Wextra -Werror`, `clang --target=i686-windows-msvc -ffreestanding`, Python safety/async/circuit-breaker/scenario tests)
- [notes/npc.md](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/notes/npc.md) — this report

Note: `~/Games/MidtownMadness/source/code/midtown/mmrace/` does not exist in Open1560; race AI lives in `mmai/` and race orchestration lives in `mmgame/`.

---

## 1. VERIFIED Facts (Source Headers + PDB + Map + Disassembly)

### 1.1 Global Pointers & Key Symbols (`remix/Open1560.map`, image base `0x400000`)

| Symbol | VA | Offset from `image` (`0x400000`) | Type / Purpose |
|---|---:|---:|---|
| `mmGameManager::Instance` | `0x0068dbc0` | `0x28dbc0` | `mmGameManager*` (matches `driving.h`) |
| `AIMAP` | `0x0068e460` | `0x28e460` | Static global `aiMap` object (NOT a pointer!) |
| `aiVehicleManager::FloatClock` | `0x008d8bd4` | `0x4d8bd4` | `float` clock scaled by `AIMAP.SpeedRacerCheat` |
| `aiVehicleManager::Instance` | `0x008d8bd8` | `0x4d8bd8` | `aiVehicleManager*` |
| `aiVehicleManager::SignalClock` | `0x008d8bdc` | `0x4d8bdc` | `int` blinker phase (`FloatClock * 16.0f`, verified `0x44cb72`) |
| `EnableCopSpeedBoost` | `0x008d8ba0` | `0x4d8ba0` | `bool` cheat/boost flag for police (`0x55e104`) |
| `??_7aiVehicleOpponent@@6B@` | `0x00615520` | `0x215520` | `aiVehicleOpponent` vtable |
| `??_7aiVehicleAmbient@@6B@` | `0x006155c4` | `0x2155c4` | `aiVehicleAmbient` vtable |
| `??_7aiVehiclePolice@@6B@` | `0x006153a0` | `0x2153a0` | `aiVehiclePolice` vtable |
| `??_7aiVehicleActive@@6B@` | `0x00615650` | `0x215650` | `aiVehicleActive` vtable |
| `??_7aiTrafficLightSet@@6B@` | `0x00615318` | `0x215318` | `aiTrafficLightSet` vtable |

Key AI functions in `remix/Open1560.map`:
- `aiMap::Update`: `0x004329b0`
- `aiPath::UpdateAmbients`: `0x004382e0`
- `aiTrafficLightSet::ctor`: `0x0043f820`, `Update`: `0x0043fb10`
- `aiVehiclePolice::Update`: `0x00440bf0`
- `aiPedestrian::Update`: `0x004437a0`
- `aiVehicleAmbient::ctor`: `0x00449170`, `Init`: `0x00449320`, `Update`: `0x004497f0`
- `aiVehicleInstance::Draw`: `0x0044b920`, `DrawGlow`: `0x0044c150`
- `aiVehicleManager::Update`: `0x0044cb50`
- `aiVehicleSpline::Update`: `0x00453ec0`
- `aiGoalRandomDrive::Update`: `0x004564b0`, `SolveVelocity`: `0x00456600`, `OkayToEnterIntersection`: `0x00456d90`, `AvoidCollision`: `0x004571b0`, `SolveLane`: `0x004581f0`, `ChangeLanes`: `0x004582e0`
- `aiGoalChase::Update`: `0x00459210`
- `aiGoalFollowWayPts::CalcSpeed`: `0x00461280`, `SolveTargetPoint`: `0x00461f20`, `Context`: `0x0055e690`, `Update`: `0x0055e820`
- `aiGoalAvoidPlayer::Update`: `0x004625a0`, `Context`: `0x004629e0`
- `aiGoalRegainRail::Update`: `0x00463160`
- `aiGoalCollision::Update`: `0x00463370`
- `aiVehicleOpponent::Update`: `0x00560a10`
- `mmGame::Update`: `0x00411e20`, `mmGameSingle::Update`: `0x004173a0`, `mmGameManager::Update`: `0x005cf320`

### 1.2 Exact Struct Layouts & Byte Offsets (`/tmp/opencode/pdb-types.txt`)

#### `aiMap` (`sizeof = 0xBC` / 188, global at `image + 0x28e460`)
| Offset | Field | Type |
|---:|---|---|
| `+0x20` (32) | `VehicleMgr` | `aiVehicleManager*` |
| `+0x24` (36) | `RaceData` | `aiRaceData*` |
| `+0x28` (40) | `Intersections` | `aiIntersection**` |
| `+0x2C` (44) | `NumIntersections` | `i16` |
| `+0x30` (48) | `Paths` | `aiPath**` |
| `+0x34` (52) | `NumPaths` | `i16` |
| `+0x38` (56) | `Ambients` | `aiVehicleAmbient*` (array, stride `0x138`) |
| `+0x3C` (60) | `NumAmbients` | `i16` |
| `+0x40` (64) | `pFirstAmbient` | `aiVehicleSpline*` |
| `+0x44` (68) | `PoliceForce` | `aiPoliceForce*` |
| `+0x48` (72) | `PoliceVehicles` | `aiVehiclePolice*` (array, stride `0x241C`) |
| `+0x4C` (76) | `NumPolice` | `i16` |
| `+0x5C` (92) | `Opponents` | `aiVehicleOpponent*` (array, stride `0x23BC`) |
| `+0x60` (96) | `NumOpponents` | `i16` |
| `+0x64` (100) | `Pedestrians` | `aiPedestrian*` |
| `+0x68` (104) | `NumPedestrians` | `i16` |
| `+0x70` (112) | `UpdateGroup` | `i16` (toggles `0 <-> 1` every `aiMap::Update`, `0x432cf8`) |
| `+0x74` (116) | `CameraPos` | `Vector3` |
| `+0x80` (128) | `PlayerCar` | `mmCar*` |
| `+0x94` (148) | `SpeedRacerCheat` | `float` (multiplies `dt` in ambient/signal updates) |
| `+0x98` (152) | `PlayerRoom` | `i16` |
| `+0x9C` (156) | `AmbientRoads` | `CArrayList*` (indexed by `PlayerRoom`) |
| `+0xA0` (160) | `PedRoads` | `CArrayList*` (indexed by `PlayerRoom`) |
| `+0xAC` (172) | `AlwaysGreen` | `b16` |
| `+0xAE` (174) | `AlwaysRed` | `b16` |

#### `aiVehicleManager` (`sizeof = 0x16628` / 91688, pointer at `image + 0x4d8bd8`)
- `+0x20` (32): `VehicleData[32]` (`sizeof(aiVehicleData) = 0xC0`)
- `+0x1820` (6176): `NumEntries` (`i32`)
- `+0x1824` (6180): `Attached[32]` (`aiVehicleActive**`, active physics-activated ambient cars)
- `+0x18A4` (6308): `ActiveVehicles[32]` (`sizeof(aiVehicleActive) = 0xA6C` / 2668; `VehicleIndex` on `aiVehicleInstance` is 1-based, confirmed in `0x44c25e` and `0x4633a2`: `mgr + 0xe38 + idx * 0xa6c`, because `0x18a4 - 0xa6c == 0xe38`)
- `+0x16624` (91684): `NumAttached` (`i16`)

#### NPC Vehicle Classes — **Key Architectural Difference**
1. **Race Opponents (`aiVehicleOpponent`, `sizeof = 0x23BC` / 9148)** — **YES, uses full `mmCar` + `mmCarSim` at the exact same offsets as the player!**
   - `opp + 0x14` (20): `mmCar Car` (`sizeof = 0x230C` / 8972)
   - `opp + 0x14 + 0x50` (`opp + 0x64` = 100): **`mmCarSim Sim`** — identical offsets to `driving.h`!
     - `Sim.ICS` = `sim + 80` (`asLinearCS::Matrix` = `sim + 112`, `ICS.World` = `sim + 160`, `World.m2` = `sim + 184`, `World.m3` = `sim + 196`, `LinearVelocity` = `sim + 284`, `AngularVelocity` = `sim + 296`)
     - `Sim.Engine.Throttle` = `sim + 5852` (`5760 + 92`, confirmed `aiGoalFollowWayPts::Update` `0x55e860`: `[car + 0x172c]`)
     - `Sim.Brakes` = `sim + 6148` (confirmed `0x55e852`: `[car + 0x1854]`)
     - `Sim.HandBrake` = `sim + 6152`
     - `Sim.Steering` = `sim + 6156` (confirmed `0x55e845`: `[car + 0x185c]`)
     - `Sim.Realism` = `sim + 6128` (`float*`!)
     - `Sim.Speed` = `sim + 6192`, `Sim.CurrentDamage` = `sim + 6272`, `Sim.MaxDamageScaled` = `sim + 6292`
   - `opp + 0x2320` (8992): `aiRailSet RailSet` (`sizeof = 0x80`)
   - `opp + 0x23A0` (9120): `aiGoalFollowWayPts* WayPts`
   - `opp + 0x23A4` (9124): `aiGoalBackup* BackupGoal`
   - `opp + 0x23A8` (9128): `aiGoalStop* StopGoal`
   - `opp + 0x23AC` (9132): `IsFinished` (`i16`), `+0x23AE`: `IsStopped`, `+0x23B0`: `IsBackup`, `+0x23B2`: `IsSemi`
   - Self-pointer sanity check (same pattern as player in `driving.h`): `PTR(sim, 5884 + 32) == sim && PTR(sim, 5760 + 116) == sim`.

2. **Police (`aiVehiclePolice`, `sizeof = 0x241C` / 9244)** — **YES, also embeds full `mmCar`!**
   - Inherits `aiVehicleSpline` (`0xD8` = 216 bytes)
   - `cop + 0xD8` (216): `mmCar Car` → **`mmCarSim* sim = cop + 216 + 80 = cop + 296` (`0x128`)**
   - `cop + 0x23E4` (9188): `mmCar* TargetCar`, `+0x23EC`: `ChaseGoal`, `+0x23F0`: `BackupGoal`, `+0x23F4`: `StopGoal`, `+0x23F8`: `RandomDriveGoal`

3. **Ambient Street Traffic (`aiVehicleAmbient`, `sizeof = 0x138` / 312)** — **NO `mmCarSim`!**
   - Inherits `aiVehicleSpline` (`sizeof = 0xD8` / 216):
     - `+0x14` (20): `aiRailSet RailSet` (`CurLane` `+0x2C`, `NextLane` `+0x2E`, `TargetLane` `+0x30`, `RailType` `+0x34`, `NextLink` `+0x38`, `CurLink` `+0x3C`, `CurAccelFactor` `+0x44`, `TargetVelocity` `+0x4C` = **`amb + 0x60` (96)**, `EnterInt` `+0x10`, `RoadDist` `+0x14`, `SeparationDist` `+0x58`)
     - `+0xB4` (180): `aiVehicleInstance* Inst` (`+0x1C` = `Random`, **`+0x1E` (30) = `Indicators`**)
     - `+0xB8` (184): `Matrix34* Matrix` (world transform!)
     - `+0xC2` (194): `i16 State` (verified via jump table `0x44997c`: `2` = `RandomDrive`, `6` = `Collision`, `7` = `RegainRail`, `8` = `AvoidPlayer`, `10` = skip goal)
     - `+0xC4` (196): `i16 LastState`, `+0xC6`: `TotReactTicks`, `+0xC8`: `CurReactTicks`
     - `+0xCC` (204): `float CurSpeed` (m/s), `+0xD0`: `float OOTurnDist`, `+0xD4`: `float TireRotation`
   - Goal pointers inside `gapD8` (verified in `aiVehicleAmbient::Init` `0x449654..0x4496ec` via constructor sizes & vtables):
     - `+0xD8` (216): `aiGoalCollision*` (`0x10` bytes)
     - `+0xDC` (220): `aiGoalRandomDrive*` (`0x14` bytes)
     - `+0xE0` (224): `aiGoalRegainRail*` (`0x28` bytes)
     - `+0xE4` (228): `aiGoalAvoidPlayer*` (`0x1C` bytes)
   - Only when struck does `aiVehicleManager` attach an `aiVehicleActive` (`sizeof = 0xA6C`, max 32) with `ICS` (`+0x268` / 616) and four `mmWheelCheap` (`+1148, 1528, 1908, 2288`).

#### Road Graph, Waypoints & Traffic Lights
- **`aiPath` (`sizeof = 0x104` / 260)**:
  - `+0x00`: `OncomingPath`, `+0x0C` (12): `VertexCount`, `+0x0E` (14): `Id`, `+0x10` (16): `NumLanes`, `+0x14` (20): `IntersectionType` (`0`=STOP, `1`=TRAFFIC_LIGHT, `2`=YIELD, `3`=CONTINUE)
  - `+0x28` (40): `RoadLength`, `+0x2C` (44): `SpeedLimit`
  - `+0x58` (88): `Sink` (`aiIntersection*`), `+0x5C` (92): `Source` (`aiIntersection*`)
  - `+0x60` (96): `LaneVertices` (`Vector3*`), `+0x64` (100): `CenterVerts` (`Vector3*`), `+0x68`: `VertXDirs`, `+0x6C`: `Normals`, `+0x70`: `VertZDirs`, `+0x74`: `SubSectionDirs`, `+0x78`: `Boundaries`, `+0x7C`: `LBoundaries`
  - `+0x80` (128): `StopLightPos[2]` (`Vector3[2]`)
  - `+0x98` (152): `NumVehicles[4]` (`i16[4]`), `+0xA0` (160): `Splines[4]`, `+0xB0` (176): `Vehicles[4]`
  - `+0xC4` (196): `LaneWidths[5]`, `+0xD8` (216): `LaneLengths[10]`
  - `+0x100` (256): `AlwaysGo` (`b16`), `+0x102` (258): `AlwaysStop` (`b16`)
- **`aiIntersection` (`sizeof = 0x2C` / 44)**:
  - `+0x00`: `SinkPaths` (`aiPath**`), `+0x04`: `NumSinkPaths` (`i16`), `+0x08`: `SourcePaths` (`aiPath**`), `+0x0C`: `NumSourcePaths` (`i16`), `+0x1C` (28): `TrafficLights` (`aiTrafficLightSet*`), `+0x20` (32): `Pos` (`Vector3`)
- **`aiTrafficLightSet` (`sizeof = 0x38` / 56, verified in `0x43f820` & `0x43fb10`)**:
  - `+0x20` (32): `aiTrafficLightInstance** Lights` (each light's state is `i16` at **`light + 0x30`**: `1` = Red, `2` = Yellow, `3` = Green!)
  - `+0x24` (36): `aiIntersection* Intersection`
  - `+0x2A` (42): `i16 CurLightIdx` (active green/yellow phase index)
  - `+0x2C` (44): `i16 NumLights`
  - `+0x30` (48): `float CycleDuration` (yellow starts when `Timer >= CycleDuration - 4.0f`, float constant `0x615354 = 4.0f`)
  - `+0x34` (52): `float Timer`
- **Opponent Route (`aiGoalFollowWayPts`, `sizeof = 0x18C` / 396)**:
  - `+0x7C` (124): `TargetPt` (`Vector3`), `+0x88` (136): `WayPtIds` (`i16*` intersection IDs), `+0x98`: `NumWayPts`, `+0x9A`: `WayPtIdx`
  - `+0xB0` (176): `Brakes`, `+0xB4` (180): `Throttle`, `+0xB8` (184): `Steering`, `+0xC8` (200): `MaxThrottle`

#### Turn Indicators (`aiVehicleInstance::Indicators` at `inst + 0x1E`, verified `0x44bad0..0x44bb38`, `0x456a78`, `0x45877f`)
- Bit `0x01` (value `1`): left turn signal (variant/part 4 in `aiVehicleInstance::Draw`), blinks when `((inst->Random + SignalClock) & 8) != 0`.
- Bit `0x02` (value `2`): right turn signal (variant/part 5), written when `TargetLane > CurLane` in `ChangeLanes` or `SolveTurnType == 0`.
- Value `3`: both bits (hazard flashers).

### 1.3 Stock AI Weaknesses & Built-In Cheating Found
- `aiGoalFollowWayPts::Update` (`aiGoalFollowWayPts.cpp:155-167`): sets **`*Car->Sim.Realism = 0.0f`** and multiplies **`Car->Sim.ICS.AngularMomentum *= 0.1f`** whenever not colliding with the player and `|angle| < 0.1 rad` — unnatural rail-like grip!
- `aiGoalFollowWayPts::Update` uses naive single-point bearing steering (`clamp(atan2(target_dir · m0, target_dir · -m2), -1, 1)`) with no Stanley cross-track correction, no curvature-derived braking envelope, no IDM car-following, and no mistake/skill model.
- `aiMap::Update` alternates `UpdateGroup` `0`/`1`, so stock opponents only update steering/throttle/brake every **other** frame.
- `aiVehicleAmbient` runs on fixed `aiRailSet` splines (`CurSpeed`/`TargetVelocity`), has no IDM car-following (uses coarse `DistanceToVehicle` + `d^2 / (2*d)` braking at `0x456796`), no district style variation, and reactive player avoidance triggers only inside `625.0 m^2` (25 m, `0x615840`).
- `EnableCopSpeedBoost` (`0x8d8ba0`) exists in `aiGoalChase` for police catch-up boosting.

### 1.4 **CRITICAL Sign Convention Correction** (`mmCarSim::Steering`)
Verified on **11/11 turning samples** in `/tmp/opencode/user-play-1.json` AND matches `aiGoalFollowWayPts.cpp:149`:
- In Open1560 right-handed XZ world (`+Y` up, `-Z` forward/north, `m0 = cross(forward, up) = (-fz, fx)` = **RIGHT**):
  - **`mmCarSim::Steering > 0`** → **`yaw_rate = AngularVelocity.y < 0`** → `heading_deg` (`atan2(fx, fz)`) decreases (e.g. `-90.37° -> -92.03°`, moving `-X -> -Z` = clockwise from above = **RIGHT turn**).
  - **`mmCarSim::Steering < 0`** → **`yaw_rate > 0`** → **LEFT turn**.
- `notes/BRIEF.md` and `mcb.py` line 325 stated `+ = left` — that is inverted relative to `mmCarSim::Steering` in live telemetry (likely a leftover from SDL axis assumption). `ai_overlay.h` strictly uses `+ = right` (matching live `mmCarSim::Steering` and `aiGoalFollowWayPts.cpp:149`).

### 1.5 Local Decision Model Probe (`http://127.0.0.1:9931`)
- Process observed at session start (PID `68792`, later cleanly exited at `server.log` `65.06.752` — NOT touched by us):
  - `/home/a3ro-dev/Games/MidtownMadness/inference/serve-d3.sh`
  - `./usr/bin/llama-server -m vllm-d3-edge-Q8_0.gguf --host 127.0.0.1 --port 9931 -t 8 -c 4096 -b 4096 -ub 4096 --parallel 1 --no-webui`
  - Model: `vllm-d3-edge-Q8_0.gguf` (748M params, Q8_0, CPU backend, `output_modalities: ["decisions"]`, `output_tokens: 0`).
- Endpoints verified: `GET /health` → `200 {"status":"ok"}`, `GET /v1/models` → `200`, `POST /v1/systemone` → `200`, `GET /`, `/docs`, `/openapi.json` → `404`.
- **Measured Latency Scaling (CPU, `-t 8 --parallel 1`, HTTP keep-alive)**:
  | Prompt | Input Tokens | Latency (t1 / t2) | ~ms / tok | Output Summary |
  |---|---:|---:|---:|---|
  | `tiny_1q_text` | 119 | 234.9 / 245.5 ms | 2.02 | `yield` (conf 0.36) |
  | `red_light_check` | 127 | 266.2 / 271.1 ms | 2.12 | **`go` (conf 0.04) ⚠️** |
  | `short_1q_json` | 145 | 297.4 / 297.6 ms | 2.05 | `assertive` (conf 0.18) |
  | `district_style` (2Q) | 228 | 482.7 / 476.5 ms | 2.10 | `pace=1.15` (0.16), `courtesy=0.76` (0.39) |
  | `short_2q_json` (2Q) | 274 | 572.0 / 575.8 ms | 2.09 | **`pass_r` (0.17) while `clear_l=1, clear_r=0` ⚠️** |
  | `race_rival_overtake` (2Q) | 456 | 925.0 ms | 2.03 | `follow_slipstream` (0.06); `pass_r` 0.106 > `pass_l` 0.094 |
  | `traffic_intersection` (2Q) | 473 | 973.6 ms | 2.06 | `cruise_lane` (0.22); `stop_at_light` only 0.087 |
- **Takeaway**: Latency scales strictly linearly at **~2.05 ms / input token** even with LCP slot reuse (`f_sim_best = 0.71`). Moreover, this 748M decision model **failed both hard safety checks** (red light → `"go"`, blocked right lane → `"pass_r"`). Therefore, `vllm-d3-edge` MUST be restricted to **async, cached, confidence-gated soft tactical biases** behind hard deterministic C safety rules.

---

## 2. UNVERIFIED Hypotheses (Require Live In-Game Verification)

1. **Exact visual Left vs Right blinker mesh mapping**: `ChangeLanes` sets `Indicators = 2` for `TargetLane > CurLane` and `1` otherwise; `Draw` renders part `4` for bit `1` and part `5` for bit `2`. Confirm visually in Chicago traffic that `1` = driver's left, `2` = driver's right.
2. **Exact lane numbering order (0 = innermost/leftmost?)**: Consistent with `ChangeLanes` above, but should be confirmed on a 2-lane and 3-lane `aiPath` in live memory.
3. **Writing `aiVehicleAmbient::CurSpeed` vs `RailSet.TargetVelocity` inside `present()`**: `aiPath::UpdateAmbients` runs during `aiMap::Update` in the game loop, while `SDL_GL_SwapWindow` (`present()`) runs after rendering. Overwriting `CurSpeed` / `TargetVelocity` / `Indicators` in `present()` should hold until the next `UpdateGroup` tick, **or** may cause 1-frame fighting with `aiGoalRandomDrive::SolveVelocity` unless hooked right after `aiMap::Update` (or patched via `aiMap` vtable / `UpdateGroup` detour).
4. **Writing `mmCarSim::Steering/Throttle/Brakes` on `aiVehicleOpponent` in `present()`**: Because `aiGoalFollowWayPts::Update` writes those 3 fields every other frame, overriding in `present()` will be overwritten on opponent update ticks unless applied right after `aiGoalFollowWayPts::Update` (e.g. a trampoline or post-call hook in `aiMap::Update`'s loop at `0x432bef`).
5. **Stopping/re-steering ambient cars completely off-rail**: Ambient cars do NOT run `mmCarSim` until collided with (`aiVehicleActive`). Smooth lateral lane changes / pulling right to yield to the player require either writing `aiRailSet::TargetLane` (`amb + 20 + 48 = amb + 68`) + `aiVehicleSpline::State` (`amb + 0xC2`), or offsetting `Matrix` after spline solve — **not** writing `mmCarSim`!
6. **Live steady-state D3 benchmark**: `npc.py bench --runs 6` could not be re-run after PID `68792` exited cleanly (observed `ConnectionRefusedError` on port 9931). The per-token latencies above were measured live directly against PID `68792` earlier in the same session.
7. **Whether `mmCarSim::Realism` pointer is safe to set to `1.0f`**: Setting `*Realism = 1.0f` disables the stock opponent grip cheat; verify opponent stability on tight corners with our `ai_overlay.h` braking envelope.

---

## 3. Runtime Overlay Architecture & Verification

- **Two-layer split**:
  1. **Hard real-time C layer ([ai_overlay.h](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/ai_overlay.h))**:
     - Hybrid **Stanley + Pure Pursuit** lateral steering + yaw-rate damping + steering rate limit.
     - **IDM** car-following (`a = a_max * (1 - (v/v0)^4 - (s*/s)^2)`) + virtual stop-line barrier for red/yellow/stop-sign/crosswalk.
     - Curvature-preview corner braking (`v_entry = sqrt(v_apex^2 + 2*a_brake*d)`), apex-biased racing line, strictly-clear overtake/defend checks, skill spread + human mistake model, **no rubber-band boost**.
     - `aioApplyToCarSim` / `aioRestoreCarSim` and `aioApplyToAmbient` / `aioRestoreAmbient` for clean takeover/restore.
  2. **Async tactical Python layer ([npc.py](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/npc.py))**:
     - Single background worker thread, HTTP keep-alive, bounded newest-wins priority queue (incidents & player-adjacent rivals first).
     - Strict timeout (`0.8s`), circuit breaker (opens after 3 failures for 5s), TTL caching (4s per NPC, 25s per district), compact 1-question prompts (~120–150 tokens → ~240–300 ms).
     - Confidence gating (`min_confidence=0.25`) and hard `enforce_safety()` re-run on **every** read (even cache hits) against the live observation.

### Verification Run Results
- `python3 notes/npc_test.py` → **`ALL TESTS PASSED`**:
  - `ai_overlay.h`: 6/6 suites passed under `gcc -O2 -Wall -Wextra -Werror` (math helpers, steering sign + closed-loop lane settle, red-light hard stop under adversarial tactics, IDM car-following + busy crosswalk full stop, race curve braking + overtake side selection + no rubber-band, traffic yield + save/restore for both `mmCarSim` and `aiVehicleAmbient`).
  - `ai_overlay.h`: `clang --target=i686-windows-msvc -Os -ffreestanding -fno-stack-protector -Wall -Wextra` **PASSED**.
  - `npc.py`: safety clamps (red light, occupied lane, blocked incident), confidence gating, async non-blocking cache (`request_and_get` < 20 ms against 180 ms stub server), circuit breaker on dead port, and 10 offline scenarios **PASSED**.
- Offline scenario matrix saved to `/tmp/opencode/npc_decisions_offline.json` (10/10 cases, all `no_rubber_band=1`).

---

## 4. Consumer Wire Format (for DLL or `mcb.py`)

`npc.py` outputs compact dicts (`Tactics.to_c_dict()`), ready for JSON-over-HTTP or a small shared page (`remix/npc.bin`):
```json
{
  "id": "race_overtake_left", "role": "race", "tactic": "overtake_left",
  "aggression": 0.79, "courtesy": 0.15, "speed_scale": 1.0,
  "overtake_bias": -1.0, "defend_bias": 0.3, "yellow_commit": 0.8,
  "lane_pref": 0, "yield_to_player": 0, "emergency_stop": 0,
  "skill": 0.85, "mistake_rate": 0.375, "no_rubber_band": 1,
  "src": "fallback", "conf": 0.0, "ms": 0.0, "clamped": 0
}
```
Recommended `remix/npc.bin` layout (mirroring `agent.h` seqlock pattern): `seq (u32), magic "NPC1", count (u32), districtStyle (AioTactics), entries[16]` (fixed slots keyed by `npc_id`/slot index for opponents + nearest traffic). `mcb.py` can also import `NpcTacticsEngine` directly and expose `/npc/state` on port 9932.

---

## 5. Step-by-Step Integration Plan for the Lead

1. **Read-only enumeration smoke test in `renderer.c` / `driving.h`**:
   - Compute `Byte *aimap = image + 0x28e460;` after the existing build-ID check (`0x69e5f91d`).
   - Log `NumOpponents = *(short*)(aimap+0x60)`, `NumAmbients = *(short*)(aimap+0x3c)`, `NumPolice = *(short*)(aimap+0x4c)`, `NumPaths = *(short*)(aimap+0x34)`, `NumIntersections = *(short*)(aimap+0x2c)`.
   - Verify opponent `mmCarSim* sim = (Byte*)opp_arr + i*0x23bc + 0x64` passes `PTR(sim, 5884+32)==sim && PTR(sim, 5760+116)==sim`.
2. **Verify signs & indicators live** (resolves Hypotheses #1, #2):
   - Toggle `Inst->Indicators` (`1` vs `2`) on one nearby ambient car and visually confirm left vs right blinker.
   - Log opponent `Steering`, `yaw_rate`, and `WayPts->TargetPt` for 5 seconds of racing.
3. **Hook timing** (resolves Hypotheses #3, #4):
   - Start with a safe post-update hook or vtable/call-site patch right after `aiMap::Update` (`0x4329b0`), gated behind a toggle flag so `aioRestoreCarSim` / `aioRestoreAmbient` immediately returns control to stock AI.
4. **Wire `ai_overlay.h` for Race Opponents first** (lowest risk, shares `mmCarSim`):
   - Build `AioPathPt[]` from `aiPath::CenterVerts` / `LaneVertices` along `WayPts` next 2–3 links (`aiGoalFollowWayPts::WayPtIds`).
   - Populate `AioObstacle[]` from player `mmCarSim` + other opponents + active nearby ambients.
   - Call `aioStep(..., AIO_MODE_RACE, ...)` and `aioApplyToCarSim(sim, &st, &cmd)`.
   - Optionally remove stock grip cheat (`*Realism = 1.0f`) once cornering tuning feels solid.
5. **Wire `ai_overlay.h` for Ambient Traffic**:
   - Read upcoming `aiIntersection->TrafficLights` (`light + 0x30`: `1`=red, `2`=yellow, `3`=green) and `StopLightPos[0]` distance.
   - Call `aioStep(..., AIO_MODE_TRAFFIC, ...)`, apply `aioApplyToAmbient`, and trigger stock `aiRailSet::TargetLane` (`amb + 0x44`) changes for passing stopped obstacles / yielding to the player.
6. **Connect `npc.py` (optional live D3 enrichment)**:
   - Launch `serve-d3.sh` (only when desired; game runs smoothly on `npc.py` deterministic fallback when port 9931 is stopped).
   - Run `NpcTacticsEngine` in `mcb.py` (or a sidecar) writing `remix/npc.bin` at 5–10 Hz while keeping `ai_overlay.h` at full sim frame rate.
