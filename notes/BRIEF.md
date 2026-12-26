# Midtown Madness Remix — shared engineering brief

Working dir (this scratch folder) is the mod source. Live build goes to
`~/Games/MidtownMadness/remix` (only the lead agent touches it / launches the game).

## What this is
Midtown Madness (1999, Win32 32-bit, Open1560 build 104 binary under Wine + Zink OpenGL->Vulkan).
We inject a 32-bit Windows DLL (`SDL3.dll`, built from `renderer.c` + headers) in front of the
game's SDL calls and read/write the player's `mmCarSim` through fixed offsets from the public
`.map`/`.pdb`. The game is being turned into a **realistic driving simulator** (driver training,
international driving permits, racer assessment): 1:1 control feel, true-to-life vehicle dynamics,
realistic damage, turn signals/lighting/horn, cockpit view, better NPC traffic/racers, realistic
haptics on gamepad, later steering wheel support. Retro graphics are fine; physics/feel is the point.

## Hard constraints for sub-agents
- Only create/edit the files assigned to you. Do NOT touch `driving.h`, `suspension.h`, `agent.h`,
  `renderer.c`, `effect.glsl`, `lighting.*`, `build.sh`, `mcb.py`, `coach.h`, `guide.py`, `README.md`,
  or anything under `~/Games/MidtownMadness/remix`. Do not launch, kill, or focus the game.
- Put files in this working dir (or `notes/`). Host tests must compile and pass with
  `gcc -O2 -Wall -Wextra ... -lm` on Linux x86_64.
- Any header that the lead later includes in the DLL must be freestanding 32-bit-friendly C:
  no libc includes/malloc/math.h; use `float`, `int`, `unsigned`, `Byte`, `U` typedefs supplied by
  `driving.h`; provide your own `sqrtf`-style helpers or name them with a unique prefix
  (`vehSqrt`, `dmgAbs`, ...) to avoid clashing with existing helpers in `driving.h`
  (`absolute`, `bounded`, `vSin`, `vCos`, `smooth`, `F`, `I`, `PTR`). Prefer `static` functions and
  a `#ifndef VEHICLE_H` guard, and make them testable when `VEH_HOST_TEST` is defined.
- No new external dependencies. Pure Python stdlib only.
- Truthfulness: if something is unverified or blocked, say so explicitly in your final report.

## Existing mod files (read them as needed)
- `driving.h` — DLL entry hooks: `axis()`, `button()`, `motors()`, `present()` in `renderer.c`;
  `updateCar()` samples `mmCarSim` every presented frame, handles hotplug pad, haptics pulses, telemetry.
- `suspension.h` — samples wheel travel/slip, mixes haptics (speed bed, engine, brakes+ABS, slide,
  shifts, kerbs, impacts) into one low/high motor stream.
- `agent.h` + `mcb.py` — 256-byte shared page `remix/agent.bin` (telemetry seqlock + virtual pad);
  `mcb.py state|serve|mcp|drive` gives agents HTTP/MCP/CLI control; `mcb.py` has `D3Client` calling
  `http://127.0.0.1:9931` (`systemone`) and an `Autopilot` thread.
- `renderer.c` — wraps `SDL_GL_SwapWindow`; captures the game frame, runs `effect.glsl`
  (FSR1 EASU upscale + composite with `light.bin` RT output), draws hint/coach bars via textures.
- `lighting.cpp/.comp/.h` — Vulkan compute ray-traced lighting (`light.bin`), run by `./lighting` process.
- `carpack.py` / `vehicle.h` — being created by the vehicle-dynamics sub-agent.
- `coach.h` + `guide.py` — Python-generated tips strip + `advice()` coaching text.
- `tune.py`, `materials.py`, `geometry.py`, `unpack.py` — texture/material/scene preprocessing.
- `ares.py` — reads Midtown Madness `.ar` archives (`entries(data)` -> (name, offset, size)).
- pristine game data: `~/Games/MidtownMadness/game/core.ar`, `ui.ar`, `1560.ar` (copies in `remix/`).

## Runtime memory layout the DLL relies on
- `simulation()` in `driving.h`: manager = `[image+0x28dbc0]`; game = `[manager+32]`;
  player = `[game+32]`; `s = player + 56 + 80` is `mmCarSim*`. Validity: `I(image,0x2d4858+276)==-1`
  and self-pointers `[s+5884+32]==s`, `[s+5760+116]==s`. `image` = module base (0x400000).
- Offsets in `s` (bytes, absolute from `s`):
  - ICS: World.m2 (forward axis, driving direction is -m2) 184, m3 (position) 196,
    LinearVelocity (world, m/s) 284, AngularVelocity 296 (`y` at 300 rad/s).
  - `mmCarSim`: Brakes 6148 (0..1), HandBrake 6152, Steering 6156 (stock: normalized command,
    + = left; road-wheel angle = Steering * wheel SteeringRatio), Mass 6188, Speed 6192 (m/s),
    CurrentDamage 6272, MaxDamageScaled 6292.
  - Wheels: `s + 2376 + 616*i` for i=0..3 (FL, FR, BL, BR): suspension travel/position +472,
    on-ground flag `I(wheel,496)`, slip values +528, +532 (float).
  - `mmEngine` base 5760: MaxHorsePower 5760, OptRPM 5764, MaxRPM 5768, GCL 5772, HPScale 5776,
    EngineMass 5780, MaxRotationSpeed 5784, OptRotationSpeed 5788, TorqueDropoff 5792,
    MaxTorque 5796, PullUpModifier 5800, BreakDownModifier 5804, PrevGearRPM 5808,
    GearChangeTime 5812, ChangingGear 5816, Throttle 5852 (0..1), RotationSpeed 5860, RPM 5864,
    Horsepower 5868, Torque 5872, CarSim 5876, Trans 5880.
  - `mmTransmission` base 5884: CarSim 5916, IsAutomatic 5920, Clutch 5924, UpshiftThreshold 5928,
    DownshiftThreshold 5932, NumGears 5936 (forward gear count = ManualNumGears), GearRatios[8]
    5940..5971 (index 0=reverse, 1=neutral(0), 2..=forward; already include final drive),
    UpshiftRPM[8] 5972, DownshiftRPM[8] 6004, ManualGearRatios[8] 6036, ManualNumGears 6068,
    DownshiftBias 6072, GearChanged 6076, InPark 6080, CurrentGear 6084 (0=R,1=N,2+=forward),
    TimeInGear 6088, GearChangeDelay 6092.
  - DrivetrainType (0=RWD, 1=FWD) at offset from header `mmCarSim` (see `source/code/midtown/mmcar/carsim.h`).
- Source headers (real struct layouts, most cpp are stubs):
  `~/Games/MidtownMadness/source/code/midtown/` (`mmcar/*.h`, `mmgame/*.h`, `mmai/*`, `mmrace/*`,
  `mmcamcs/*`, `agiworld/*`, etc.). `mmgame/dash.cpp` is a real 140-line source.
- Disassembly helper pattern used before: extract `.text` of `remix/Open1560.exe` to
  `/tmp/opencode/text.bin` (already there, raw section starting at VA 0x401000, image base 0x400000)
  and run `objdump -D -b binary -m i386 -M intel --adjust-vma=0x401000 --start-address=0x... --stop-address=0x... /tmp/opencode/text.bin`.
  Symbol lookup: parse lines of `remix/Open1560.map` (`0001:000645e0 ?UpdateICSParams@mmCarSim@@QAEXXZ 004655e0 f game.obj`).
  MSVC thiscall: `ecx` = this. Float args on stack; returns in st(0)/eax.

## Sign conventions used throughout
- `e_f = -ICS.World.m2` (unit forward), `e_l = cross(e_f, up)` (unit left).
- `r_left = -AngularVelocity.y` (positive = yaw left). `d e_f/dt = r_left * e_l`.
- Body velocity: `vLong = v · e_f`, `vLat = v · e_l` (positive = sliding to the left / right? — NOTE:
  verify in code: `mcb.py` reports `lateral_speed > 0` when velocity points to the RIGHT of the nose
  in a left turn because of sign of cross product chosen there; pick one and document it clearly).
- Ackermann: δ_left > 0 for left turn. Yaw moment `M = a*Fyf*cos(δ) - b*Fyr`.
- Stock steering feel problems reported by user: "steering is very hard, doesn't feel realistic".
  Current DLL hack applies `mag - (mag*(32768-mag)/32768) * (18 + steerSpeed*20) / 100` cubic shaping
  to the stick; this is to be replaced by the realistic model.

## Game data already extracted
- `/tmp/opencode/cars.json` — parsed `TUNE/VP*.MMCARSIM` for 23 variants (keys: Mass, CG, HP,
  OptRPM, MaxRPM, GCL, DrivetrainType, Gears, NumGears, Drag, Downforce, MaxDamage, Wheels{FrontLeft,
  BackLeft: Spring, Damping, SteeringRatio, BrakeRatio, StaticFriction, OptimumSlipPercent,
  StaticFric, SlidingFric, SuspensionLimit}).
- `/tmp/opencode/user-play-1.json` — live telemetry recorded from physical-pad play.
- `TUNE/VEHICLESTATS.CSV` in `core.ar`: Bug 240hp/124mph/600k/1300kg; F350 800/114/1M/3300;
  Panoz Roadster 450/190/500k/1200; Caddi 400/139/700k/1600; Freightliner 1000/116/2M/4000;
  Bus 400/91/2M/8310; Cop Car 400/145/700k/1300; Panoz GT 690/240/900k/1400; 68 Mustang
  400/145/700k/1300; 99 Mustang 400/145/700k/1300.
- 12 player vehicles: VPBUG=VW New Beetle, VPBULLET='68 Ford Mustang Fastback, VPBUS=City Bus,
  VPCADDIE=Cadillac Eldorado, VPCOP=Ford Mustang Cruiser, VPFER=(unreferenced in ui.ar, 1200kg,
  450hp, GCL .12, 6 gears, front SR .4?), VPFORD=Ford F-350, VPMTRUCK=(unreferenced, 5000kg, 800hp),
  VPMUSTANG99='99 Ford Mustang GT, VPPANOZ=Panoz Roadster, VPPANOZGT=Panoz GTR-1, VPSEMI=Freightliner.
- D3 decision endpoint: `http://127.0.0.1:9931` (a local `systemone` service, CPU).
