# Cockpit View & In-Cabin Instrument Layer — Engineering Recon & Design

Static recon only (no live launch, no edits outside `notes/cockpit.md`). All addresses are
Open1560 build 104 VAs with image base `0x400000` (`.text` starts at `0x401000`, raw dump at
`/tmp/opencode/text.bin`, symbols from `~/Games/MidtownMadness/remix/Open1560.map`, headers from
`~/Games/MidtownMadness/source/code/midtown/`, assets read-only from
`~/Games/MidtownMadness/game/core.ar` via `ares.py`).

---

## 1. Stock Dash View — Verified Binary & Source Recon

### 1.1 Exact Struct Layouts & Runtime Offsets

From `driving.h`, `player` = `sim - 0x88` (`sim = player + 56 + 80 = player + 136`).
`MMSTATE` is at `image + 0x2d4858` (VA `0x6d4858`).

#### `mmPlayer` (size `0x4A98`, verified against `mmPlayer::Init/Reset/ToggleCam/ToggleDash/Update`)

| Field | Offset from `player` | Offset from `sim` | Type | Notes |
|---|---:|---:|---|---|
| `WideFov` | `+0x0020` | `-0x068` | `i32` | `1` when wide-FOV active |
| `CameraMode` | `+0x0034` | `-0x054` | `i32` | **Not an enum of POV/Near/Far!** `0` = normal driving cam, `1` = external/orbit view (`X`/`V` = `IOID_XVIEW`) |
| `Car` | `+0x0038` | `-0x050` | `mmCar` | `Car.Sim` at `player+0x88` |
| `Car.Model` | `+0x1ffc`? **No:** `+0x2034` | `+0x1fac` | `mmCarModel` | `mmCar::Model` is at `Car+0x1ffc` (`0x38+0x1ffc = 0x2034`); verified in `0x428e30`, `0x429e76` |
| `Car.Model.Flags` | `+0x2038` | `+0x1fb0` | `u16` | `mmInstance` flags; bit `0x20` touched by `DashActivated`/`Activate`/`Deactivate` |
| `Car.Model.ChainId` | `+0x203c` | `+0x1fb4` | `i16` | Room id passed to `mmCullCity::GetRoomFlags` (`0x481790`) |
| `Car.Model.CarFlags` | `+0x2050` | `+0x1fc8` | `u32` | `CAR_FLAG_FENDERS=0x10`, `CAR_FLAG_ACTIVE=0x40`, `CAR_FLAG_LARGE=0x100`, `CAR_FLAG_L_FENDER=0x2000`, `CAR_FLAG_R_FENDER=0x4000` |
| `Hud` | `+0x2348` | `+0x22c0` | `mmHUD` | Size `0xE94` |
| `Hud.DashView` | `+0x236c` | `+0x22e4` | `mmDashView` | `Hud+0x24`, size `0x880` |
| `Hud.DashView.node_flags_` | `+0x2384` | `+0x22fc` | `i32` | Bit `0x1` = `NODE_FLAG_ACTIVE` (what `mmHUD::IsDashActive()` reads at `Hud+0x3c`) |
| `Hud.DashView.WheelFact` | `+0x26a4` | `+0x261c` | `f32` | `DashView+0x338` |
| `Hud.DashView.DashMesh` | `+0x2b64` | `+0x2adc` | `agiMeshSet*` | `DashView+0x7f8` |
| `Hud.DashView.WheelMesh` | `+0x2b68` | `+0x2ae0` | `agiMeshSet*` | `DashView+0x7fc` |
| `Hud.DashView.GearMesh` | `+0x2b6c` | `+0x2ae4` | `agiMeshSet*` | `DashView+0x800` |
| `Hud.DashView.RoofMesh` | `+0x2b70` | `+0x2ae8` | `agiMeshSet*` | `DashView+0x804` |
| `Hud.DashView.InTransition` | `+0x2be8` | `+0x2b60` | `u16` | `DashView+0x87c` (`Hud+0x8a0`) |
| `Hud.DashView.Active` | `+0x2bea` | `+0x2b62` | `u16` | `DashView+0x87e` (`Hud+0x8a2`) |
| `Hud.ExternalView` | `+0x2bec` | `+0x2b64` | `mmExternalView` | `Hud+0x8a4` (stock 2D HUD gauges) |
| `Hud.ExternalView.node_flags_` | `+0x2c04` | `+0x2b7c` | `i32` | `Hud+0x8bc`; cleared when dash activates, restored on deactivate if `MMSTATE.ExternalView` |
| `HudMap` | `+0x31dc` | `+0x3154` | `mmHudMap` | `HudMap.node_flags_` at `player+0x31f4` |
| `ViewCS` | `+0x34a4` | `+0x341c` | `mmViewCS*` | Active camera controller |
| `CarCams[0..5]` | `+0x34a8` | `+0x3420` | `CarCamCS*[6]` | `[0]=&NearCam`, `[1]=&PovCam`, `[2]=&FarCam`, `[3]=&PolarCam1`, `[4]=&PolarCam2`, `[5]=&PointCam` |
| `CamIndex` | `+0x34c0` | `+0x3438` | `i8` | `0`=Near, `1`=Pov, `2`=Far (never set to DashCam) |
| `XCamIndex` | `+0x34c1` | `+0x3439` | `i8` | Starts at `3` (`3..5`) |
| `XCamStart` / `XCamCount` | `+0x34c2` / `+0x34c3` | `+0x343a` / `+0x343b` | `i8` | Both `3` (verified `0x428705..0x42872a`) |
| `WantPreRaceCam` | `+0x34c4` | `+0x343c` | `i8` | Set to `1` in `Reset()` |
| `InAutoCam` | `+0x34c5` | `+0x343d` | `i8` | Blocks `ToggleCam`/`ToggleDash`/`ToggleExternalView` when non-zero |
| `InPreRaceCam` | `+0x34c6` | `+0x343e` | `i8` | Blocks `ToggleCam`/`ToggleDash`/`ToggleExternalView` when non-zero |
| `Speed` | `+0x34c8` | `+0x3440` | `f32` | Forward speed in **MPH** (`0` when dot(vel, forward) <= 0, else `Car.Sim.SpeedMPH` at `sim+6196`, verified `0x42a0a0..0x42a0ef`) |
| `NearCam` | `+0x34cc` | `+0x3444` | `TrackCamCS` | Suffix `"%s_near"` |
| `FarCam` | `+0x37f0` | `+0x3768` | `TrackCamCS` | Suffix `"%s_far"` |
| `IndCam` | `+0x3b14` | `+0x3a8c` | `TrackCamCS` | Suffix `"%s_ind"` (indoor cam) |
| `PovCam` | `+0x3e38` | `+0x3db0` | `PovCamCS` | No suffix (`TUNE/<car>.POVCAMCS`); `Offset` at `+0x3f50`; `field_140` at `+0x3f78` (`0`) |
| `DashCam` | `+0x3f7c` | `+0x3ef4` | `PovCamCS` | Suffix `"%s_dash"` (`TUNE/<car>_DASH.POVCAMCS`); `Offset` at `+0x4094`; `field_140` at `+0x40bc` (**set to `1`** at `0x42859e`) |
| `PolarCam1` / `PolarCam2` / `PointCam` | `+0x40c0` / `+0x41f0` / `+0x4320` | — | `PolarCamCS`/`PointCamCS` | External view cams (`CarCams[3..5]`) |
| `AiCam` / `PreCam` / `PostCam` | `+0x4440` / `+0x4590` / `+0x46c0` | — | — | Special cams |
| `Camera` | `+0x47ec` | `+0x4764` | `asCamera` | Matches `lighting.h`: `lastSim - 136 + 18412` (`18412 == 0x47ec`) |
| `RainAudio` | `+0x4980` | `+0x48f8` | `mmRainAudio*` | `SetInterior(bool)` called at `0x42fdc0` |
| `Steering` | `+0x49bc` | `+0x4934` | `f32` | Raw input stored by `mmPlayer::SetSteering` (`0x4293dd`), drives `DashView`'s `WHEEL` mesh |

#### `mmViewCS` (`player+0x34a4`, size `0xC0`, verified from `0x4db5d0`, `0x4db640`, `0x4289f0`)

| Offset | Type | Meaning |
|---:|---|---|
| `+0x88` | `b32` | Wide FOV flag (`1` forces `1.74 rad` / `2.54` aspect in `SetCurrentCam`) |
| `+0x8c` | `i16` | Transition mode (`NewCam` arg2) |
| `+0x90` | `f32` | Blend duration (`NewCam` arg3) |
| `+0xa8` | `CarCamCS*` | **CurrentCam** (compared against `&PovCam` / `&DashCam` in `IsPOV()`) |
| `+0xac` | `CarCamCS*` | **NextCam / target cam** during transitions |
| `+0xb0` | `CarCamCS*` | Blend/transition camera (in-transition iff `CurrentCam == [viewCS+0xb0]`) |
| `+0xb8` | `b32` | Busy/locked flag checked in `NewCam` |
| `+0xbc` | `asCamera*` | Active `asCamera` pointer |

#### `MMSTATE` view/mode fields (`image + 0x2d4858`, VA `0x6d4858`)

| Field | VA | Offset from `MMSTATE` | Offset from `image` | Type |
|---|---|---:|---:|---|
| `GameMode` | `0x6d4884` | `+0x2c` | `+0x2d4884` | `i32` (`0`=Cruise, `1`=Checkpoint, `2`=CnR, `3`=Circuit, `4`=Blitz, `5`=Edit) |
| `Weather` | `0x6d48bc` | `+0x64` | `+0x2d48bc` | `i32` (`2`=Rain) |
| `TimeOfDay` | `0x6d48c0` | `+0x68` | `+0x2d48c0` | `i32` (`3`=Night) |
| `GameState` | `0x6d496c` | `+0x114` (276) | `+0x2d496c` | `i32` (`-1`=Running) |
| `CameraIndex` | `0x6d4b38` | `+0x2e0` | `+0x2d4b38` | `i8` (`0`/`1`/`2`) |
| `HudmapMode` | `0x6d4b39` | `+0x2e1` | `+0x2d4b39` | `i8` (`2` disables fenders in `mmCarModel::Draw`!) |
| `WideFov` | `0x6d4b3a` | `+0x2e2` | `+0x2d4b3a` | `bool` |
| `DashView` | `0x6d4b3b` | `+0x2e3` | `+0x2d4b3b` | `bool` |
| `EnableMirror` | `0x6d4b3c` | `+0x2e4` | `+0x2d4b3c` | `bool` |
| `ExternalView` | `0x6d4b3d` | `+0x2e5` | `+0x2d4b3d` | `bool` |
| `XcamView` | `0x6d4b3e` | `+0x2e6` | `+0x2d4b3e` | `bool` |
| `ShowPositions` | `0x6d4b3f` | `+0x2e7` | `+0x2d4b3f` | `bool` |
| `MapRes` | `0x6d4b40` | `+0x2e8` | `+0x2d4b40` | `i8` |

(Saved/restored by `mmPlayerConfig::GetViewSettings` `0x4b8300` / `SetViewSettings` `0x4b8330`,
defaults at `0x56abc0`: `CameraIndex=2` (Far), `HudmapMode=0`, `WideFov=0`, `DashView=0`,
`EnableMirror=1`, `ExternalView=1`, `XcamView=0`, `ShowPositions=1`, `MapRes=0`.)

#### Key Function Addresses (`remix/Open1560.map`)

| Symbol | VA | Role |
|---|---|---|
| `mmPlayer::Init` | `0x428370` | Sets `CarCams[0..5]`, inits `PovCam`/`DashCam`, sets `DashCam.field_140 = 1` |
| `mmPlayer::IsPOV` | `0x4289f0` | Returns `1` if `CurrentCam` or `CarCams[CamIndex]` is `&PovCam` or `&DashCam` |
| `mmPlayer::SetWideFOV` | `0x428a40` | Switches `asCamera` viewport + FOV (`1.74 rad` when wide) |
| `mmPlayer::ToggleCam` | `0x428bf0` | Cycles `CamIndex` `0 -> 1 -> 2 -> 0` (bound to `IOID_CAM` / pad `Y`) |
| `mmPlayer::ToggleExternalView` | `0x428d10` | Cycles `CarCams[3..5]` (`PolarCam1`, `PolarCam2`, `PointCam`), sets `CameraMode=1` |
| `mmPlayer::ToggleDash` | `0x428ec0` | Toggles `DashView` + switches `ViewCS` to/from `&DashCam` (bound to `IOID_DASH`) |
| `mmPlayer::Reset` | `0x429220` | Restores `MMSTATE.CameraIndex/WideFov/DashView`; if `DashView!=0`, forces `CamIndex=1` + `&DashCam` + `ActivateDash()` |
| `mmPlayer::SetSteering` | `0x4293d0` | Stores raw arg to `Player->Steering` (`+0x49bc`) and `mmCarSim::PlayerRawSteering` (`0x68e7f0`), shapes `Car.Sim.Steering` (`player+0x1894`) |
| `mmHUD::ToggleDash` / `ActivateDash` / `DeactivateDash` / `IsDashActive` | `0x409040` / `0x409080` / `0x4090b0` / `0x4090e0` | Flips `MMSTATE.DashView`, `DashView.node_flags_`, `DashView.Active`, `ExternalView.node_flags_` |
| `mmDashView::Init` / `Update` / `Cull` | `0x5cc430` / `0x420b30` / `0x5cc200` | Loads `*_dash`, rotates `WheelLCS`, draws dash/gear/roof/gauges/wheel |
| `mmDashView::ActivateUntilTransitionIsOver` / `Activate` / `Deactivate` | `0x420ad0` / `0x420af0` / `0x420b10` | Sets `InTransition` (`+0x87c`), `Active` (`+0x87e`), `node_flags_` (`+0x18`) |
| `mmCarModel::Draw` / `DashActivated` / `DashDeactivated` / `Activate` / `Deactivate` | `0x4691d0` / `0x46a5a0` / `0x46a5b0` / `0x46a5c0` / `0x46a5d0` | Controls exterior body vs fenders visibility |
| `PovCamCS::MakeActive` / `UpdatePOV` | `0x4d8bd0` / `0x4d8d60` | Calls `DashActivated` (when `field_140==1`) or `Deactivate` (when `field_140==0`) |
| `mmViewCS::SetCurrentCam` / `NewCam` | `0x4db5d0` / `0x4db640` | Applies camera FOV and switches/blends `CurrentCam` |
| `asCamera::SetView` | `0x54be70` | Computes Hor+ FOV from `m_cameraFOV` |
| `mmGame::UpdateGameInput` / `UpdatePaused` | `0x5cec50` / `0x5cf070` | Dispatches `IOID_CAM` (`0x5ceda7`), `IOID_XVIEW` (`0x5cedb4`), `IOID_WFOV` (`0x5cedc1`), `IOID_DASH` (`0x5cee45`) |

---

### 1.2 What `Y` / `ToggleCam` Cycles Through — and Why Dash View Isn't in the Cycle

- `mmPlayer::ToggleCam` (`0x428bf0`, called by `IOID_CAM`, mapped to keyboard `C` = scancode `0x2e`, joystick `JButton2`, gamepad `JButton4` = `Y`):
  - Cycles `CamIndex` strictly through **`0 -> 1 -> 2 -> 0`**: `NearCam` (`0`) -> `PovCam` (`1`) -> `FarCam` (`2`) -> `NearCam` (`0`).
  - **Does NOT enter `DashCam` / `DashView`!**
  - In fact, whenever `IsPOV()` is true and you press `Y`, line `0x428c4f` explicitly calls `Hud.DeactivateDash()` (clearing `MMSTATE.DashView = 0`) before advancing to `FarCam`.
  - Lines `0x428cdb..0x428cf1` only re-activate dash when `CameraMode == 1` (leaving external view) AND `DashView.Active` is already `1`.
- How `DashCam` (`DashView`) **is** entered in stock Open1560:
  1. **`IOID_DASH`** (`mmPlayer::ToggleDash`, `0x428ec0`): default keyboard **`D`** (scancode `0x20`), joystick `JButton4`, gamepad **`JButton5`**.
     - From `PovCam` (`IsPOV()==1`, not wide FOV): calls `Hud.ToggleDash()`, then blends smoothly to `&DashCam` (`ViewCS->NewCam(&DashCam, 3, 0.8f, NullCallback)`). Toggling off blends back to `CarCams[CamIndex]` while calling `DashView.ActivateUntilTransitionIsOver()`.
     - From `NearCam`/`FarCam` (`IsPOV()==0`): calls `Hud.ToggleDash()`, then **snaps** immediately via `ViewCS->SetCurrentCam(&DashCam)` **without updating `CamIndex`** (so toggling off snaps back to `NearCam`/`FarCam`).
  2. **`mmPlayer::Reset`** (`0x42929a..0x429309`): if `MMSTATE.DashView != 0` on race load/reset, forces `CamIndex = 1`, `MMSTATE.CameraIndex = 1`, switches `ViewCS` to `&DashCam`, and calls `Hud.ActivateDash()`.
  3. **`mmHudMap::SetMode`** (`0x426df2..0x426e73`): re-activates dash when leaving fullscreen map if `MMSTATE.DashView != 0`.
  4. **`IOID_WFOV` off** (`0x5cee10..0x5cee40`): re-activates dash if `DashView.Active` was preserved while entering wide FOV.

### 1.3 Is Dash View Reachable in All Race Modes?

- **Yes — no game mode restriction exists.** Callers of `mmHUD::DeactivateDash`, `mmHUD::ActivateDash`, `mmPlayer::ToggleDash`, `mmPlayer::ToggleCam`, and all 19 references to `MMSTATE.DashView` (`0x6d4b3b`) in `/tmp/opencode/text.bin` never gate on `MMSTATE.GameMode` (`Cruise`, `Checkpoint`, `CnR`, `Circuit`, `Blitz`).
- `mmGameSingle::UpdateGameInput` (`0x4173c0`) only handles waypoint prev/next (`IOID_WYPTN`/`WYPTP`), passing all camera/dash input through `mmGame::UpdateGameInput` (`0x5cec50`).
- Exceptions that **do** block `ToggleDash` and/or `ToggleCam`:
  1. `InPreRaceCam != 0` (`player+0x34c6`) or `InAutoCam != 0` (`player+0x34c5`).
  2. `CameraMode == 1` (`ExternalView`, `player+0x34`) blocks `ToggleDash` (`0x428eeb`).
  3. `WideFov != 0` (`player+0x20`) blocks turning `DashView` **on** (`0x428f2d`, `0x429038`).
  4. `CAR_FLAG_LARGE` (`0x100`, i.e., `VPBUS`/`VPSEMI`) **inside a room** where `GetRoomFlags(ChainId) & 0x3` blocks both `ToggleCam` (`0x428bfb..0x428c15`) and `ToggleDash` (`0x428ec5..0x428ee5`).
  5. While paused (`mmGame::UpdatePaused`, `0x5cf070`), `IOID_CAM` works, `IOID_DASH` is not dispatched.

### 1.4 `core.ar` Assets & `TUNE/VP*.POVCAMCS` / `MMDASHVIEW` Inventory

All `TUNE/` entries matching `POVCAMCS` or `DASH` for non-ambient (`VP*`) vehicles (ambient `VA*` vehicles also ship `VA*.POVCAMCS` and `VA*_DASH.POVCAMCS` entries, omitted below):

- `VPBUG`, `VPBULLET`, `VPBUS`, `VPCADDIE`, `VPCOP`, `VPFORD`, `VPMUSTANG99`, `VPPANOZ`, `VPPANOZGT`, `VPSEMI` each have:
  - `DLP/<VP>_DASH.DLP`
  - 7 BMS meshes in `BMS/<VP>_DASH/`: `DAMAGE_NEEDLE.BMS`, `DASH.BMS`, `GEAR_INDICATOR.BMS`, `ROOF.BMS`, `SPEED_NEEDLE.BMS`, `TACH_NEEDLE.BMS`, `WHEEL.BMS`
  - `TUNE/<VP>.MMDASHVIEW`, `TUNE/<VP>.POVCAMCS`, `TUNE/<VP>_DASH.POVCAMCS`
  - (`VPBUS` and `VPSEMI` also have `TUNE/<VP>_IND.TRACKCAMCS`.)
- `VPFER`: has `DLP/VPFER_DASH.DLP` and `TUNE/VPFER.POVCAMCS` **only** — **0 BMS files, no `MMDASHVIEW`, no `_DASH.POVCAMCS`**.
- `VPMTRUCK`: has `TUNE/VPMTRUCK.POVCAMCS` **only** — **no DLP, 0 BMS files, no `MMDASHVIEW`, no `_DASH.POVCAMCS`**.
- Dash textures live in `TEX16O/*_DASH{L,M,R}.DDS` (174,890 B each) and `TEXP/*_DASH{L,M,R}.DDS` (87,509 B each), plus `VPCAD_DASHWHL.DDS`.

Parsed `TUNE/VP*` values (`m_Offset` in metres, `m_Pitch` rad, `m_cameraFOV` deg, `MaxSpeed`/`MinSpeed` in MPH, `MaxRPM` in RPM):

| Vehicle | `POV` Offset | `POV` Pitch / Near | `DASH_POV` Offset | `DASH_POV` Pitch / Near | `FOV` | `MaxSpd` / `MinSpd` | `MaxRPM` | `WheelFact` |
|---|---|---|---|---|---:|---|---:|---:|
| `VPBUG` | `(0, 1.2, -0.7)` | `0` / `0.5` | `(0, 1.176, 0.34)` | `-0.029` / `0.1` | 60 | `140` / `10` | 8000 | `1.0` |
| `VPBULLET` | `(0, 1.154, -0.7)` | `0` / `0.1` | `(0, 1.11, 0.5)` | `0.094` / `0.1` | 60 | `120` / `0` | 8000 | `3.0` |
| `VPBUS` | `(0, 3, -3.3)` | `-0.1` / `0.5` | `(0, 2.3, -1.3)` | `0` / `0.01` | 60 | `80` / `0` | 8000 | `3.0` |
| `VPCADDIE` | `(0, 1.2, -0.7)` | `0.07` / `0.5` | `(0, 1.4, 0.5)` | `0.094` / `0.1` | 60 | `150` / *(default)* | 8000 | `3.0` |
| `VPCOP` | `(0, 1.1, -0.8)` | `0` / `0.5` | `(0, 1.4, 0.5)` | `0.1` / `0.1` | 60 | `160` / *(default)* | 8000 | `3.0` |
| `VPFER` | `(0, 1, 1)` | `0` / `0.5` | *(missing)* | — | 60 | *(missing)* | — | — |
| `VPFORD` | `(0, 1.6, -1)` | `0.1` / `0.5` | `(0, 1.7, 0.5)` | `0.01` / `0.01` | 60 | `100` / *(default)* | 8000 | `3.0` |
| `VPMTRUCK` | `(0, 3, 3.7)` | `-0.1` / `0.5` | *(missing)* | — | 60 | *(missing)* | — | — |
| `VPMUSTANG99` | `(0, 1.1, -0.8)` | `0` / `0.5` | `(0, 1.4, 0.5)` | `0.1` / `0.1` | 60 | `160` / *(default)* | 8000 | `3.0` |
| `VPPANOZ` | `(0, 1.2, -0.5)` | `0` / `0.5` | `(0, 0.9, 0.5)` | `0.1` / `0.01` | 60 | `160` / *(default)* | 8000 | `1.0` |
| `VPPANOZGT` | `(0, 0.6, -0.6)` | `0` / `0.100001` | `(0, 0.6, 0.7)` | `0` / `0.010001` | 60 | `220` / *(default)* | 9000 | `0.7` |
| `VPSEMI` | `(0, 2.6, -1.6)` | `-0.168` / `0.5` | `(0, 2.4, 1.49e-8)` | `-0.1` / `0.1` | 60 | `150` / *(default)* | 8000 | `3.0` |

Note: `DashCamOffset` in every `.MMDASHVIEW` equals that vehicle's `.POVCAMCS` `m_Offset` (matching `dash.cpp:74`). Every `VP*` uses `m_cameraFOV 60` (`mmDashView` ctor defaults: `MaxSpeed=160`, `MaxRPM=8000`, `MinSpeed=0`, `WheelFact=0.1`).

**How FOV works (`asCamera::SetView`, `0x54be70`):**
When `PARAM_foo != "0"`, `fov_radians = 2 * atan(tan(horz_fov_rad * 0.5) * 0.75 * (pipe_w / pipe_h))` (exact Hor+ scaling from a 4:3 baseline!).
- At `1280x720` or `1920x1080` (16:9): `m_cameraFOV 60` -> **`75.18°` horizontal FOV** (`~46.4°` vertical).
- `WideFov=1` hardcodes `1.74 rad` (`99.7°` @ 4:3) -> **`115.6°` horizontal FOV** @ 16:9 (and hides `DashView`).
- Aspect tweak in `mmPlayer::Init` (`0x428530..0x428587`): if `width / height < 1.3`, `DashCam.Offset.z *= 0.7352941f` (does not trigger on 4:3 or 16:9).

### 1.5 How `WHEEL` Mesh Rotates (`mmDashView::Update`, `0x420b30..0x420c50`)

- `mmDashView::Init` (`0x5cc51d..0x5cc588`) queries `dlp->GetCentroid(center, "WHEEL")` and passes `&center` to `GetMeshSet(file, "WHEEL", &center)` so the mesh pivots around its hub.
- Each frame in `mmDashView::Update` (`0x420b9d..0x420bfb`):
  - `WheelLCS.Matrix.RotateAbs(ZAXIS, -(Player->Steering * WheelFact))`
  - `WheelLCS.Matrix.m3 = WheelOffset` (after zeroing `+0x40c..+0x414` and adding `+0x808..+0x810`)
- Angle source is **`Player->Steering`** (`player+0x49bc`), written by `mmPlayer::SetSteering` (`0x4293dd`) directly from the raw steering input (`-1..+1`, `+` = left/CCW when negated around `-Z` into the screen; verify sign live!).
  - Notice `agent.h:100` comments `mmCarSim::Steering` as `"front wheel angle, rad"`, whereas `mmPlayer::SetSteering` (`0x429429`) writes `sign * pow(|raw|, sensitivity)` (normalized command, matching `BRIEF.md`). Our GLSL steering wheel should use a dedicated `wheelAngleRad` field computed from real steering-wheel lock-to-lock (e.g. `±450°` for road cars = `±7.85 rad`, or clamped visual `±180°`..`±270°` for readability without hand confusion — see §2.4).
  - Stock `WheelFact` produces ±`57°` (`VPBUG`, `VPPANOZ`), ±`40°` (`VPPANOZGT`), or ±`172°` (`VPBULLET`, `VPCOP`, `VPFORD`, `VPSEMI`, `VPBUS`, `VPCADDIE`, `VPMUSTANG99`).

### 1.6 Stock Gauges, Needles & Car Visibility

- `RPMGuage` (`TACH_NEEDLE.BMS`): `&Car.Sim.Engine.RPM` (`player+0x1770` = `sim+5864`), range `800.0f .. MaxRPM`.
- `SpeedGuage` (`SPEED_NEEDLE.BMS`): `&Player->Speed` (`player+0x34c8`, **MPH forward only — reads `0` in reverse!**), range `MinSpeed .. MaxSpeed`.
- `DamageGuage` (`DAMAGE_NEEDLE.BMS`): `&Car.Sim.CurrentDamage` (`sim+6272`), range `0.0f .. MaxDamageScaled` (`sim+6292`).
- `GearMesh` (`GEAR_INDICATOR.BMS`): 12 texture-sheet variants (`0=N`, `1..8=1..8`, `9=R`, `10=P`, `11=D` when `IsAutomatic && gear != 0`).
- **Missing in stock:** km/h readout, reverse speed, fuel, engine temp, turn arrows, hazards, high beam, handbrake, ABS, odometer/trip, clock.
- **Car body visibility:**
  - `DashCam::MakeActive` (`field_140 == 1`) calls `mmCarModel::DashActivated()` (`0x46a5a0`): clears `CAR_FLAG_ACTIVE (0x40)` and sets `mmInstance::Flags |= 0x20`.
  - `PovCam::MakeActive` (`field_140 == 0`) calls `mmCarModel::Deactivate()` (`0x46a5d0`): for player car (`CarSim->PlayerCarAudio != nullptr`), also clears `CAR_FLAG_ACTIVE (0x40)`.
  - In `mmCarModel::Draw` (`0x4692ec..0x469420`), when `CAR_FLAG_ACTIVE == 0`: exterior body is skipped; fenders draw only if `CAR_FLAG_FENDERS && MMSTATE.DashView != 0 && MMSTATE.HudmapMode != 2`.
  - **Known stock bug verified (`0x469322` and `0x46941b`):** both fender branches test `ah & 0x20` (`CAR_FLAG_L_FENDER = 0x2000`) instead of `0x4000` for the right fender (`CAR_FLAG_R_FENDER`), matching `carmodel.h:47`.

### 1.7 What Stops Stock Dash View From Working Today

1. **Unreachable from the current gamepad layout:** `guide.py` binds `Y` (`IOID_CAM`) to camera cycle, `LB`/`RB` to shift down/up, `A` handbrake, `B` look back, `X` horn. `ToggleCam` never cycles into `DashCam`, and `IOID_DASH` (`D` key / `JButton5`) is not advertised or mapped free on pad.
2. **Low-res 1999 assets & 4:3 framing:** 256×256-class `*_DASH{L,M,R}.DDS` meshes sit inside `1920x1080` post-processing, have no turn/light/ABS/fuel/temp telltales, and clip/scale awkwardly on 16:9.
3. **Unchecked NULL dereference for `VPFER` / `VPMTRUCK`:** `mmDashView::Cull` (`0x5cc2ec`, `0x5cc34b`, `0x5cc3af`) only null-checks `RoofMesh` (`+0x804`); `DashMesh`, `GearMesh`, and `WheelMesh` are dereferenced unconditionally — forcing dash view on `VPFER` or `VPMTRUCK` will crash.
4. **Wide-FOV and ExternalView mutual exclusion:** `WideFov=1` and `CameraMode=1` silently reject `ToggleDash`, and pressing `Y` from dash view permanently clears `MMSTATE.DashView`.
5. **Large vehicles indoors:** `VPBUS`/`VPSEMI` (`CAR_FLAG_LARGE`) cannot toggle into or out of dash inside tunnels/rooms (`GetRoomFlags & 0x3`).
6. **DirectInput / SDL event gap in our DLL:** `Open1560.exe` only imports `SDL_PeepEvents` / `SDL_PumpEvents` / `SDL_WaitEvent` (not `SDL_GetKeyboardState` or `SDL_PollEvent`), and `renderer.c` currently wraps only `SDL_GL_SwapWindow`, `SDL_GetGamepadAxis`, `SDL_GetGamepadButton`, `SDL_RumbleGamepad`. So a keyboard toggle in our DLL needs either `user32!GetAsyncKeyState` (add `user32.dll` to `build.sh` `win.def`), `SDL_GetKeyboardState` resolved from `base.dll`, or wrapping `SDL_PeepEvents`.

### 1.8 Exact Recipe to Detect or Force Dash Camera Mode & Log It from the DLL

**Detect (read-only, safe every frame in `updateCar()`):**
```c
static int readCamKind(Byte *player, int *outCamIdx, int *outInTrans, int *outDashActive) {
  Byte *viewCS = PTR(player, 0x34a4);
  Byte *cur    = viewCS ? PTR(viewCS, 0xa8) : 0;
  Byte *next   = viewCS ? PTR(viewCS, 0xac) : 0;
  Byte *blend  = viewCS ? PTR(viewCS, 0xb0) : 0;
  int trans = (cur && cur == blend);
  Byte *c = trans && next ? next : cur;
  if (outCamIdx)     *outCamIdx     = (int)*(signed char *)(player + 0x34c0);
  if (outInTrans)    *outInTrans    = trans;
  if (outDashActive) *outDashActive = (FIELD(unsigned short, player, 0x2bea) != 0)
                                   || (I(player, 0x2384) & 1);
  if (!c) return 5;
  if (c == player + 0x3f7c) return 3; // DashCam (cockpit)
  if (c == player + 0x3e38) return 1; // PovCam (hood/roof)
  if (c == player + 0x34cc) return 0; // NearCam
  if (c == player + 0x37f0) return 2; // FarCam
  if (c == player + 0x3b14) return 4; // IndCam
  if (c == player + 0x40c0 || c == player + 0x41f0 || c == player + 0x4320) return 4; // XCam
  return 5; // Pre/Post/Ai/other
}
// Log on change:
// SDL_Log("Cam: kind=%d idx=%d dashState=%d dashAct=%d trans=%d wide=%d mode=%d carFlags=%x",
//   kind, idx, *(Byte*)(image+0x2d4b3b), dashAct, trans, I(player,0x20), I(player,0x34),
//   I(player,0x2050));
```

**Force Dash / Cockpit Camera Mode (choose one):**
- **Option A — Call stock `mmPlayer::ToggleDash()` (`0x428ec0`)** on the main/render thread (inside `updateCar()`/`present()`), using MSVC `__thiscall` (via `__fastcall` wrapper with dummy `edx`):
  ```c
  typedef void (__fastcall *ThisCallVoid)(Byte *self, void *edx);
  // Guard FIRST: check DashMesh != 0 && GearMesh != 0 && WheelMesh != 0 (avoids VPFER/VPMTRUCK crash!),
  // !*(Byte*)(player+0x34c5) (InAutoCam), !*(Byte*)(player+0x34c6) (InPreRaceCam),
  // I(player,0x20)==0 (WideFov), I(player,0x34)==0 (CameraMode).
  ((ThisCallVoid)(image + 0x28ec0))(player, 0);
  ```
- **Option B — Recommended for Upgraded Overlay Cockpit:** Switch `ViewCS->SetCurrentCam(&DashCam)` (`image + 0xdb5d0`, takes `CarCamCS*` on stack, pops 4 bytes), set `*(Byte*)(image+0x2d4b3b) = 1` (`MMSTATE.DashView`), and **clear `DashView.node_flags_ &= ~1`** (`I(player,0x2384) &= ~1`) while clearing `ExternalView.node_flags_ &= ~1` (`I(player,0x2c04) &= ~1`).
  - Why Option B is huge: you get the exact per-vehicle eye position (`TUNE/*_DASH.POVCAMCS`), exterior body hidden (no hood blocking when undesired; fenders still render if `HudmapMode != 2`), **zero blurry 1999 3D dash meshes**, **zero NULL-mesh crash on `VPFER`/`VPMTRUCK`** (for those two, fall back to `&PovCam` if `DashCam.Offset` looks uninitialized, or manually set `DashCam.Offset` to `{0, 1.0, 0.3}` / `{0, 2.5, 0.2}`!), and our crisp GLSL cockpit overlay owns the whole lower cabin!
  - Note: verify `DashCam.Offset` and `SetCurrentCam` ABI live on first run; also watch `mmPlayer::Reset` (`0x42929a`) which re-activates stock `DashView` on race reset when `MMSTATE.DashView == 1` (so re-apply `DashView.node_flags_ &= ~1` each frame while overlay-cockpit mode is active!).

---

## 2. Upgraded Cockpit Overlay — Design & GLSL Spec

### 2.1 Visual Direction (Minimal, High-Contrast, Automotive)

No neon glows, no sci-fi hexagons, no rainbow arcs, no cluttered drop-shadow boxes. Reference aesthetic: Porsche Taycan / modern BMW / GT3 digital cluster on a matte anodized charcoal cowl.

- **Palette (linear/sRGB tuned to sit cleanly over daylight, sunset, rain, and night):**
  - Housing / cowl base: `#0D1014` @ `82%` alpha (subtle brushed top bevel `#2A313B` @ `35%`, `1 px`)
  - Inactive scale ticks & ghost segments: `#2D3540`
  - Primary numerals & ticks: `#F2F5F7` (off-white, avoids halation at night)
  - Secondary labels (`km/h`, `MPH`, `ODO`, `TRIP`, `AUTO`): `#8C97A6`
  - Tachometer amber warning (`82%..92%` of redline): `#E59A24`
  - Redline / critical / handbrake / temp / high-damage: `#E03E36`
  - Active turn signal / hazard arrows: `#3BD16F` (classic automotive emerald green, blinks at `1.5 Hz`, 50% duty)
  - High beam telltale: `#2E8BFF` (ISO blue)
  - ABS telltale: `#F0B429` (ISO amber, lights during active ABS pulsing)
  - Low-fuel telltale: `#E89B2D` (ISO amber, lights below `15%`, blinks below `7%`)
  - Auto/Manual badge: crisp thin outline pill, `#E8EDF2` text (`D`/`M` + gear `R/N/1..8/P`)

- **Auto-dimming by time of day:** reuse `rt.y` (`MMSTATE.TimeOfDay`): `Night (3)` drops plate luminance ~15% and slightly boosts contrast so numerals stay legible without blinding.

### 2.2 Layout & Exact Sizing (`1920x1080` and `1280x720`)

Note on existing safe zones in `renderer.c` (OpenGL origin = **bottom-left**):
- `coach` tips strip: `(28, 980, 600, 64)` at 1080p (**top-left**).
- `hints` strip: `(510, 34, 900, 60)` at 1080p (**bottom-center**; visible only when `elapsed < 9500 || previousSpeed < 0.7f`).
- Stock `mmHUD` mirror: top-center (if enabled in stock game).
- **Important:** `renderer.c:125,154` currently upscales `1280x720 -> 1920x1080` and `effect.glsl:23` hardcodes `vec2(1920,1080)`. Passing `uView = vec4(outW, outH, outW/outH, outH/1080.0)` makes **every coordinate exact at both `1920x1080` and `1280x720`** (scale factor `s = outH / 1080.0`, i.e., `1.0` at 1080p and `0.6667` at 720p).

#### Three Display Modes (`hudMode` uniform)
- `0` = **Off** (stock game untouched)
- `1` = **Compact Cluster** (for chase/POV/hood views; compact bottom-center bar tucked cleanly above the bottom edge, shifts up slightly while `hints` is visible or suppresses `hints` once user toggles cockpit)
- `2` = **Full Cockpit** (auto-enabled on `DashCam` or forced via toggle: adds subtle A-pillar + roof-liner vignette + crisp lower dash cowl + rotating steering wheel **behind** the cluster aperture so gauges are seen cleanly through the upper rim opening, like a real driver's eye view!)

#### Element Placement Table (OpenGL bottom-left origin; `y` increases upward)

| Element | `1920x1080` (`s = 1.0`) | `1280x720` (`s = 0.6667`) | Notes |
|---|---|---|---|
| **Roof-liner vignette** (mode 2) | Top `64 px` soft band (`y: 1016..1080`) | Top `43 px` (`y: 677..720`) | Subtle dark trim (`0.55 -> 0` over 42 px); stays above/behind `coach` |
| **A-pillars** (mode 2) | Left/right slanted bars: `84 px` wide at bottom tapering to `46 px` at top | `56 px` tapering to `31 px` | Angled ~`14°` inward; feathered `6 px` edge; low opacity on outer glass tint (`#090C10` @ `0.78`) |
| **Lower cowl mask** (mode 2) | `y: 0..220` curved gentle arch peaking at `x=960` | `y: 0..147` | Clean matte base blocking road clutter behind gauges |
| **Instrument cluster box** (modes 1 & 2) | `x: 560..1360` (`800 px`), `y: 34..234` (`200 px`) in mode 2; `y: 28..188` (`160 px`) in mode 1 | `x: 373..907` (`533 px`), `y: 23..156` (`133 px`) in mode 2; `y: 19..125` (`107 px`) in mode 1 | Mode 1 sits cleanly inside `x: 560..1360`, lifts `y+70` only if `hints` active |
| **Tachometer arc + dial** (left/outer-ring) | Center `(760, 128)`, `R = 82 px` (stroke `8 px`, sweep `225°`, `-202.5°..+22.5°`) | Center `(507, 85)`, `R = 55 px` | Tick marks every `1000 RPM`, amber `82–92%`, redline `92–100%`, crisp white tapered needle |
| **Center Gear + Trans pill** | Center `(960, 144)`, gear digit `58 px` tall; `AUTO`/`MAN` pill `(960, 96)` (`66×22 px`) | Center `(640, 96)`, digit `39 px`; pill `(640, 64)` (`44×15 px`) | Displays `R`, `N`, `P`, `1..8`; amber shift flash > `91%` redline in Manual |
| **Speedometer (km/h + mph)** | Primary `km/h` `(1160, 146)` `50 px` digits + `km/h` label; secondary `MPH` `(1160, 92)` `22 px` digits | `(773, 97)` `33 px` + `(773, 61)` `15 px` | Optional circular ring around right dial matching tach radius `R = 82 px` for balanced twin-pod look |
| **Turn arrows (L / R)** | `(865, 198)` and `(1055, 198)`, chevron `22×20 px` | `(577, 132)` and `(703, 132)`, `15×13 px` | Emerald `#3BD16F`, `1.5 Hz` blink; hazards blink both |
| **Telltale rail** (top inside cluster) | 5 icons spaced `38 px` at `y = 200`: High Beam, Handbrake `(P)`, ABS, Low Fuel, Engine Temp/Damage (`18 px` icons) | Same proportions at `y = 133`, `12 px` icons | Dim `#222933` when off, crisp ISO color when lit (no glowing halos!) |
| **Lower info strip** (inside cluster) | `y = 54`: `ODO 00000.0` (left), `TRIP 000.0` (center), `HH:MM` clock (right), `14 px` digits | `y = 36`, `9 px` digits | Engine temp bar + damage bar (`80×5 px` hairline bars) flanking `TRIP` |
| **Steering wheel** (mode 2 only) | Center `(960, -110)` (partially below bottom edge like a real driver perspective!), `R_rim = 278 px`, rim thickness `26 px`, 3 spokes (`9:15` + `6:00`) | Center `(640, -73)`, `R_rim = 185 px`, thickness `17 px` | Positioned so the top rim arcs cleanly **around** the upper edge (`y ≈ 168`) or offset down (`cy = -148`, `R = 290`, top rim at `142` — better: center `(960, -40)` with `R=270` places rim center-top at `230` above cluster, **or** offset cluster slightly right/above wheel center `(740, -60)` for LHD realism; **recommended:** centered symmetrical `(960, -118)`, `R=276` with **cluster centered at `(960, 128)`**? Wait — at `cy = -118, R = 276`, top of rim is at `y = 158`, right across the cluster! Fix: **cluster sits cleanly INSIDE the upper rim cutout**: wheel center `(960, -28)`, `R_outer = 292`, `R_inner = 262`, **top arch at `y = 264`**, spokes at `195°`, `345°`, `270°` — at `0°` steering, the entire cluster `y: 44..224` fits cleanly through the **open upper window of the steering wheel** with zero occlusion, and when turned ±`180°`, draw the cluster slightly **above** or with `0.85` wheel opacity when a spoke crosses a numeral!) |

Wait — double-check the wheel/cluster geometry mathematically so there is zero overlap bug at straight-ahead:
- **Exact LHD/Centered non-overlapping geometry (1920x1080):**
  - Wheel center `(960, -34)`, rim outer `R = 304 px`, inner `R = 272 px` (`32 px` rim), hub `R = 54 px`, spokes rotated by `wheelAngleRad` (with horizontal spokes at `-168°` and `-12°` below center and bottom spoke at `-90°`!).
  - At `wheelAngleRad == 0`: wheel inner top is at `y = -34 + 272 = 238 px`, hub top is at `y = 20 px`.
  - Cluster box `x: 688..1232` (`544 px` wide), `y: 44..216` (`172 px` tall) fits completely **inside** the upper inner rim (`±sqrt(272^2 - 140^2)` = `±233 px` at `y=106`, wait `y=44` gives `Δy = 78 -> ±260 px` and `y=216` gives `Δy = 250 -> ±108 px` — so make the top of the cluster arch/chamfer gently inside `R = 264`, or draw cluster as a crisp **floating twin-pod binnacle at `y: 236..386`? Too high (blocks road)**. Better: **draw cluster over the steering wheel when a spoke sweeps past (`alpha = 0.88` backing on cluster)** OR **make wheel slightly lower & wider**: center `(960, -96)`, `R_inner = 312`, `R_outer = 342` (top outer `y = 246`, inner `y = 216`, width inside rim at `y = 110` is `±234 px`!), spokes at `0°` are at `-170°`/`-10°`/`-90°`. Cluster binnacle sits cleanly at `x: 680..1240, y: 24..186` **in front** of the hub/lower arc with a subtle `2 px` dark rim shadow so it's **100% legible at every steering angle**! Let's encode that exact geometry in the GLSL sketch below!

### 2.3 Exact `agent.h` Telemetry Extension (Zero Breaking Changes — Fits Inside `pad[20]`!)

`agent.h` currently uses bytes `0..175` and leaves `U pad[20]` at bytes **`176..255` (80 bytes free)**. `mcb.py:42` asserts `FMT.size == 256`, so keeping `sizeof(Agent) == 256` preserves full ABI compatibility with existing tools:

```c
// Replace `U pad[20];` at offset 176 in agent.h with:
U     cockpitFlags;   // 176  bitfield — see COCKPIT_* below
float odometerKm;     // 180  cumulative km driven (persisted or session)
float tripKm;         // 184  trip km (resettable)
float fuel01;         // 188  0..1 (1.0 if vehicle model not wired yet)
float engineTempC;    // 192  deg C (~90 nominal, >112 warning, >122 critical)
float wheelAngleRad;  // 196  steering-wheel visual angle (rad, + = CCW / left)
float maxRpmScale;    // 200  full-scale tach RPM (e.g. 8000 or 9000)
int   camIndex;       // 204  mmPlayer::CamIndex (0=Near, 1=Pov, 2=Far)
int   camKind;        // 208  0=Near, 1=Pov, 2=Far, 3=Dash, 4=Ind/XCam, 5=Other
U     clockSec;       // 212  local/wall or simulated clock seconds since midnight
float damageFrac;     // 216  0..1 (CurrentDamage / MaxDamageScaled)
U     signalRaw;      // 220  optional raw bitmask mirrored from signals.h
U     pad2[8];        // 224..255 reserved (32 bytes still free)
```

`cockpitFlags` bit definitions:
```c
#define COCKPIT_ACTIVE      (1u << 0)  // 1 when in DashCam / cockpit mode
#define COCKPIT_TURN_L      (1u << 1)  // raw left blinker active (blink-modulated OR steady flag)
#define COCKPIT_TURN_R      (1u << 2)  // raw right blinker active
#define COCKPIT_HAZARD      (1u << 3)  // hazard flashers active
#define COCKPIT_HIGH_BEAM   (1u << 4)  // high beams on
#define COCKPIT_LOW_BEAM    (1u << 5)  // dipped/low beams on
#define COCKPIT_HANDBRAKE   (1u << 6)  // HandBrake > 0.05
#define COCKPIT_ABS_ACTIVE  (1u << 7)  // ABS pulsing right now (from suspension.h absAmt)
#define COCKPIT_LOW_FUEL    (1u << 8)  // fuel01 < 0.15
#define COCKPIT_TEMP_WARN   (1u << 9)  // engineTempC > 112
#define COCKPIT_DMG_WARN    (1u << 10) // damageFrac > 0.45 (or engine wreck > 0.85)
#define COCKPIT_IN_PARK     (1u << 11) // mmTransmission::InPark != 0
#define COCKPIT_AUTO_TRANS  (1u << 12) // mmTransmission::IsAutomatic != 0
#define COCKPIT_REVERSE     (1u << 13) // gear == 0
#define COCKPIT_HUD_COMPACT (1u << 14) // user requested compact HUD in external cam
#define COCKPIT_HUD_OFF     (1u << 15) // user hid overlay
#define COCKPIT_SHIFT_UP    (1u << 16) // manual shift-light (!auto && rpm > 0.91*redline)
#define COCKPIT_BLINK_PHASE (1u << 17) // optional shared 1.5 Hz flasher bit from signals.h
```

Note for `mcb.py`: update `FMT` from `...i20I` to `...iIffffffiiIfI8I` (still `256` bytes!).

### 2.4 Uniform Block for `effect.glsl` & `renderer.c`

`renderer.c` already imports `glUniform4f` — packing everything into `vec4` uniforms (`location=2..6`) requires **zero new GL function imports**!

| Location | Name | `.x` | `.y` | `.z` | `.w` |
|---:|---|---|---|---|---|
| `0` | `drive` *(existing)* | `speed_mps` | `isRain` | `tip` | `pulsePhase` |
| `1` | `rt` *(existing)* | `rtLive` | `timeOfDay` | `0` | `0` |
| `2` | `uHudView` | `outW` (`1920`/`1280`) | `outH` (`1080`/`720`) | `hudMode` (`0`=off, `1`=compact, `2`=cockpit) | `hintsVisible` (`0`/`1`) |
| `3` | `uHudMotion` | `speedKmh` (`abs(v)*3.6`) | `rpm` | `redlineRpm` | `maxRpmScale` (`max(redline*1.15, 8000)`) |
| `4` | `uHudDrive` | `gear` (`0=R, 1=N, 2..9=1..8`) | `wheelAngleRad` (`+`=CCW/left) | `flagsLo` (packed bits 0..17 as `float`, `uFlags = floatBitsToUint` or `int(x)` safely `< 2^23`!) | `blinkTimeSec` (`SDL_GetTicks()*0.001`) |
| `5` | `uHudVeh` | `fuel01` (`0..1`) | `engineTempC` (`deg C`) | `damageFrac` (`0..1`) | `clockSec` (`0..86399`) |
| `6` | `uHudDist` | `odometerKm` | `tripKm` | `absLevel` (`0..1`) | `throttle01` (`0..1`) |

**Precision trap check:** Do NOT cast a 32-bit bitmask via `(float)flags` for bits >= 24; with 18 bits (`0..17`), `(float)flags` is exact in IEEE-754 float32 (`< 2^24`), and `uint f = uint(uHudDrive.z + 0.5);` works cleanly in GLSL 450. Even safer: pass `intBitsToFloat`? No — `uintBitsToFloat` is risky with NaN patterns if high bits change, whereas `flags <= 0x3ffff` fits exactly in a float32 integer (`< 16,777,216`).

**Steering wheel angle calculation in `driving.h`:**
```c
// Use realSteeringRad from vehicle.h when wired; fallback from mmCarSim::Steering (6156):
// Stock mmCarSim::Steering is normalized -1..+1 (+ = left).
// Map full lock to ±210 deg (±3.665 rad) for visual readability on pad (or real lock if steering wheel attached):
float wheelAngleRad = F(s, 6156) * 3.66519f; // + = CCW (turn left), verify sign live!
```

### 2.5 GLSL 450 Sketch (`effect.glsl` main scene pass, **after** grading & `contact(uv)`)

```glsl
layout(location=2) uniform vec4 uHudView;   // outW, outH, hudMode, hintsVisible
layout(location=3) uniform vec4 uHudMotion; // speedKmh, rpm, redline, maxRpmScale
layout(location=4) uniform vec4 uHudDrive;  // gear, wheelAngleRad, flags(exact u24), timeSec
layout(location=5) uniform vec4 uHudVeh;    // fuel01, tempC, damageFrac, clockSec
layout(location=6) uniform vec4 uHudDist;   // odoKm, tripKm, absAmt, throttle01

// --- Compact SDF primitives (anti-aliased, resolution-independent) ---
float sdBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
float sdSeg(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - ba * h);
}
float sdArc(vec2 p, float r, float halfSpan, float startAngle) {
    float a = startAngle;
    vec2 sc = vec2(sin(a), cos(a));
    p = mat2(sc.y, sc.x, -sc.x, sc.y) * p; // rotate startAngle to +Y
    vec2 q = vec2(abs(p.x), p.y);
    vec2 cs = vec2(sin(halfSpan), cos(halfSpan));
    return (cs.y * q.x > cs.x * q.y) ? length(q - cs * r) : abs(length(q) - r);
}
vec2 rot2(vec2 p, float a) {
    float c = cos(a), s = sin(a);
    return vec2(c*p.x - s*p.y, s*p.x + c*p.y);
}
float aaFill(float d, float w) { return 1.0 - smoothstep(-w, w, d); }

// --- 7-segment crisp automotive digit (p in [-0.5,0.5] x [-1,1]) ---
// Bits: 0=top,1=tr,2=br,3=bot,4=bl,5=tl,6=mid
const int SEG7[12] = int[12](
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, // 0..9
    0x50, // 10 = 'r' (reverse) -> or custom 'R'/'N'/'P' stroke helpers below
    0x54  // 11 = 'n'
);
float sdDigit7(vec2 p, int mask, float thick) {
    // slight italic slant (sport-automotive): p.x -= p.y * 0.08;
    float d = 1e5;
    if ((mask &  1) != 0) d = min(d, sdSeg(p, vec2(-0.32,  0.86), vec2( 0.32,  0.86)));
    if ((mask &  2) != 0) d = min(d, sdSeg(p, vec2( 0.38,  0.76), vec2( 0.38,  0.08)));
    if ((mask &  4) != 0) d = min(d, sdSeg(p, vec2( 0.38, -0.08), vec2( 0.38, -0.76)));
    if ((mask &  8) != 0) d = min(d, sdSeg(p, vec2(-0.32, -0.86), vec2( 0.32, -0.86)));
    if ((mask & 16) != 0) d = min(d, sdSeg(p, vec2(-0.38, -0.08), vec2(-0.38, -0.76)));
    if ((mask & 32) != 0) d = min(d, sdSeg(p, vec2(-0.38,  0.76), vec2(-0.38,  0.08)));
    if ((mask & 64) != 0) d = min(d, sdSeg(p, vec2(-0.30,  0.00), vec2( 0.30,  0.00)));
    return d - thick;
}
float drawInt(vec2 p, int val, int digits, float cellW, float halfH, float thick) {
    // Right-aligned integer at p (origin = center of rightmost digit)
    float d = 1e5;
    int v = max(val, 0);
    for (int i = 0; i < 6; i++) {
        if (i >= digits) break;
        if (i > 0 && v == 0) break;
        vec2 dp = (p + vec2(float(i) * cellW, 0.0)) / vec2(halfH * 0.55, halfH);
        if (abs(dp.x) < 0.7 && abs(dp.y) < 1.15)
            d = min(d, sdDigit7(dp, SEG7[v % 10], thick));
        v /= 10;
    }
    return d;
}

// --- Vector icons (local coords [-1, 1]) ---
float sdTurnArrow(vec2 p, float dir) { // dir = -1 left, +1 right
    p.x *= dir;
    float head = max(abs(p.y) - (0.65 - p.x * 0.8), p.x - 0.85);
    head = max(head, -p.x - 0.05);
    float stem = sdBox(p - vec2(-0.35, 0.0), vec2(0.45, 0.24), 0.04);
    return min(head, stem);
}
float sdHighBeam(vec2 p) {
    float bulb = max(abs(length(p - vec2(0.15, 0.0)) - 0.48) - 0.06, -p.x + 0.02);
    float back = sdSeg(p, vec2(0.02, -0.46), vec2(0.02, 0.46)) - 0.05;
    float rays = min(sdSeg(p, vec2(-0.18,  0.30), vec2(-0.78,  0.30)),
                 min(sdSeg(p, vec2(-0.18,  0.00), vec2(-0.78,  0.00)),
                     sdSeg(p, vec2(-0.18, -0.30), vec2(-0.78, -0.30)))) - 0.05;
    return min(min(bulb, back), rays);
}
float sdHandbrake(vec2 p) {
    float ring = abs(length(p) - 0.62) - 0.07;
    float arcs = max(abs(length(p) - 0.84) - 0.06, abs(p.y) - 0.50);
    float bang = min(sdSeg(p, vec2(0.0, 0.30), vec2(0.0, -0.05)), length(p - vec2(0.0, -0.30))) - 0.07;
    return min(min(ring, arcs), bang);
}
// Similarly: sdAbs (ring + 'A'/'B'/'S' micro strokes), sdFuel (pump body + hose),
// sdTemp (thermometer bulb + stem + 2 wavy baseline bars), sdWrench/damage.

// --- Composite entry point (called at end of main() after graded color) ---
vec3 drawCockpitHud(vec3 bg, vec2 fragPx) {
    int mode = int(uHudView.z + 0.5);
    if (mode <= 0) return bg;
    float s = uHudView.y / 1080.0;       // 1.0 @ 1080p, 0.6667 @ 720p
    vec2 p = fragPx / s;                 // virtual 1920x1080 design pixels!
    float px = 1.0 / s;                  // 1 screen pixel in virtual units
    uint fl = uint(uHudDrive.z + 0.5);
    bool night = (rt.y > 2.5);
    float dim = night ? 0.86 : 1.0;
    vec3 col = bg;

    // 1. Cockpit frame (mode 2 only): subtle roof band + tapered A-pillars + lower cowl
    if (mode == 2) {
        if (p.y > 1010.0) {
            float roof = smoothstep(1010.0, 1068.0, p.y);
            col = mix(col, vec3(0.028, 0.032, 0.040), roof * 0.62);
        }
        float ax = min(p.x, 1920.0 - p.x);
        float pillarW = mix(84.0, 42.0, clamp(p.y / 1080.0, 0.0, 1.0));
        if (ax < pillarW + 10.0) {
            float ap = 1.0 - smoothstep(pillarW - 4.0, pillarW + 4.0, ax);
            col = mix(col, vec3(0.030, 0.035, 0.044), ap * 0.80);
        }
        // Subtle lower dash cowl arch (sits behind wheel & cluster)
        float cowlH = 112.0 + 30.0 * cos((p.x - 960.0) / 960.0 * 1.57);
        if (p.y < cowlH + 12.0) {
            float cw = 1.0 - smoothstep(cowlH - 8.0, cowlH + 4.0, p.y);
            col = mix(col, vec3(0.042, 0.048, 0.058), cw * 0.88);
        }
        // 2. Procedural rotating steering wheel (drawn behind cluster binnacle)
        vec2 wc = vec2(960.0, -96.0);
        vec2 wp = p - wc;
        if (length(wp) < 350.0) {
            float rimD = abs(length(wp) - 327.0) - 15.0; // R_in=312, R_out=342
            vec2 wr = rot2(wp, -uHudDrive.y);            // +angle = CCW (left turn)
            float hubD = length(wr) - 58.0;
            float spL = sdSeg(wr, vec2(-46.0, -6.0), vec2(-315.0, -56.0)) - 22.0;
            float spR = sdSeg(wr, vec2( 46.0, -6.0), vec2( 315.0, -56.0)) - 22.0;
            float spB = sdSeg(wr, vec2(  0.0,-46.0), vec2(   0.0,-315.0)) - 24.0;
            float whD = min(min(rimD, hubD), min(spL, min(spR, spB)));
            float whA = aaFill(whD, 1.4 * px);
            if (whA > 0.0) {
                // Subtle matte leather shading (top rim catches faint windshield light)
                float shade = 0.75 + 0.25 * clamp((wp.y + 80.0) / 360.0, 0.0, 1.0);
                // Top-center subtle motorsport stripe (12 o'clock)
                float stripe = aaFill(sdBox(wr - vec2(0.0, 327.0), vec2(8.0, 15.0), 1.0), 1.0 * px);
                vec3 leather = vec3(0.065, 0.072, 0.084) * shade;
                leather = mix(leather, vec3(0.82, 0.22, 0.18), stripe * 0.9);
                col = mix(col, leather, whA * 0.95);
            }
        }
    }

    // 3. Instrument cluster binnacle (early exit outside bounding box!)
    float lift = (mode == 1 && uHudView.w > 0.5) ? 74.0 : 0.0;
    vec2 cc = vec2(960.0, (mode == 2 ? 118.0 : 108.0) + lift);
    vec2 cp = p - cc;
    if (abs(cp.x) > 360.0 || abs(cp.y) > 106.0) return col;

    float boxD = sdBox(cp, vec2(344.0, 92.0), 20.0);
    col = mix(col, vec3(0.045, 0.055, 0.068), aaFill(boxD, 1.5 * px) * 0.86);
    float bevel = aaFill(abs(boxD) - 0.8, 0.8 * px);
    col = mix(col, vec3(0.28, 0.33, 0.40) * dim, bevel * 0.45);
    if (boxD > 2.0) return col;

    // Palette
    vec3 cWhite = vec3(0.95, 0.96, 0.97) * dim;
    vec3 cMuted = vec3(0.55, 0.59, 0.65) * dim;
    vec3 cTrack = vec3(0.18, 0.21, 0.25);
    vec3 cAmber = vec3(0.90, 0.60, 0.14);
    vec3 cRed   = vec3(0.88, 0.24, 0.21);
    vec3 cGreen = vec3(0.23, 0.82, 0.43);
    vec3 cBlue  = vec3(0.18, 0.55, 1.00);

    // 3a. Tachometer arc (left pod: center (-186, -6), R=72, sweep 220 deg)
    vec2 tp = cp - vec2(-186.0, -6.0);
    float maxRpm = max(uHudMotion.w, 1000.0);
    float rpmFrac = clamp(uHudMotion.y / maxRpm, 0.0, 1.0);
    float redFrac = clamp(uHudMotion.z / maxRpm, 0.5, 1.0);
    float span = radians(220.0), aStart = radians(-200.0);
    // Arc angle normalized 0..1 clockwise from bottom-left:
    float ang = mod(atan(tp.y, tp.x) + 6.2831853, 6.2831853);
    float u = (radians(200.0) - ang); if (u < -1.0) u += 6.2831853;
    float arcT = u / span;
    float rr = length(tp);
    if (arcT >= 0.0 && arcT <= 1.0 && abs(rr - 70.0) < 9.0) {
        vec3 segCol = (arcT >= redFrac) ? cRed * 0.42
                    : (arcT >= redFrac * 0.88) ? cAmber * 0.35 : cTrack;
        if (arcT <= rpmFrac)
            segCol = (arcT >= redFrac) ? cRed : (arcT >= redFrac * 0.88) ? cAmber : cWhite;
        // Thin gap every 1/40th for crisp stepped bar look:
        float tickGap = step(0.18, fract(arcT * 36.0));
        col = mix(col, segCol, aaFill(abs(rr - 70.0) - 5.5, 0.9 * px) * tickGap);
    }
    // Tach needle (thin tapered white/red pointer)
    float nAng = radians(200.0) - rpmFrac * span;
    vec2 nDir = vec2(cos(nAng), sin(nAng));
    float nd = sdSeg(tp, nDir * 16.0, nDir * 64.0) - 1.5;
    col = mix(col, (rpmFrac >= redFrac ? cRed : cWhite), aaFill(nd, 0.9 * px));

    // 3b. Speedometer (right pod: km/h large + mph secondary)
    int kmh = int(uHudMotion.x + 0.5);
    int mph = int(uHudMotion.x * 0.621371 + 0.5);
    col = mix(col, cWhite, aaFill(drawInt(cp - vec2(226.0,  16.0), kmh, 3, 28.0, 26.0, 0.14), 0.9 * px));
    col = mix(col, cMuted, aaFill(drawInt(cp - vec2(218.0, -34.0), mph, 3, 15.0, 12.0, 0.16), 0.9 * px));

    // 3c. Center gear digit (R/N/P/1..8) + shift flash
    bool shiftFlash = ((fl & (1u << 16)) != 0u) && (fract(uHudDrive.w * 6.0) < 0.5);
    int g = int(uHudDrive.x + 0.5);
    vec3 gCol = shiftFlash ? cAmber : ((fl & (1u << 11)) != 0u ? cMuted : cWhite);
    if (g >= 2)
        col = mix(col, gCol, aaFill(drawInt(cp - vec2(0.0, 8.0), g - 1, 1, 30.0, 28.0, 0.14), 0.9 * px));
    // (R / N / P rendered via 3-segment letter helpers at cp - vec2(0, 8))

    // 3d. Turn arrows (1.5 Hz blink; hazard drives both)
    bool blinkOn = ((fl & (1u << 17)) != 0u) ? true : (fract(uHudDrive.w * 1.5) < 0.5);
    bool haz = (fl & (1u << 3)) != 0u;
    bool tL  = (haz || (fl & (1u << 1)) != 0u) && blinkOn;
    bool tR  = (haz || (fl & (1u << 2)) != 0u) && blinkOn;
    col = mix(col, tL ? cGreen : cTrack, aaFill(sdTurnArrow((cp - vec2(-86.0, 58.0)) / 12.0, -1.0), 0.08));
    col = mix(col, tR ? cGreen : cTrack, aaFill(sdTurnArrow((cp - vec2( 86.0, 58.0)) / 12.0,  1.0), 0.08));

    // 3e. Telltale rail (y = +60): High Beam, Handbrake, ABS, Low Fuel, Engine Temp/Damage
    col = mix(col, ((fl & (1u<<4))!=0u) ? cBlue  : cTrack, aaFill(sdHighBeam((cp - vec2(-42.0, 58.0)) / 10.0), 0.08));
    col = mix(col, ((fl & (1u<<6))!=0u) ? cRed   : cTrack, aaFill(sdHandbrake((cp - vec2(-14.0, 58.0)) / 10.0), 0.08));
    // + ABS (x=+14, cAmber on bit7), Fuel (x=+42, cAmber on bit8, blinks < 0.07), Temp/Dmg (x=+136, cRed on bit9/10)

    // 3f. Fuel & Engine Temp hairline bars (flanking lower strip y=-62)
    float fuelW = clamp(uHudVeh.x, 0.0, 1.0);
    float tempW = clamp((uHudVeh.y - 50.0) / 80.0, 0.0, 1.0);
    // draw 70x4 px bar at (-186, -62) for fuel, (+186, -62) for temp (turns cRed > 112C)
    // + ODO / TRIP / HH:MM rendered via drawInt() along y = -62!
    return col;
}
```

**Integration point in `effect.glsl`:**
1. Keep the three early-return sprite blocks (`size.x == 600.`, `900.`, `220.`) untouched.
2. Call `outColor = vec4(drawCockpitHud(graded * (1. - .32 * contact(uv)), gl_FragCoord.xy), 1.);` at line 78 so reflections, motion blur, RT lighting, grading, and contact-shadow AO **never** distort or darken the gauges.
3. Optional typography upgrade: generate a single tiny `magick` label atlas (same pattern as `guide.py`, using `NotoSans-Bold.ttf`) containing static micro-labels (`km/h`, `MPH`, `AUTO`, `MAN`, `ABS`, `ODO`, `TRIP`, `F`, `E`, `H`, `C`, `R`, `N`, `P`) on texture unit 3 for razor-sharp legends while keeping needles, arcs, digits, wheel, and icons procedural SDF.

**Resolution support fix needed in `renderer.c` + `effect.glsl`:**
- Replace hardcoded `vec2(1920,1080)` in `effect.glsl:23` with `uHudView.xy`.
- If the game window runs at native `1280x720` without upscaling to `1920x1080`, pass actual viewport `(outW, outH)` into `uHudView.xy`. Under the current `renderer.c:154` pipeline (`1280x720` game frame EASU-upscaled into a `1920x1080` viewport), pass `(1920, 1080)`.

### 2.6 Toggle Controls (Zero Conflict with Existing Bindings)

Existing pad bindings (`guide.py` / `mcb.py`): `A=0 (Handbrake)`, `B=1 (Look back)`, `X=2 (Horn)`, `Y=3 (Camera)`, `Back/View=4`, `Guide=5`, `Start=6`, `L3=7`, `R3=8`, `LB=9 (Shift-)`, `RB=10 (Shift+)`, `D-pad=11..14`.

Recommended non-conflicting toggles handled in our DLL (`driving.h` `button()` / `updateCar()`):
- **Gamepad:** `Back/View` (button id `4`) **edge press** cycles `hudMode`: `Off -> Compact -> Full Cockpit -> Off` (when entering Full Cockpit, also force `DashCam` via §1.8 Option B; leaving restores `NearCam`/`FarCam` or previous `camKind`). **Or** `R3` (button `8`) if `Back/View` is preferred for map.
- **Auto-follow stock dash camera:** whenever `camKind == 3` (`DashCam`) and user hasn't explicitly forced `Off`, automatically promote `hudMode = 2` (Full Cockpit). When cycling `Y` out of `DashCam` to `NearCam`/`FarCam`, automatically drop back to `Compact` (or `Off` if user toggled off).
- **Keyboard:** **`F8`** or **`V`?** (avoid `V` = `IOID_XVIEW`, avoid `C` = `IOID_CAM`, avoid `D` = `IOID_DASH`, avoid `F1/F2/F4/F5/F6/F9` = game keys!). **`F10`** (unused in `game.cpp`!) toggles `hudMode`, **`F8`** toggles cockpit camera + overlay. Read via `user32!GetAsyncKeyState` (add `user32.dll` + `GetAsyncKeyState@4` to `build.sh` `win.def`), gated on `!menu && lastSim` with rising-edge latch.
- **Agent / MCP control:** optionally expose a `hudMode` override bit in `agent.bin` (`flags` bit1/bit2 or `mcb.py` command).

---

## 3. Dependencies on `signals.h` & Interface Fields for the Lead to Wire

`signals.h` / `notes/signals.md` do **not exist yet** in this workspace (the sibling signals sub-agent has not written them yet). Below is the exact proposed consumer interface the lead should wire once `signals.h` and `vehicle.h` land:

| Cockpit Element | Source | Status / Fallback Until Wired |
|---|---|---|
| Speed (`km/h` + `mph`) | `mmCarSim::Speed` (`sim+6192`, `fabs`) | **Available now** |
| Tachometer `RPM` / `redline` | `mmEngine::RPM` (`sim+5864`), `MaxRPM` (`sim+5768`) | **Available now** (use `max(redline*1.15, 8000)` for gauge full-scale; `VPPANOZGT` uses `9000`) |
| Gear (`R`/`N`/`P`/`1..8`) + Auto/Manual | `mmTrans::CurrentGear` (`sim+6084`), `InPark` (`sim+6080`), `IsAutomatic` (`sim+5920`) | **Available now** |
| Handbrake telltale `(P)` | `mmCarSim::HandBrake > 0.05f` (`sim+6152`) | **Available now** |
| Damage bar & warning | `CurrentDamage / MaxDamageScaled` (`sim+6272 / sim+6292`) | **Available now** |
| Shift-up light (manual) | `!IsAutomatic && gear >= 2 && rpm > redline * 0.91f` | **Available now** (matches `driving.h:168`) |
| **ABS telltale** | `suspension.h` `absAmt` (`smooth(.68,1,brake) * smooth(4,14,kmh)`) — expose `static float absLevel;` | **Needs 1-line export from `suspension.h`** |
| **Odometer & Trip (`km`)** | Integrate `fabs(speed) * dt_s / 1000.0f` in `driving.h`; optional persist per-car | **Needs ~8 lines in `driving.h`** |
| **Clock (`HH:MM`)** | `GetLocalTime` (`kernel32.dll`, add to `win.def`) or elapsed race clock `agent->clock` | **Fallback: `agent->clock` (mm:ss); add `GetLocalTime` for real wall clock** |
| **Camera kind / dash detect** | `readCamKind(player)` (§1.8) | **Verified offsets ready to paste** |
| **Steering wheel visual angle** | `vehicle.h` real steering-wheel angle (preferred) or `F(s, 6156) * 3.66519f` fallback | **Fallback available now; reconcile sign with `vehicle.h`** |
| **Turn L / Turn R / Hazard / Flasher** | **`signals.h`** (proposed fields: `sigTurnLeft`, `sigTurnRight`, `sigHazard`, `sigBlinkOn`) | **Blocked on `signals.h` — leave bits 1,2,3,17 = 0 until merged** |
| **High beam / Low beam** | **`signals.h`** (proposed fields: `sigHighBeam`, `sigLowBeam`) | **Blocked on `signals.h` — leave bits 4,5 = 0 until merged** |
| **Fuel (`0..1`) & Low-fuel** | `vehicle.h` fuel tank model (if added) | **Not in stock engine; stub to `1.0f` until `vehicle.h` provides it** |
| **Engine coolant temp (`°C`)** | `vehicle.h` thermal model (if added) | **Not in stock engine; stub to `90.0f` (or simple RPM/damage heuristic) until `vehicle.h` provides it** |

*(Note: verify whether `signals.h` also wants to emit dashboard relay clicks / audio — out of scope here, just flag the shared `sigBlinkOn` phase so our green arrows stay in sync with exterior blinkers and clicking audio.)*

---

## 4. Actionable Implementation Steps (for the Lead)

1. **Telemetry & camera detection (`driving.h`, `suspension.h`, `agent.h`, `mcb.py`):**
   - Export `absLevel` from `suspension.h` (compute inside `haptics()`).
   - Add `readCamKind(player)` + `camKind`/`camIndex` change logging (`SDL_Log`) in `updateCar()`.
   - Replace `U pad[20]` at `agent.h:176..255` with the struct extension in §2.3 (keeps `sizeof(Agent)==256`) and update `FMT` in `mcb.py`.
   - Wire `odometerKm`, `tripKm`, `wheelAngleRad`, `damageFrac`, `maxRpmScale`, `clockSec`, and stubbed `fuel01=1.0f`, `engineTempC=90.0f`, and `COCKPIT_*` flags (leaving `signals.h` bits ready).
2. **Cockpit camera toggle & stock mesh hide (`driving.h`, `build.sh`):**
   - Bind pad `Back/View` (button 4) edge-press (and optional `F8`/`F10` via `user32!GetAsyncKeyState@4` in `win.def`) to cycle `hudMode` (`Off -> Compact -> Cockpit -> Off`).
   - In Cockpit mode, switch to `&DashCam` (`ViewCS->SetCurrentCam` at `image+0xdb5d0` after guarding `InAutoCam`/`InPreRaceCam`/`WideFov`/`CameraMode`), set `MMSTATE.DashView=1`, and clear `DashView.node_flags_ &= ~1` (re-assert each frame so `Reset()` never pops the blurry 1999 3D dash back on). For `VPFER`/`VPMTRUCK` (missing `*_DASH.POVCAMCS` / BMS meshes), never invoke stock `ToggleDash` or draw stock `DashView` — use `&PovCam` or override `DashCam.Offset`.
3. **GLSL instrument layer (`renderer.c`, `effect.glsl`):**
   - Pass uniforms `location=2..6` (`uHudView`, `uHudMotion`, `uHudDrive`, `uHudVeh`, `uHudDist`) with existing `glUniform4f`.
   - Add SDF primitives + `drawCockpitHud()` to `effect.glsl`, invoked strictly on the main scene path **after** `graded * (1 - .32 * contact(uv))`.
   - Add micro-label helpers for `R`/`N`/`P` and (optionally) a `guide.py`-style `NotoSans` label atlas on unit 3.
   - Compile-check shader with `glslangValidator -S frag build/effect.frag` and DLL with `build.sh`.
4. **Reconcile & verify live:**
   - Wire `signals.h` bits (`TURN_L`, `TURN_R`, `HAZARD`, `HIGH_BEAM`, `LOW_BEAM`, `BLINK_PHASE`) and `vehicle.h` (`fuel01`, `engineTempC`, `realSteeringRad`).
   - Live-test on `VPBUG`, `VPBUS` (indoors + outdoors), `VPPANOZGT` (`9000 RPM` scale), `VPFER` (no crash), day & night, `1280x720` & `1920x1080`, verifying wheel rotation sign matches steering direction (`+` = CCW left) and `coach`/`hints` bars never collide with the cluster.

---

## 5. Verification Status (Verified vs Unverified)

- **Verified statically (disassembly + source + `core.ar`):** `mmPlayer` layout (`CameraMode`, `Car.Model`, `Hud.DashView`, `ViewCS`, `CarCams[0..5]`, `CamIndex`, `PovCam`, `DashCam`, `Speed`, `Steering`), `mmViewCS` fields, `MMSTATE` view offsets, `ToggleCam` cycling `0->1->2->0` only, `ToggleDash` guards & `WideFov`/`CameraMode`/`CAR_FLAG_LARGE` blockers, no `GameMode` restrictions, `DashMesh`/`GearMesh`/`WheelMesh` missing null checks in `mmDashView::Cull`, `CAR_FLAG_R_FENDER` `0x2000` bug in `mmCarModel::Draw`, `WheelLCS` rotation formula (`-(Player->Steering * WheelFact)`), all 12 `VP*` `core.ar` asset matrices & `TUNE` values, `asCamera::SetView` Hor+ FOV math, `Open1560.exe` SDL3 import list, `agent.h` free `pad[20]` bytes (`176..255`).
- **Unverified / requires live or sibling confirmation:**
  - Exact visual sign of `mmCarSim::Steering` vs `WheelLCS` CCW/CW rotation (depends on camera/Z-axis handedness — confirm live in one turn).
  - Exact ABI / side effects of calling `ViewCS->SetCurrentCam(&DashCam)` directly from `present()` without a `MakeActive` flicker (test live; fallback is calling `ToggleDash` after verifying `DashMesh/GearMesh/WheelMesh != 0`, then clearing `DashView.node_flags_`).
  - `user32!GetAsyncKeyState` vs `SDL_GetKeyboardState` from `base.dll` under Wine (not tested here).
  - `signals.h` and `vehicle.h` exact symbol names/units (not present in workspace yet).
  - Whether any custom `players/*.cfg` overrides `IOID_DASH` gamepad mapping at runtime.
  - Shader FPS impact under Wine + Zink at `1920x1080` (bounding-box early exit keeps it low; benchmark live).
