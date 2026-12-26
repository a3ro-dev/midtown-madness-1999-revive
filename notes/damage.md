# Realistic Damage Physics & Consequences Model (`damage.h`)

## 1. Stock Midtown Madness Damage Findings

Reverse-engineered from Open1560 source headers (`mmcar/car.h`, `mmcar/car.cpp`,
`mmcar/carsim.h`, `mmcar/carmodel.h`, `mmcar/wheel.h`, `mmeffects/damage.h`,
`mmphysics/bound.h`, `mmphysics/inertia.h`, `mmgame/dash.cpp`, `mmgame/player.cpp`,
`mmgame/game.cpp`) and disassembly of `/tmp/opencode/text.bin` using
`~/Games/MidtownMadness/remix/Open1560.map` + PE constants from `Open1560.exe`.

### 1.1 Key stock offsets in `mmCarSim` (`s = player + 56 + 80`, size `0x1FAC`)

| Offset | Field | Type | Meaning / stock behavior |
|---:|---|---|---|
| `0x0070` (112) | `ICS.Matrix` | `Matrix34` | Local-to-parent (`m1.y` at `0x80` checked `< 0` for flipped car) |
| `0x00A0` (160) | `ICS.World` | `Matrix34` | `m0`=`0xA0` (right), `m1`=`0xAC` (up), `m2`=`0xB8`/184 (back; fwd = `-m2`), `m3`=`0xC4`/196 (pos) |
| `0x0320` (800) | `Dimensions` | `Vector3` | Box extents `(x, y, z)` used for smoke/explosion offsets |
| `0x0948` (2376) | `FrontLeft` | `mmWheel` | Stride `0x268` (616 B): FL=`0x948`, FR=`0xBB0`, BL=`0xE18`, BR=`0x1080` |
| `wheel+0x44` | `Matrix.m3` | `Vector3` | Wheel local offset relative to `ICS` |
| `wheel+0x1C8` | `Wobble` | `float` | Visual wheel tilt angle written by `UpdateDamage` |
| `wheel+0x1D8` | `Suspension` | `float` | Travel/position (472) |
| `wheel+0x1F0` | `OnGround` | `int` | Ground contact flag (496) |
| `wheel+0x208` | `TireResistance` | `float` | Rolling resistance field (520) |
| `wheel+0x20C` | `RotationSpeed` | `float` | Wheel angular speed rad/s (524) |
| `wheel+0x210/214` | `Lat/LongSlipPercent` | `float` | Slip ratios (528, 532) |
| `wheel+0x234/238` | `FricMultiplier/SteerMultiplier` | `float` | Per-wheel multipliers (564, 568) |
| `0x17EC` (6124) | `HasCollided` | `int` | Set to `1` in `IMPACTCB`, cleared to `0` at end of `mmCarSim::Update` |
| `0x185E` (6238) | `EnableDamage` | `i16` | Non-zero enables damage accumulation and `UpdateDamage()` call |
| `0x1878` / `0x187C` | `Model` / `Car` | ptrs | `mmCarModel*` and `mmCar*` |
| `0x1880` (6272) | `CurrentDamage` | `float` | Scalar cumulative impulse magnitude (`N*s`) |
| `0x1884` / `0x1888` | `SmokePtx` / `SmokeParticleFraction` | `float` | Hood smoke particle accumulator |
| `0x188C` / `0x1890` | `MaxDamage` / `MedDamage` | `float` | Base tune values (`MedDamage = 0.33 * MaxDamage`) |
| `0x1894` / `0x1898` | `MaxDamageScaled` / `MedDamageScaled` | `float` | Scaled by `GlobalDamageScale` (`0x665684` = `1.45f`) |
| `0x189C` (6300) | `DamageSmokeOffset` | `Vector3` | Base hood smoke point |
| `0x18B4` (6324) | `Damage` | `float` | Normalized `[0, 1]` damage above `MedDamageScaled` |
| `0x195C` / `0x1D38` | `SmokeParticles` / `SmokeRule` | obj | Particle emitter & birth rule (`+0x20` = pos, `+0x9C/+0xA0` = switch) |
| `0x1E74` (7796) | `ExplosionRule.Position` | `Vector3` | Written each frame by `UpdateDamage` |
| `0x1F04` (7940) | `Exploded` | `int` | Set to `1` by `mmCarSim::Explode()` |

Note: `mmCar::Sim` sits at offset `0x50` inside `mmCar`, so `mmCar::Impact` accesses
`EnableDamage` at `mmCar+0x18AE`, `CurrentDamage` at `mmCar+0x18D0`, and
`MaxDamageScaled` at `mmCar+0x18E4`.

### 1.2 Exact collision -> accumulation path

1. **`asBound::Impact` (`0x4C6730..0x4C706A`)** computes the impulse vector `J`
   (`[ebp-0x1C]`, in `N*s`), passes `energy = Vector3::Mag(J)` (`0x521CB0`) to
   `asBound::Callback` (`[asBound+0x30]`). Thus stock **`energy` is impulse
   magnitude `|J|` (kg·m/s), not kinetic energy in Joules.**
2. **`IMPACTCB` (`0x4638E0..0x463937`)**:
   - Reads `audio_id = otherBound ? otherBound->AudioId (offset +0x38) : 0`.
   - Calls `mmStuck::Impact()` (`this = sim + 0x3E4`, `0x472520`).
   - Sets `sim->HasCollided = 1` (`[sim+0x17EC]`).
   - ORs `sim->AeroCollide.Flags |= 1` (`[sim+0x784]`).
   - Calls `mmCar::Impact(isect, velocity, energy, audio_id, impulse)` (`0x563D90`).
3. **`mmCar::Impact` (`0x563D90..0x564165`, matches `mmcar/car.cpp`)**:
   - Early out if `Splash.IsNodeActive()`.
   - Computes `deflection = -(velocity · isect->Normal)` and car-local hit point
     `where = isect->Position ^ Sim.LCS.World.FastInverse()`.
   - If `Sim.EnableDamage` (`short` at `sim+6238 != 0`):
     - **Adds `Sim.CurrentDamage += energy` only when `deflection > 4.0f` m/s** (`0x6237AC`).
     - Calls `Model.ApplyDamage(where, 0.5f)` (`0x46A2B0` -> `mmDamage::Apply`, `0x4E1F70`)
       when `energy >= MaxDamageScaled * 0.005f` (`0x62BDCC`). `mmDamage` only swaps
       texture indices via `remap_[24]` (no mesh deformation, no physics).
   - If `energy > 10000.0f` and `audio_id == 9`, fires `Sim.OnImpact.Call()`.
   - Force feedback scales `sqrt(energy) * 0.01f` when `SpeedMPH > 5.0f` (with decay
     `100.0f * dt` and impulse angle from car-local impulse vector).
   - Sparks (`abs_deflection > 0.25f`, `audio_id` in `{1, 9}`).
   - **Visual part ejection**: when `energy > 300.0f` and `CurrentDamage > MaxDamageScaled`,
     emits shards and calls `mmCarModel::Impact(&where)` (`0x468CA0`). That finds the
     closest wheel bit (`0x200..0x1000` for FL/FR/BL/BR) and tests `SpeedMPH`:
     - `>= 120` mph (`0x615BD0`): ejects all parts (`mask = 0x7E00`: FL/FR/BL/BR wheels + L/R fenders)
     - `>= 80` mph (`0x615BD4`): ejects all parts except closest (`~closest & 0x7E00`)
     - `>= 45` mph (`0x615BD8`): ejects closest part only (`closest`)
4. **`mmCarSim::Update` (`0x465E13..0x465E6B`)**:
   - Calls `UpdateDamage()` only if global flag `[0x8C4E44]+0x158 != 0` AND
     `EnableDamage` (`short` at `sim+0x185E`) `!= 0`.
   - Checks `ICS.Matrix.m1.y` (`[sim+0x80]`): if `>= 0` (upright) **and**
     `CurrentDamage >= MaxDamageScaled`, calls `RestoreImpactParams()` (`0x564D40`);
     otherwise calls `SetHackedImpactParams()` (`0x564D60`, zeroes elasticity and sets
     friction `2.0f` on the flipped/unwrecked state).
5. **`mmCarSim::UpdateDamage` (`0x4661D0..0x466468`)**:
   - Normalized damage:
     `Damage = clamp((CurrentDamage - MedDamageScaled) / (MaxDamageScaled - MedDamageScaled), 0.0f, 1.0f)`
     where `MedDamageScaled = 0.33 * MaxDamage * 1.45` and `MaxDamageScaled = MaxDamage * 1.45`.
   - Smoke bucket: `ebx = (int)ceil(Damage * 4.0f)` (`0..4`). For `ebx` in `1..4`, writes
     `{1, 0, 3, 2}` into `SmokeRule+0x9C` and `+0xA0`, transforms `DamageSmokeOffset`
     (with a player cockpit-view shift of `-0.3 * Dimensions.x` randomly sign-flipped),
     accumulates `SmokeParticleFraction += ParticleMultiplier * 0.8` (wait: constant
     `0x615AF8 = -0.8`, subtracting negative = `+0.8`), and blasts `SmokeParticles` when
     `EnableSmoke != 0`.
   - Wheel visual wobble (purely cosmetic `RotateLocal` in `mmWheel::Update` at `0x474E52`):
     `S = 1.0 - clamp(|FL.RotationSpeed| * sim_dt * (2/pi), 0.0, 1.0)`
     `W = S * Damage`
     - `FL.Wobble = BL.Wobble = 0.05 * W`
     - `FR.Wobble = BR.Wobble = 0.35 * W` (asymmetric in stock!)
   - Writes `ExplosionRule.Position` = `ICS.Matrix.Dot((0, 1.5 * Dimensions.y, -0.25 * Dimensions.z))`.
6. **`mmCarSim::Explode` (`0x465FE0..0x4660BD`)**:
   - One-shot guard on `Exploded` (`0x1F04`). Sets `Exploded = 1`,
     `CurrentDamage = 1.5 * MaxDamageScaled`, calls `EjectWheels(0x7E00)`, emits all
     shards, blasts 20 explosion particles, and calls `mmDamage::Reset(1)` on both LODs.
7. **`mmCarSim::Reset` (`0x465610`), `mmCar::Reset` (`0x564670`), `mmCar::ClearDamage` (`0x563C00`), `mmCarModel::ClearDamage` (`0x46A1C0`)**:
   - Zeroes `CurrentDamage`, `Damage`, `SmokeParticleFraction`, `Exploded`, wheel
     `RotationSpeed`/`Wobble`, restores `CAR_FLAG_*` bits `0x7E00`, restores wheel
     `Flags |= 1`, calls `mmDamage::Reset(0)` and `RestoreImpactParams()`.
   - **`mmCarSim::SetGlobalTuning` (`0x4058E0`) is a no-op (`ret 0`) in this build.**
8. **`mmPlayer::UpdateRegen` (`mmgame/player.cpp:35`)**:
   - Regenerates `CurrentDamage` at `MaxDamageScaled * 0.015 * dt` whenever speed² > 25
     (> 5 m/s = 18 km/h). A realistic damage model must therefore **ignore negative
     `CurrentDamage` deltas** (monotonic damage) and only reset on an explicit car/race
     reset or repair action.

### 1.3 Why stock damage feels arcade
Stock Midtown Madness applies **zero physics penalties** from damage: engine power,
gearbox, steering alignment, brake balance, wheel grip, rolling drag, suspension rates,
aero drag, and coolant temperature are all completely unchanged from 0% to 99.9% damage.
Even visually ejected wheels stay simulated identically inside `mmWheel::Update`.

### 1.4 Reference `cars.json` ranges (player variants)
- `VPBUG`: 1300 kg, 240 hp, `MaxDamage = 600000`, FWD, CG `[0, -0.07, -0.01]`
- `VPPANOZ`: 1300 kg, 450 hp, `MaxDamage = 350000`, RWD
- `VPPANOZGT`: 1400 kg, 690 hp, `MaxDamage = 600000`, RWD
- `VPMUSTANG99` / `VPCOP`: 1500 kg, 320/360 hp, `MaxDamage = 700000`, RWD
- `VPBULLET` / `VPCADDIE`: 1900 kg, 360/300 hp, `MaxDamage = 750000/700000`, RWD/FWD
- `VPFORD`: 3200 kg, 390 hp, `MaxDamage = 5000000`, RWD
- `VPSEMI`: 4500 kg, 600 hp, `MaxDamage = 10000000`, RWD
- `VPBUS`: 9910 kg, 600 hp, `MaxDamage = 10000000`, RWD

(Because `CurrentDamage` is `|J|`, stock `VPBUG` takes ~`600000 * 1.45 / 1300 ≈ 669 m/s`
cumulative delta-v without attenuation — unrealistically spongey.)

---

## 2. Model Design & Equations (`damage.h`)

`damage.h` is **100% freestanding C** (no libc headers, no `math.h`, no `malloc`).
All functions are `DMG_FN` (`static inline __attribute__((unused))` on GCC/Clang) and
all symbols use `dmg` / `Dmg` / `DMG_` prefixes. Verified with:
- Host Linux x86_64: `gcc -O2 -Wall -Wextra -Werror`
- Host freestanding: `gcc -O2 -Wall -Wextra -Werror -ffreestanding -nostdlib`
- Game DLL target: `clang --target=i686-windows-msvc -Os -ffreestanding -fno-stack-protector -Wall -Wextra -Werror`

### 2.1 Coordinate frame & sign conventions (SI units)
Car-local frame anchored at CG:
- `x`: **+RIGHT** (`dot(world, ICS.World.m0)`) — matches `mcb.py`'s `lateral_speed`
- `y`: **+UP** (`dot(world, ICS.World.m1)`)
- `z`: **+FRONT** (`dot(world, -ICS.World.m2)`)

Wheel indices match `mmCarSim`: `0=FL, 1=FR, 2=BL, 3=BR`.
Signed effect conventions:
- `steeringOffset > 0`: pulls **RIGHT** (`< 0` LEFT). **Negate when writing `VehInput.steer` or `mmCarSim::Steering` (where `+` is LEFT).**
- `brakeBiasShift > 0`: pulls **RIGHT** under braking (left brakes weaker); `< 0` pulls **LEFT**.
- `toeOffset[i] > 0`: toe-in; `camberOffset[i] > 0`: positive camber (top tilted outward).

### 2.2 Rigid-body collision equations
Given `closingVel = v_car - v_other` (car-local m/s), `contactOffset = r` (m from CG),
`normalOutward = n` (unit outward toward obstacle; inferred from bounding-box face if zero),
and `otherMass = m2` (`<= 0` for static wall/kerb):

- Normal/tangential split:
  - $v_n = \max(0, \mathbf{v} \cdot \mathbf{n})$
  - $\mathbf{v}_t = \mathbf{v} - v_n \mathbf{n}$, $v_t = |\mathbf{v}_t|$
  - Noise floor: ignore if $v_n < 0.35$ m/s and $v_t < 1.5$ m/s.
- Rotational lever arm $\boldsymbol{\tau} = \mathbf{r} \times \mathbf{n}$ and effective mass:
  - $m_{\text{eff}}^{-1} = \frac{1}{m_1} + \frac{\tau_x^2}{I_p} + \frac{\tau_y^2}{I_y} + \frac{\tau_z^2}{I_r} + \frac{1}{m_2}$
  - Box inertias default to $\frac{1}{12} m (a^2 + b^2) \cdot 0.88$.
- Restitution $e(v_n) = \text{lerp}(0.35, 0.08, \text{smoothstep}(2, 12, v_n))$ (elastic taps, plastic crashes).
- Normal impulse $J_n = (1 + e) m_{\text{eff}} v_n$, CG delta-v $\Delta v = J_n / m_1$.
- Plastic crush energy $E_{\text{crush}} = \tfrac{1}{2} m_{\text{eff}} (1 - e^2) v_n^2 \cdot \text{hardness}$ (Joules).
- Scrape friction impulse $J_t = \min(\mu J_n, m_{\text{eff}} v_t)$, $E_{\text{scrape}} = \tfrac{1}{2} J_t v_t$ ($\mu = 0.35$ default).
- Specific deformation energy (mass-normalized):
  - $e_{\text{spec}} = E_{\text{crush}} / (m_1 \cdot \text{ruggedness})$, $s_{\text{spec}} = E_{\text{scrape}} / (m_1 \cdot \text{ruggedness})$ (J/kg).
  - Default `ruggedness = 1.0` for `m <= 1800 kg`, scaling as $(m/1300)^{0.25}$ clamped `[1.0, 1.55]` for trucks/buses.

### 2.3 Subsystem damage thresholds & consequences

| Subsystem | Energy threshold (`J/kg` weighted) | Rate denominator | Consequence |
|---|---:|---:|---|
| Bodywork (`bodyZone[6]`, `body`) | `eSpec > 0.35` or `sSpec > 0.6` | `145` / `160` | Aero drag up to `+0.45`, downforce down to `0.45x` |
| Structure / Write-off | `eSpec > 6.0` | `215` | `integrity = 1 - structure`; `>= 0.995` sets `writtenOff = 1`, `enginePower = 0` |
| Radiator (cooling) | `eSpec * radZoneW > 14.0` | `100` | `> 0.20` leaks coolant; worsens cooling capacity |
| Engine block/mounts | `eSpec * engZoneW > 22.0` | `120` | Power derate `1.0 -> 0.12`, misfire roughness `> 0.35`, dead/seized at `>= 0.92` |
| Transmission | `eSpec * trZoneW > 18.0` | `135` | Efficiency `1.0 -> 0.35`, shift delay `1.0x -> 3.5x`, jammed `stuckGear` at `>= 0.78` |
| Steering rack | `eSpec * rackW > 10.0` | `135` | Persistent rack bias toward hit side, lock `1.0 -> 0.45x`, lash `0 -> 0.18` |
| Wheel suspension | `wEnergy > 3.5` | `30` | `springMul` `1.0 -> 0.30`, `damperMul` `1.0 -> 0.15` |
| Wheel alignment | `wEnergy > 3.8` | `32` | `toeOffset`, `camberOffset`, corner pull toward damaged wheel |
| Tyre / puncture | `wEnergy + 0.18*sSpec*w > 3.0` | `22` | `> 0.20` starts puncture leak, `> 0.35` immediate pressure drop, `>= 0.85` flat |
| Wheel brake | `wEnergy > 5.5` | `42` | Corner brake eff `1.0 -> 0.12`; L/R imbalance drives `brakeBiasShift` |
| Wheel hub lock | `wEnergy > 8.0` | `48` | Rolling/bearing drag ratio up to `0.85 * cornerWeight` |
| Wheel detach | `wEnergy > 65` (`prox > 0.5`) or write-off corner | — | `detached = 1`, `grip = 0.25`, `dragRatio >= 0.45`, `brakeEff = 0` |

Front/rear longitudinal chassis rails transmit `0.42 * sideW` (front) / `0.38 * sideW`
(rear) load to the adjacent axle corners; side sill hits transmit `0.24 * (0.4 + 0.6 * wProx)`.
Roof hits attenuate wheel transfer (`0.08x`); underbody hits amplify (`1.25x`).
`engineRear = 1` swaps engine/radiator weights so rear wall hits destroy a rear-mounted
engine while keeping the front radiator mostly vulnerable from the front.

### 2.4 Thermal & time-based model (`dmgStep`)
Exact exponential relaxation ($\alpha = 1 - e^{-h/\tau}$, unconditionally stable for any
`dt`, clamped to `[0, 0.25]` s):
- `coolantLevel` drains when `radiator > 0.20`, accelerated above `60°C` and `radiator > 0.65`.
- `coolantTempC` starts at `88°C`; healthy car holds `88..98°C` across idle to full load.
- Warning at `105°C`, thermal power fade starts `108°C` (down to `0.45x` at `125°C`),
  overheat stall latches at `125°C` and clears below `102°C` (coolant cooldown when stopped).
- Running near-dry (`coolantLevel < 0.15`) above `122°C` slowly damages `engine` (`+0.004/s`).
- Punctured tyres lose `tyrePressure` each frame; rolling below `0.35` pressure at speed
  shreds the tyre further.

---

## 3. Host Test Results (`damage_test.c`)

Compiled & executed with `gcc -O2 -Wall -Wextra -Werror damage_test.c -lm`:
**117 checks, 0 failures.** Also passed `gcc -ffreestanding -nostdlib` and
`clang --target=i686-windows-msvc -Os -ffreestanding -fno-stack-protector -Wall -Wextra -Werror`.

| Scenario (1300 kg `VPBUG` FWD) | `dv` (m/s) | `E_crush` (kJ) | `J_n` (kN·s) | Overall | Key consequences |
|---|---:|---:|---:|---:|---|
| Low-speed wall scrape (`v_n=1.2, v_t=10`) | 1.6 | 0.8 | 2.0 | 0% | `body=1%`, right zone only; eng/rad/tr/str/brk = 0%; `pwr=1.00`, `scrape>0.3` |
| Front 50 km/h wall (centered) | 15.0 | 124.6 | 19.5 | 50% | `eng=62%`, `rad=82%`, `str=56%`, `brk=20%`, `bdy=47%`, `pwr=0.38`, `pull=0.000`, `drag=+0.128` |
| Front 50 km/h wall (offset R 0.45 m) | 13.1 | 109.1 | 17.1 | 41% | `eng=52%`, `rad=70%`, `str=49%`, `pull=+0.175`, `lock=0.82`, `susp=[19,87,0,0]`, `brk=[9,57,0,0]`, `brkBias=-0.17` |
| Side T-bone L 50 km/h (1300 kg car) | 7.5 | 62.3 | 9.8 | 7% | `bodyL=38%`, `bodyR=0%`, `struct=17%`, `tr=9%`, `eng=0%`, `pull=-0.002` |
| Rear shunt 50 km/h (1300 kg car) | 7.5 | 62.3 | 9.8 | 8% | `bodyRear=38%`, `susp=[0,0,22,22]`, `brk=[0,0,11,11]`, `eng=0%`, `rad=0%` |
| Kerb strike FR wheel (`t=0` → `t=10 s`) | 4.7 | 18.4 | 6.1 | 2% | `susp=24%`, `tyre=35%`, `p=1.00→0.75`, `grip=0.96→0.87`, `dragN=4→32 N`, `pull=+0.024→+0.040`, `eng=0%` |
| 8 escalating front hits | 25.4 | 380.0 | 33.0 | 91% | `writtenOff=1`, `engineDead=1`, `stalled=1`, `pwr=0.00`, `brk=50%` |
| 60 s post-front-hit (load, `0.9` thr) | — | — | — | 48% | Coolant `100%→0%`, first overheat `21.8 s`, 3 cycles, `endT=110.5°C`, `pwr=0.39` |
| 60 s cooldown (stopped, `thr=0`) | — | — | — | — | `endT=32.4°C`, `overheated=0`, `stalled=0` |

Additional assertions passed: damaged FL brake pulls right (`brkBiasShift > 0.25`) and FR
pulls left (`< -0.25`), rear-engine car loses engine on rear hit, bus-vs-Beetle mass ratio,
inferred bounding-box normal on scrapes, `dmgImpactFromDelta()` adapter, severe underbody
transmission jam (`stuckGear >= 2`), monotonic accumulation, NaN/Inf/huge-dt clamping,
and 50% / 100% `dmgRepair()`.

---

## 4. Integration Plan (`driving.h` + `vehicle.h` + `suspension.h`)

### 4.1 Sampling collisions in `driving.h`
1. Track `static DmgState dmg;` plus previous car-local velocity `static DmgVec3 prevVelLocal;`,
   `previousDamage`, and `lastSim`.
2. In `updateCar()`, on `reset` (`s != lastSim || now - previousTime > 200` or stock
   `CurrentDamage == 0 && previousDamage > limit * 0.1f`):
   - Build `DmgCarSpec` from the active `VehicleSpec` (from `carpack.py`/`vehicle.h`) or
     fallback from `mmCarSim::Mass` (6188) and `Dimensions` (800).
   - Call `dmgInit(&dmg, &spec)`.
3. Convert `ICS.LinearVelocity` (offset `284`) into `damage.h` car-local frame using
   `ICS.World` basis (`m0` at `160`, `m1` at `172`, `m2` at `184`):
   ```c
   DmgVec3 vNowLocal = {
     F(s,284)*F(s,160) + F(s,288)*F(s,164) + F(s,292)*F(s,168),
     F(s,284)*F(s,172) + F(s,288)*F(s,176) + F(s,292)*F(s,180),
     -(F(s,284)*F(s,184) + F(s,288)*F(s,188) + F(s,292)*F(s,192))
   };
   ```
4. Detect collisions when `added = damage - previousDamage > 0` **and**
   `FIELD(short, s, 6238) != 0` (`EnableDamage`) — ignoring negative `added` caused by
   stock `mmPlayer::UpdateRegen()`!
   - Also optionally watch `I(s, 6124)` (`HasCollided`, cleared every `mmCarSim::Update`)
     or velocity delta `|prevVelLocal - vNowLocal| > 2.5 m/s` for sub-threshold kerb/scrape
     events that stock ignores because of `deflection > 4.0f`!
   - Call `dmgImpactFromDelta(&dmg.spec, added, prevVelLocal, vNowLocal, &imp)` and
     `dmgApplyImpact(&dmg, &imp, &ev)`.
   - Mirror `dmg.effects.overallDamage` back to `F(s, 6272) = dmg.effects.overallDamage * limit`
     (clamping below `limit * 0.999f` unless `dmg.writtenOff`) so the stock dashboard needle
     and smoke track the realistic model — and optionally write `F(wheel + 0x1C8)` (`Wobble`)
     from `dmg.effects.wheelWobble[i]`.
5. Each frame, call:
   `dmgStep(&dmg, dtSec, F(s, 5760 + 92), absolute(F(s, 6192)), rpm / dmgMax(redline, 1.0f));`

### 4.2 Connecting `DmgCarSpec` and `DmgEffects` to `vehicle.h`
`vehicle.h` uses an axle-based bicycle/load-transfer model (`VehicleSpec` / `VehicleState` /
`VehInput`) with **`+steer = LEFT`**. Apply `const DmgEffects *fx = &dmg.effects;` onto a
working copy `VehicleSpec eff = baseSpec;` and `VehInput in` before `vehStep()`:
- **Setup (`VehicleSpec` -> `DmgCarSpec`)**: `mass`, `yawInertia`, `wheelbase`,
  `track = 0.5f * (trackFront + trackRear)`, `drivetrainType = drivetrain`,
  `numForwardGears = numFwdGears`, `length ≈ wheelbase * 1.62f`,
  `width ≈ track * 1.15f`, `cgOffset.z = 0.5f * wheelbase - cgToFront`.
- **Powertrain**:
  - `eff.peakTorqueNm *= fx->enginePower;`
  - `eff.peakPowerKw *= fx->enginePower;`
  - `eff.drivetrainEff *= fx->transEfficiency;`
  - `eff.shiftTimeSec *= fx->shiftDelayMul;`
  - If `fx->stuckGear >= 0`, set `in.forceGear = fx->stuckGear;` (matching `mmTransmission`).
  - If `fx->stalled`, set `in.throttle = 0.0f; eff.peakTorqueNm = 0.0f;`.
- **Steering** (**note sign flip!**):
  - `eff.maxSteerLowRad *= fx->steeringLockMul;`
  - Apply deadzone `fx->steeringPlay` around `0` on `in.steer`.
  - Add persistent pull: `in.steer = vehClamp(in.steer - fx->steeringOffset * 2.2f, -1.0f, 1.0f);`
    (or directly add `-fx->steeringOffset` to road-wheel angle inside `vehicle.h`).
- **Brakes**:
  - `eff.maxBrakeTorqueFrontNm *= fx->brakeForceMul;`
  - `eff.maxBrakeTorqueRearNm *= fx->brakeForceMul;`
  - Asymmetric yaw pull under braking: apply yaw torque `~ -in.brake * fx->brakeBiasShift * kBrakeYaw`
    (remember `vehicle.h` uses `+yaw = LEFT`, while `fx->brakeBiasShift > 0` pulls RIGHT!).
- **Aero & rolling drag**:
  - `eff.cdA += fx->extraAeroDrag * 2.2f;` (approximate frontal area ~2.2 m²; scale per car)
  - `eff.clAFront *= fx->downforceMul; eff.clARear *= fx->downforceMul;`
  - Rolling resistance: `eff.crr += 0.25f * (sum wheelDragRatio) * 0.6f;`
  - Asymmetric drag yaw torque: `tau_left = ((dragN[FL]+dragN[BL]) - (dragN[FR]+dragN[BR])) * 0.5f * track`
    (note: left drag pulls nose LEFT = `+yawLeft`!).
- **Tyres & suspension**:
  - `eff.frontTyre.muPeak *= 0.5f * (fx->tyreGrip[0] + fx->tyreGrip[1]);`
  - `eff.rearTyre.muPeak  *= 0.5f * (fx->tyreGrip[2] + fx->tyreGrip[3]);`
  - `eff.frontSpring *= 0.5f * (fx->springMul[0] + fx->springMul[1]);`
  - `eff.frontDamp   *= 0.5f * (fx->damperMul[0] + fx->damperMul[1]);`
  - Same for rear axle.

### 4.3 Connecting `DmgImpactEvent` to `suspension.h` haptics & HUD
- When `ev.accepted`, drive `addPulse()` using `ev.hapticThump` (low motor),
  `ev.hapticScrape` (high motor), `ev.hapticBrake` (sharp attack), and `ev.durationMs`.
  SDL's standard 2-motor rumble has no left/right split, so keep `ev.hapticLeft` /
  `ev.hapticRight` ready for wheel FFB / trigger motors later.
- Continuous rough-running cue: add `fx->engineRoughness * 0.08f * sin(...)` and
  `max(fx->wheelWobble[i]) * smooth(5, 60, kmh) * 0.14f` in `haptics()`.
- Call `dmgGetSummary(&dmg, &sum)` to feed HUD warning icons/percents and future
  reserved bytes `agent.bin` offsets `176..255`.

---

## 5. Caveats & Unverified Items

- **Live in-game collision direction accuracy**: Without hooking `mmCar::Impact`
  directly (to capture `isect->Position`, `isect->Normal`, and `otherBound`), `driving.h`
  must infer contact offset from velocity delta `vPrev - vNow` via
  `dmgImpactFromDelta()`. That faithfully handles front/rear/side hits, but cannot
  perfectly distinguish a kerb hit on FL from a low bumper graze at the same `dv`, nor
  exact hit height `r.y`, nor offset leverage for partial-overlap wall hits.
- **Sub-4.0 m/s deflection blind spot**: Stock `mmCar::Impact` only increments
  `CurrentDamage` when `deflection > 4.0f` m/s, so light wall scrapes do **not** bump
  `CurrentDamage` — `driving.h` should also monitor `HasCollided` (`0x17EC`) or wheel
  compression/velocity deltas if low-speed scrapes should register.
- **Frame-rate sampling**: `updateCar()` runs per presented frame, not per physics
  substep, so multiple collisions inside one frame appear as one combined delta.
- **Wheel wobble sign**: `mmWheel::Update` (`0x474E52`) rotates the wheel visually by
  `Wobble` about constant vector `0x83F260` (not directly verified from `.rdata` whether
  that axis is local Y or Z, though `0x83F238` is the spin axis). Verify visually before
  writing `wheel+0x1C8`.
- **`UpdateDamage` smoke birth fields**: `SmokeRule+0x9C/+0xA0` exact member names were
  not confirmed from `mmeffects/birth.h`; only the switch values `{1, 0, 3, 2}` from
  `ceil(Damage * 4)` were read from disassembly.
- **Not tested live in Wine/game**: Per task constraints, no existing files were edited,
  nothing under `~/Games/MidtownMadness` was touched, and the game was not launched.
- **Cross-compile note**: `damage.h` compiled cleanly with
  `clang --target=i686-windows-msvc -Os -ffreestanding -fno-stack-protector -Wall -Wextra -Werror`,
  emitting only the expected undefined `__fltused` (defined in `driving.h`).
