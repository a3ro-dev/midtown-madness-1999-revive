# Open1560 RE Findings (Supplemental) + CUDA Audit & NPC Director Integration

Target binary: **Open1560 build 104** (`~/Games/MidtownMadness/remix/Open1560.exe`, image base `0x400000`, `.text` at `0x401000` dumped in `/tmp/opencode/text.bin`).

Cross-references (not duplicated here):
- Cockpit / `mmDashView` / `mmPlayer` / `mmViewCS` / `MMSTATE` view flags: [notes/cockpit.md](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/notes/cockpit.md)
- `AIMAP` / `aiVehicle*` / `aiTrafficLightSet` / `aiGoalFollowWayPts` / steering sign (`mmCarSim::Steering > 0` = RIGHT) / `ai_overlay.h` / `npc.py`: [notes/npc.md](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/notes/npc.md)

This report documents the **verified gaps filled**: `mmCarSim::DrivetrainType`, vehicle lighting/brake/reverse/headlight/siren disassembly, `MMSTATE` weather/time-of-day enums, `aiMap::Init` array stride proofs, CUDA backend audit on disk, D3 latency benchmarks, and `npc_bridge.h` + `npc_director.py` integration instructions.

---

## 1. Verified `mmCarSim::DrivetrainType` (`+0x868` = `2152`)

Verified against **PDB** (`tid=0x1B16`), **disassembly** of `mmCarSim::ConfigureDrivetrain` (`0x465020..0x46529d`), and **`/tmp/opencode/cars.json`**:

| Offset | Field | Type | Values |
|---:|---|---|---|
| `+0x868` (`2152`) | `DrivetrainType` | `i32` | `0` = **RWD**, `1` = **FWD**, `2` = **AWD / 4WD** |
| `+0x86C` (`2156`) | `RealDrivetrainType` | `i32` | Runtime copy written at `0x4651b7` / `0x465295` |

Disassembly proof (`0x465025..0x46529d`, `esi = this`):
- `case 0` (`0x4651c1`): `DriveTrain1` (`+0x870`) → `FrontLeft` (`+0x948`), `DriveTrain2` (`+0x8b8`) → `FrontRight` (`+0xbb0`), `DriveTrain3` (`+0x900`) → `BackLeft` (`+0xe18`) & `BackRight` (`+0x1080`). Calls `mmDrivetrain::AddWheel` (`0x475910`) and sets **`wheel.Flags |= 4`** on **`BackLeft` (`+0xea8`) and `BackRight` (`+0x1110`)** → **RWD**.
- `case 1` (`0x4650e4`): `DriveTrain3` (`+0x900`) → `FrontLeft` & `FrontRight`; sets **`wheel.Flags |= 4`** on **`FrontLeft` (`+0x9d8`) and `FrontRight` (`+0xc40`)** → **FWD**.
- `case 2` (`0x465042`): `DriveTrain3` (`+0x900`) → all 4 wheels; sets **`wheel.Flags |= 4`** on **all 4 wheels** → **AWD / 4WD**.

Cross-check against `/tmp/opencode/cars.json`:
- `0.0` (RWD): `VPBULLET`, `VPBUS`, `VPCOP`, `VPFORD`, `VPMUSTANG99`, `VPPANOZ`, `VPPANOZGT`, `VPSEMI` (plus `_OPP` variants).
- `1.0` (FWD): `VPBUG`, `VPCADDIE` (plus `_OPP` variants).
- `None` (default `0` = RWD in `mmCarSim`): `VPCOP_COP`, `VPFER`, `VPMTRUCK`.
- Note: `mmCarSim` total size is `0x1FAC` (`8108` bytes), `mmWheel` stride is `0x268` (`616` bytes), `Radius` at `wheel + 424` (`0x1A8`), `SteeringRatio` at `wheel + 40` (`0x28`), `Suspension` at `wheel + 472` (`0x1D8`), `OnGround` at `wheel + 496` (`0x1F0`), `LatSlipPercent`/`LongSlipPercent` at `wheel + 528`/`532` (`0x210`/`0x214`).

---

## 2. Verified Vehicle Lights, Brake Lights, Reverse Lights, Horn & Sirens

### 2.1 Player / Opponent / Police Cars (`mmCarModel::Draw` `0x4698e0..0x469b62` & `DrawGlow` `0x46a080..0x46a108`)
- **Brake lights (`mmCarModel::Draw` `0x469901..0x46993a`, `0x469982..0x4699be`)**:
  - Reads `CarSim->Brakes` at **`sim + 0x1804` (`6148`)** and compares against `.rdata` `0x615be0` = **`0.1f`**.
  - If `Brakes > 0.1f` and `*(int*)(sim + 0x17c0) == 0`, draws bright taillight mesh variant (`0x8d8f1c` and `0x8d9084`) via `agiMeshSet::Draw` (`0x5463b0`).
  - Otherwise, if global `0x8f0ee8 != 0`, draws dimmed taillight (`0xff808080`) via `0x546eb0`.
  - **Note:** `sim + 0x17c0` (`6080`) = `mmTransmission::InPark`! Park suppresses brake/reverse light draw (`0x469917`, `0x469955`, `0x469998`).
- **Reverse lights (`mmCarModel::Draw` `0x46993f..0x469980`)**:
  - Calls `0x467f40` on `sim + 0x16fc` (`5884` = `mmTransmission`); if return == `-1` (Reverse) and `InPark == 0`, draws reverse-light mesh at `0x8d9070`.
- **Headlight glow (`mmCarModel::DrawGlow` `0x46a080..0x46a108`)**:
  - Checks `CarSim->PlayerCarAudio` (`sim + 0x1f14` = `7956`). For player car, skips drawing exterior glow mesh when (`MMSTATE.CameraIndex == 1` OR `MMSTATE.DashView != 0`) AND `!MMSTATE.XcamView` AND `!IsPlayerAutoCam` (`0x68e958`).
  - Otherwise transforms by `CarSim->ICS.World` (`sim + 0x248`? Note: `mmCarModel::DrawGlow` copies 12 dwords = `Matrix34` from `sim + 0x248` — wait, `0x248` is inside `mmCarSim::LCS` (`+504`)! Check exact `ICS.World` offset `sim + 160` vs `LCS` `+0x248` if reading for rendering; `0x46a0da` literally reads `edx + 0x248` where `edx = model->CarSim`).
- **Horn (`mmCarSim::PlayHorn` `0x4643a0`, `StopHorn` `0x464410`)**:
  - `HornPlaying` flag is `i32` at **`sim + 0x1f0c` (`7948`)** (`0` or `1`).
- **Siren (`mmCar::StartSiren` `0x564750`, `StopSiren` `0x564770`)**:
  - Toggles **`CAR_FLAG_SIREN_ON` (`0x4`)** in `mmCar.Model.CarFlags` at **`car + 0x2018`** (`0x1ffc + 0x1c`).
  - Calls `StartSiren`/`StopSiren` on `*(car + 0x1f64)` (`sim + 0x1f14` = `PlayerCarAudio` — player cop car audio; AI police cars use `aiVehiclePolice::SetMainSirenLoop` at `0x4416d0`).
  - Police pursuit state: `aiVehiclePolice::InPersuit` (`0x4411f0`) returns `1` iff **`*(i16*)(pol + 0xc2) NOT IN {0, 1, 2}`** (`aiVehicleSpline::State`).

### 2.2 Ambient Traffic Lights (`aiVehicleAmbient::Update` `0x44992f..0x44996b` & `aiVehicleInstance::Draw` `0x44ba5b..0x44bb3d`)
- **Headlight cone (night only)**: `aiVehicleAmbient::Update` (`0x44992f`) checks `MMSTATE.TimeOfDay == 3` (`0x6d48c0`) and calls `agiDeclareCone` (`0x4ea980`) with cone length `50.0f` (`0x42480000`) and angle/intensity `0.7f` (`0x3f333333`).
- **Brake lights**: `aiVehicleInstance::Draw` (`0x44ba5b..0x44bad5`) reads `spline = *(inst + 0x14)`:
  - Bright red taillight (slot `3`, `0x5463b0`) when **`RailSet.CurAccelFactor` (`spline + 0x58`) < `0.0f`** (`0x615608`) OR **`CurSpeed` (`spline + 0xcc`) == `0.0f`**.
  - Dimmed taillight (`0xff808080`, `0x546eb0`) otherwise if global `0x8f0ee8 != 0`.
- **Turn indicators**: `aiVehicleInstance::Indicators` (`inst + 0x1e`, `i16`):
  - Bit `0x01` draws slot `4`, bit `0x02` draws slot `5`, blinking when `((inst->Random [0x1c] + SignalClock [0x8d8bdc]) & 8) != 0`.
  - Written by `aiGoalRandomDrive::SolveVelocity` (`0x456a66..0x456a9b`): `SolveTurnType == 0` → `2`, `== 1` → `1`. (Visual left/right mapping remains **UNVERIFIED** live — noted in `npc.md` §2.1.)

---

## 3. Verified `MMSTATE` Weather & Time-of-Day Enums (`image + 0x2d4858`)

Verified across **PDB** (`mmStatePack`, `sizeof=0x2F8`), **`mmcityinfo/state.h`**, **`mmStatePack::SetDefaults`** (`0x56b250`), **`.rdata` UI string table** (file offset `0x22786c`), and **`.text` references** (`0x410ba0`, `0x4283a0`, `0x44992f`):

| Field | Offset from `MMSTATE` | Offset from `image` | VA | Type | Default (`SetDefaults`) | Verified Values |
|---|---:|---:|---:|---|---:|---|
| `Weather` | `+0x64` (`100`) | `+0x2d48bc` | `0x6d48bc` | `i32` | `0` | `0` = Sun (`"Sunny"`), `1` = Fog (`"Cloudy"`), `2` = Rain (`"Raining"`), `3` = Snow (`"Snowing"`) |
| `TimeOfDay` | `+0x68` (`104`) | `+0x2d48c0` | `0x6d48c0` | `i32` | `1` | `0` = Morning, `1` = Noon, `2` = Sunset, `3` = Night |
| `GameState` | `+0x114` (`276`) | `+0x2d496c` | `0x6d496c` | `i32` | `0` | `-1` = Running, `0` = Menus, `1` = Drive |
| `DashView` | `+0x2e3` (`739`) | `+0x2d4b3b` | `0x6d4b3b` | `bool` | `0` | `0` = off, `1` = active |

Exact `.rdata` UI string sequence (`Open1560.exe` file offset `0x22786c`):
`"Morning\0Noon\0\0\0\0Sunset\0\0Night\0\0\0Sunny\0\0\0Cloudy\0\0Raining\0Snowing\0"` — exact 1:1 match with `0,1,2,3` (note UI displays `"Cloudy"` for `mmWeather::Fog = 1`).

---

## 4. `aiMap::Init` Array Strides & `aiPath` Verification

Disassembly proofs in `aiMap::Init` (`0x4309a0..0x431c50`) and `aiMap::Opponent` (`0x55f6d0`) / `aiMap::Police` (`0x55f750`):
- **`AIMAP.Ambients`** (`+0x38`), count `i16` `+0x3c`: allocated with `imul ecx, ecx, 0x138` (`312` B), iterated with `add eax, 0x138` (`0x431ad7`, `0x431b05`, `0x431c43`).
- **`AIMAP.Opponents`** (`+0x5c`), count `i16` `+0x60`: `push 0x23bc` (`9148` B, `0x431718`), `imul eax, edx, 0x23bc` (`0x55f6e2`).
- **`AIMAP.PoliceVehicles`** (`+0x48`), count `i16` `+0x4c`: `push 0x241c` (`9244` B, `0x4318c7`), `imul eax, edx, 0x241c` (`0x55f762`).
- **`aiPath`** (`sizeof = 0x104`): `VertexCount` `+0x0c` (`12`), `Id` `+0x0e` (`14`), `NumLanes` `+0x10` (`16`), `SpeedLimit` `+0x2c` (`44`, verified in `SolveVelocity` `0x456801`).

---

## 5. CUDA Backend & Live D3 (`vllm-d3-edge-Q8_0.gguf`) Audit

Read-only inspection of `~/Games/MidtownMadness/inference/` and system libraries:
- **GPU**: `NVIDIA GeForce RTX 4050 Laptop GPU`, driver `620.85.02`, **`6141 MiB` total / `2283 MiB` free VRAM** at check time.
- **`libggml-cuda.so`** (`177,918,280` B, Nov 22) `ldd` result:
  - `libcuda.so.1 => /usr/lib/libcuda.so.1` (**FOUND** — driver installed)
  - `libggml-base.so.1 => not found` (present in `inference/usr/lib/`, resolved via `LD_LIBRARY_PATH`)
  - **`libcudart.so.13 => not found`**
  - **`libcublas.so.13 => not found`**
  - **`libcublasLt.so.13 => not found`**
  - **`libnccl.so.2 => not found`**
- **Disk search** across `/usr`, `/opt`, `/home/a3ro-dev/.local`, `/var/lib/ollama`, `/home/a3ro-dev` (depth 4), and `pacman -Qs 'cuda|cublas|nvidia'`: **zero CUDA 13 runtime, cuBLAS, or NCCL libraries exist on disk.** Only `nvidia-utils` / `lib32-nvidia-utils` driver packages are installed. No `libggml-vulkan.so` is shipped in `inference/usr/lib/ggml/`.
- **Recommendation**: **Keep D3 on CPU (`libggml-cpu-haswell.so`, `-t 8 --parallel 1`) for now.** Even though the 806 MB Q8_0 model would fit inside 2.28 GiB free VRAM with small context, running CUDA requires installing CUDA 13 runtime + cuBLAS + NCCL packages (not currently present). On CPU, compact prompts (`<= 160` tokens) achieve ~3.7 Hz, which matches our async 2–5 Hz director design with zero GPU contention against Zink/Vulkan rendering & ray-traced `lighting`.

### D3 Endpoint Status & Latency
- Earlier in this session, PID `68792` (`./usr/bin/llama-server -m vllm-d3-edge-Q8_0.gguf --host 127.0.0.1 --port 9931 -t 8 -c 4096 -b 4096 -ub 4096 --parallel 1 --no-webui`) **exited cleanly** (`server.log`: `65.06.752.785 I srv operator(): cleaning up before exit...`). Per hard constraints, we did **not** start, kill, or restart it.
- Therefore, live `npc_director.py --bench` currently reports port 9931 unreachable (`ConnectionRefusedError`) — **re-run `python3 npc_director.py --bench --samples 6` after starting `~/Games/MidtownMadness/inference/serve-d3.sh` to collect live decision outputs.**
- **Historical actual latencies parsed from `~/Games/MidtownMadness/inference/server.log`** (`n=27` completed tasks from PID `68792` before exit):
  - All tasks (`n=27`): min `232.8 ms`, median `302.2 ms`, p95 `507.6 ms`, max `535.9 ms`
  - **Compact prompts (`<= 160 tok`, `n=14`)**: min `232.8 ms`, **median `270.3 ms`**, **p95 `298.6 ms`**, max `302.2 ms` (~**3.70 Hz**)
  - Larger prompts (`> 160 tok`, `n=13`): min `396.7 ms`, median `428.3 ms`, p95 `513.0 ms`, max `535.9 ms` (~**2.33 Hz**)

---

## 6. `npc_bridge.h` + `npc_director.py` Deliverables & Safety Design

- [npc_bridge.h](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/npc_bridge.h)
  - Freestanding C (no libc, no `malloc`, no `math.h`), unique `npc*` prefix, guard `#ifndef NPC_BRIDGE_H`, compile-time size assertions (`NpcShm=2048 B`, `NpcEntry=64 B`, `NpcCmd=32 B`).
  - Pointer-free shared memory (`remix/npc.bin`, magic `0x4E504331u` `"NPC1"`, seqlock `seq`, async `cmdSeq`, 1500 ms lease timeout).
  - Read-only `npcCollect()` gathers player state + weather/TOD/DashView + up to 16 nearest NPCs (ambient, opponent, police) skipping non-finite floats and implausible pointers.
  - Safe `npcPollCmds()` + `npcApply()` sanitizes/clamps every float (`targetSpeedScale` `0.35..1.35`, `brakeBias` `0..1`, `laneBias` `-1..1`, `yieldFlag` `0/1`, `aggression` `0..4`), rejects NaN commands, uses a **non-compounding** `NpcBaseSlot[64]` baseline speed cache seeded from `aiPath::SpeedLimit`, caps decel at `9.5 m/s^2` (`12.0 m/s^2` emergency only when `brakeBias > 0.90`), and restores touched `Inst->Indicators` cleanly on lease expiry.
  - Note on `NPC_FLAG_APPLY_SIM_BRAKE`: off by default because stock `aiGoalChase`/`aiGoalFollowWayPts` overwrite `mmCarSim::Brakes` each opponent update tick.
- [npc_director.py](file:///home/a3ro-dev/.t3/scratch/2026-12-26-midtown-madness-win-r-en-8f15e810/npc_director.py)
  - Pure Python stdlib; 20 Hz blending/safety loop + single-slot async 2–5 Hz D3 worker thread (`--hz`, default `3.0`).
  - Compact scene payload (`< 380` chars JSON, `< 160` tokens) matching CPU D3's ~270 ms budget.
  - Confidence gating (`min_confidence=0.25`, protecting against D3's verified red-light/blocked-lane misclassifications from `notes/npc.md`), high-speed no-slam-brake guard (`speed >= 22 m/s` capped unless `ttc < 1.3s && dist < 22m`), exponential smoothing, deterministic fallback heuristics when D3 is offline or slow.
  - CLI: `run`, `status`, `bench` / `--bench`.

### Integration Steps for Lead (`driving.h` / `renderer.c`)
1. Map `npc.bin` (2048 B) identically to `connectAgent()` in `agent.h`, add `static NpcState npcState;`, initialize with `npcStateInit(&npcState);`.
2. In `updateCar()` (once `simulation()` returns valid `s`):
   ```c
   unsigned applied = npcApply(image, &npcState, now, dtSec);
   npcPollCmds(&npcState, npcShm, now);
   npcCollect(image, s, playerSigFlags, now, applied, npcShm);
   ```
   (Call `npcPollCmds` before `npcApply` if you want 1-frame-lower latency; keep `npcCollect` after or before `npcApply` depending on whether you want post-apply telemetry.)
3. Start `python3 npc_director.py run --hz 3.0` alongside the game (and optionally `~/Games/MidtownMadness/inference/serve-d3.sh` for live D3 enrichment; deterministic fallback runs seamlessly without it).
4. **UNVERIFIED items before flipping `NPC_FLAG_APPLY_ENABLED` permanently**:
   - Confirm visual left-vs-right polarity of `aiVehicleInstance::Indicators` bits `1`/`2` and `aiRailSet::CurLane` numbering (`0` = left vs right).
   - Confirm whether `present()` writes to `aiVehicleAmbient::CurSpeed` / `TargetVelocity` hold smoothly or fight `aiGoalRandomDrive::SolveVelocity` (see `notes/npc.md` §2.3–2.4).
   - Confirm `mmCarModel::DrawGlow` matrix source (`sim + 0x248` vs `ICS.World` `sim + 160`).
