# Midtown Madness Remix — Visual Direction & Post-FX Guide

Target aesthetic: **late-1990s/early-2000s Midtown Madness Chicago** fused with **2026 material restraint and photographic lighting**. Keep the game unmistakably Chicago — stepped limestone Art Deco canyons, steel "L" trusses, damp asphalt, sodium-vapour streetlamps, Lake Michigan slate-teal horizons — while stripping out 1999 glossy/garish artifacts and generic modern overlay clichés.

---

## 1. Visual Audit of the Current Build

Reviewed directly against live screenshots in `~/Games/MidtownMadness/shots/` (`menu-00.png`, `race-00.png`, `race-01.png`, `state-a.png`, `now5.png`, `now7.png`, `now8.png`, `shot.jpg`) and `effect.glsl` / `materials.py` / `lighting.comp`:

| What looks dated or generic right now | Root cause observed | Fix |
|---|---|---|
| **Blown-out white streaks on sidewalks & foreground** (`state-a.png`) | `effect.glsl` `film` mask reflects bright sky (`vec2(uv.x, .955 - uv.y)`) whenever `neutral` passes — and `neutral` computes `max(r,g)-min(r,g,b)` instead of true chroma, without checking `lighting.b` (upward road normal)! Concrete sidewalks and white smoke get mirror-smeared. | Gate wetness reflection with `l.b > 0.85` (RT upward normal), true chroma `max(max(r,g),b) - min(min(r,g),b)`, distance Fresnel fade, and darken albedo by roughness before blending. |
| **Hard-clipped highlights & flat linear contrast** (`race-00.png`, `state-a.png`) | `graded = (rgb - .45) * 1.045 + .45` clips yellow bodywork, sunlit sidewalks, and additive smoke (`>1.0`) flat to pure white. Zero filmic toe/shoulder rolloff. | Replace with **ACES Filmic** (or AgX-lite) curve + gentle bloom above luminance `0.86`. |
| **Generic glossy cyan orb on `coach.h` tip bar** (`menu-00.png`, `race-00.png`, `now8.png`) | `effect.glsl` lines 25–33 render a bright neon-cyan pulsing sphere (`vec3(.05,.29,.93)` → `vec3(.18,1.,.94)`) over a dark slate bar — reads like a 2023 chatbot widget next to 1999 Chicago streets. | Swap to a restrained warm **sodium-amber / graphite status ring** (`#F5A623` / `#FFD990`) matching `#ffcc30` in `guide.py`. |
| **Dated 1999 UI & harsh blue pause veil** (`menu-00.png`, `now8.png`, `state-a.png`) | Royal-blue angled wedge + floating cars on `MAIN_BACK.JPG`; chunky black/yellow arrow cursor (`MIDCURSOR.DDS`); bright neon-green digital clock; salmon/pastel minimap (`CHICAGO640.JPG`); cramped plastic oval dash (`SPEED.DDS`). | Replace `MAIN_BACK`, `TITLE_SCREEN`, `CHICAGO640/320`, `SPEED` (Wave 1 in `notes/art_slots.md`) and `MIDCURSOR` (Wave 2). Clean matte-graphite/amber HUD language. |
| **Stretched/low-contrast asphalt markings & missed roads** (`menu-01.png`, `shot.jpg`) | `materials.py` only rebuilt 6 road keys (`ROAD`, `RWALK`, `RINTER`, `RFWY`, `IND_ASPHALT`, `T_ASPHALT`) and missed `R2`, `R2C`, `R2I`, `R2_NO`, `R6`, `FREEWAY2`, `LMMALL_LOT`. Double-yellow center lines stay soft/muddy. | Art slots P8/P9 for `ROAD`/`RWALK` + Wave 2 rebuild for `R2`/`R6`/`FREEWAY2`. |
| **Untouched `TEX16A` sprites & car reflections** (`state-a.png`) | `materials.py` skips all 155 `TEX16A/*` ARGB4444 textures! `REFL_*` (car reflections) are still 256×256, `FXLTGLOWAMBER` is a blocky orange blotch, and `PARTICLES.DDS` puffs blow out pure white over the player car. | Upgrade `REFL_SC` (P7), `FXLTGLOWAMBER` (P14), and Wave 2 `PARTICLES.DDS` / `REFL_{DC,MC,NC}` / `TIRE_TRACK.DDS`. |
| **Flat dusk lighting & screen-space AO leaking onto HUD** (`now5.png`, `now8.png`) | `contact(uv)` runs blindly across the rearview mirror, minimap, and timer without an exclusion mask. `rt.y` only checks `== 3.` (night), treating Morning/Noon/Sunset identically. | Add HUD exclusion mask to `contact()` + distinct Morning/Noon/Sunset/Night grading matrices keyed on `rt.y`. |

---

## 2. Color Palette (Chicago Late-90s + 2026 Polish)

Anchor every generated texture, UI accent, and shader grade around this cohesive palette (avoid oversaturated cyan/magenta "cyberpunk" neon!):

| Role | Name | Hex | Linear RGB (approx.) | Usage |
|---|---|---|---|---|
| **Key practical light** | Sodium-Vapour Amber | `#F5A623` / `#FFB84D` | `(0.91, 0.38, 0.02)` | Streetlamps, dusk/night window glow, UI focus accent, `coach.h` pip, highway map edge |
| **Hot core** | Warm Tungsten Core | `#FFE6B8` | `(1.00, 0.79, 0.48)` | Bloom/lamp sprite center, headlights, warm interior panes |
| **Sky / cool fill** | Lake Michigan Teal-Slate | `#142842` → `#1E3E56` | `(0.01, 0.02, 0.05)` | Night/dusk zenith, shadow fill tint, minimap water (`#122C3A`) |
| **Sunset horizon** | Dusty Apricot Haze | `#E89A54` | `(0.81, 0.32, 0.09)` | `SKY_SC` horizon, Sunset (`rt.y==2.`) low-angle rim tint |
| **Surface anchor** | Damp Loop Asphalt | `#3A3F46` | `(0.04, 0.05, 0.06)` | `ROAD`, `RWALK`, `RINTER` neutral cool-charcoal base (never pitch black!) |
| **Architecture** | Limestone / Terra-cotta | `#9A9388` / `#7C5A4C` | `(0.32, 0.29, 0.24)` | Downtown piers, buff stone towers, brick alleys |
| **Modern UI surface** | Anodized Slate | `#101720` / `#1B2028` | `(0.005, 0.008, 0.013)` | `hud_speedo`, `guide.py` bar, `minimap_chicago` landmass (`#1E242D`) |
| **UI primary ink** | Soft Off-White | `#E8ECF2` | `(0.81, 0.85, 0.89)` | Readouts, crosswalk paint (`#C8CCD2`), FINISH banner — **never clipped `#FFFFFF`** |
| **Alert / brake** | Signal Ruby | `#D93D36` | `(0.69, 0.05, 0.04)` | Taillights, red traffic signals, redline bar |

**Keep restraint**: saturation stays disciplined (`1.04–1.08`), blacks are lifted slightly into cool navy-slate (not crushed pure `#000000`), and whites cap around `~0.88–0.92` before tonemapping so sunlight, paint, and sodium lamps bloom naturally without clipping.

---

## 3. Drop-In Post-FX Upgrades for `effect.glsl`

Existing uniforms (verified in `effect.glsl` & `renderer.c` — **zero C/uniform layout changes needed!**):
- `sampler2D scene` (`binding=0`), `sampler2D depthMap` (`binding=1`), `sampler2D lighting` (`binding=2`: `r=sun*shadow`, `g=sky bounce`, `b=max(n.y,0)`, `a=hit mask`)
- `uniform vec4 drive` (`location=0`: `x=speed m/s`, `y=isRain (Weather==2)`, `z=tip idx`, `w=phase [0..1)`)
- `uniform vec4 rt` (`location=1`: `x=rt live`, `y=mmTimeOfDay [0=Morn, 1=Noon, 2=Sunset, 3=Night]`, `z=0`, `w=0`)

*(Optional later C-side addition in `renderer.c`: pass `elapsedSec = SDL_GetTicks() * 0.001` in `rt.z` to animate rain ripples & heat haze cleanly instead of wrapping at 2400 ms `drive.w`.)*

### A. Replace the glossy cyan `coach.h` orb (lines 25–33)
Matches `#ffcc30` in `guide.py` and the sodium-amber Chicago identity:
```glsl
// Drop-in replacement inside `if (size.x == 600.)`
vec2 p = (xy - vec2(34., 32.)) / (14.5 + 1.2 * sin(6.28318 * drive.w));
float r = length(p);
vec3 pipCore = mix(vec3(0.86, 0.44, 0.08), vec3(1.00, 0.86, 0.46), clamp(0.4 + 0.55 * p.y, 0.0, 1.0));
pipCore += vec3(0.45, 0.36, 0.18) * exp(-10.0 * dot(p - vec2(-0.22, 0.28), p - vec2(-0.22, 0.28)));
base = mix(base, base + vec3(0.42, 0.24, 0.04) * exp(-5.0 * abs(r - 1.0)), 0.85);
outColor = vec4(mix(pipCore, base, smoothstep(0.86, 1.0, r)), 1.0);
return;
```

### B. HUD exclusion mask (stops AO, wetness, blur, & bloom hitting HUD overlays)
```glsl
// Approximate 1920x1080 rects for vanilla HUD (matches `race-00.png` / `state-a.png`).
float hudMask(vec2 uv) {
    float mirror = step(0.62, uv.x) * step(0.84, uv.y);          // top-right rearview
    float minimap = step(0.78, uv.x) * (1.0 - step(0.32, uv.y));  // bottom-right map
    float speedo = (1.0 - step(0.14, uv.x)) * (1.0 - step(0.16, uv.y)); // bottom-left gauge
    float timer = step(0.41, uv.x) * (1.0 - step(0.59, uv.x)) * step(0.92, uv.y);
    return clamp(mirror + minimap + speedo + timer, 0.0, 1.0);
}
```
*(Multiply `contact(uv)`, chromatic aberration, motion blur, and rain reflection by `(1.0 - hudMask(uv))`.)*

### C. Physically sane Rain Wetness + Material Specular Response
Fixes the sidewalk white-smear bug in `state-a.png` by requiring upward RT surface normal (`l.b`), true HSV chroma, and Schlick-like Fresnel grazing boost:
```glsl
vec4 l = (rt.x > 0.5) ? texture(lighting, uv) : vec4(0.5, 0.5, 0.0, 0.0);
float hud = hudMask(uv);
float chroma = max(max(rgb.r, rgb.g), rgb.b) - min(min(rgb.r, rgb.g), rgb.b);
float neutral = 1.0 - smoothstep(0.05, 0.16, chroma);
float upPlane = (rt.x > 0.5) ? smoothstep(0.82, 0.96, l.b) * smoothstep(0.5, 1.0, l.a) : 1.0;

// Wet asphalt: darker diffuse albedo (water film traps light) + Fresnel reflection
float roadZone = (1.0 - smoothstep(0.28, 0.49, uv.y)) * smoothstep(0.05, 0.16, uv.y);
float carCut = 1.0 - smoothstep(0.82, 1.08, length((uv - vec2(0.5, 0.39)) / vec2(0.135, 0.21)));
float wet = drive.y * roadZone * upPlane * neutral * carCut * (1.0 - hud);
if (wet > 0.01) {
    float ripple = 0.0022 * sin(uv.y * 740.0 + uv.x * 28.0 + drive.w * 6.28318);
    vec2 q = clamp(vec2(uv.x + ripple * 0.5, 0.94 - uv.y + ripple), vec2(0.002), vec2(0.998));
    vec3 refl = (
        texture(scene, q).rgb * 0.40 +
        texture(scene, q + vec2(0.0, 0.006)).rgb * 0.22 +
        texture(scene, q - vec2(0.0, 0.006)).rgb * 0.22 +
        texture(scene, q + vec2(0.004, 0.0)).rgb * 0.08 +
        texture(scene, q - vec2(0.004, 0.0)).rgb * 0.08
    );
    float fresnel = mix(0.08, 0.34, pow(clamp(1.0 - uv.y * 2.1, 0.0, 1.0), 2.5));
    // Darken wet asphalt base, add crisp specular reflection (stronger on bright lamps/sky)
    rgb = mix(rgb * 0.78, refl * (0.95 + 0.35 * max(max(refl.r, refl.g), refl.b)), fresnel * wet);
}
```
And **stronger material response** inside the RT lighting composite (replaces `varnish`):
```glsl
if (rt.x > 0.5 && hud < 0.5) {
    float mask = carCut * smoothstep(0.5, 1.0, l.a);
    vec3 shadeCol, sunCol, skyBounce;
    if (rt.y < 0.5)      { shadeCol = vec3(0.68, 0.76, 0.88); sunCol = vec3(1.12, 1.03, 0.92); skyBounce = vec3(0.62, 0.76, 0.94); } // Morning
    else if (rt.y < 1.5) { shadeCol = vec3(0.70, 0.77, 0.89); sunCol = vec3(1.14, 1.09, 1.01); skyBounce = vec3(0.56, 0.72, 0.96); } // Noon
    else if (rt.y < 2.5) { shadeCol = vec3(0.56, 0.62, 0.80); sunCol = vec3(1.24, 0.94, 0.66); skyBounce = vec3(0.86, 0.64, 0.52); } // Sunset
    else                 { shadeCol = vec3(0.58, 0.68, 0.86); sunCol = vec3(0.92, 0.84, 0.72); skyBounce = vec3(0.28, 0.42, 0.66); } // Night
    vec3 lit = mix(shadeCol, sunCol, l.r);
    rgb *= mix(vec3(1.0), lit, mask * 0.78);
    // Clearcoat/damp micro-sheen weighted toward horizontal roads (l.b) and cool sky occlusion (l.g)
    float specAmt = (drive.y > 0.5 ? 0.22 : 0.055) * mix(0.35, 1.0, l.b);
    float microMask = neutral * (0.4 + 0.6 * l.g);
    rgb += skyBounce * l.g * mask * specAmt * microMask;
}
```

### D. Subtle Heat Haze (Dry Noon/Sunset, Distant Horizon) & Speed Motion + Micro-CA
Keep **subtle** — zero fishbowl wobble or rainbow fringing!
```glsl
// Heat haze: only dry weather (drive.y < 0.5), Noon or Sunset (rt.y == 1 or 2), narrow horizon band
float horizonBand = exp(-pow((uv.y - 0.52) / 0.09, 2.0)) * (1.0 - hud);
float heatAmt = (1.0 - drive.y) * (rt.y > 0.5 && rt.y < 2.5 ? 1.0 : 0.0) * horizonBand * smoothstep(0.92, 0.995, texture(depthMap, uv).r);
vec2 hazeUV = uv + vec2(0.00055 * sin(uv.y * 220.0 + drive.w * 6.28318), 0.0) * heatAmt;

// Speed-sensitive radial blur + subtle edge chromatic aberration (kicks in above ~22 m/s / 50 mph)
vec2 c = hazeUV - 0.5;
float edge = smoothstep(0.26, 0.58, length(c));
float speedFactor = smoothstep(22.0, 58.0, drive.x);
float blurAmt = speedFactor * edge * (1.0 - hud);
if (blurAmt > 0.01) {
    vec2 dir = c * 0.011 * blurAmt;
    float ca = 0.0018 * blurAmt; // ~3px max at corners at 130 mph
    vec3 s0 = vec3(texture(scene, hazeUV + c * ca).r, texture(scene, hazeUV).g, texture(scene, hazeUV - c * ca).b);
    vec3 s1 = texture(scene, hazeUV - dir).rgb;
    vec3 s2 = texture(scene, hazeUV - 2.0 * dir).rgb;
    rgb = mix(rgb, mix(s0, (s1 + s2) * 0.5, 0.45), 0.42 * blurAmt);
}
```
*(Note: fold `hazeUV` into the initial `rgb = texture(scene, hazeUV).rgb` lookup when running at native 1920×1080; when FSR1 is active, apply haze/CA after `FsrEasuF`.)*

### E. Single-Pass Threshold Bloom + ACES Filmic Tonemap + Vignette
Single-pass 8-tap soft cross+diagonal halo gives convincing amber streetlamp/taillight bloom in ~0.15 ms on the RTX 4050 without needing an extra FBO ping-pong pass:
```glsl
// Threshold bloom (threshold 0.80, soft knee 0.18, strength tuned by time of day)
vec3 bloomAcc = vec3(0.0);
const vec2 taps[8] = vec2[](
    vec2( 1.0, 0.0), vec2(-1.0, 0.0), vec2( 0.0, 1.0), vec2( 0.0,-1.0),
    vec2( 0.7, 0.7), vec2(-0.7, 0.7), vec2( 0.7,-0.7), vec2(-0.7,-0.7)
);
vec2 r1 = vec2(0.0038, 0.0068); // aspect-corrected radius (~7px at 1080p)
vec2 r2 = r1 * 2.4;
for (int i = 0; i < 8; ++i) {
    vec3 c1 = texture(scene, clamp(uv + taps[i] * r1, vec2(0.001), vec2(0.999))).rgb;
    vec3 c2 = texture(scene, clamp(uv + taps[i] * r2, vec2(0.001), vec2(0.999))).rgb;
    float l1 = dot(c1, vec3(0.2126, 0.7152, 0.0722));
    float l2 = dot(c2, vec3(0.2126, 0.7152, 0.0722));
    bloomAcc += c1 * smoothstep(0.72, 0.98, l1) * 0.65 + c2 * smoothstep(0.78, 1.02, l2) * 0.35;
}
bloomAcc *= 0.125;
float bloomStr = (rt.y >= 2.5) ? 0.32 : (rt.y >= 1.5 ? 0.24 : 0.16);
// Slightly warm amber tint on bloom so streetlamps & headlights feel sodium/tungsten, not sterile white
rgb += bloomAcc * bloomStr * vec3(1.06, 0.96, 0.84) * (1.0 - hud);

// Contact shading masked cleanly off HUD
rgb *= 1.0 - 0.28 * contact(uv) * (1.0 - hud);

// Mild exposure + ACES Filmic (Narkowicz 2015 fit) — crisp contrast with clean highlight rolloff
vec3 x = max(rgb * 1.08, vec3(0.0));
vec3 mapped = clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);

// Restrained saturation + subtle shadow/highlight split tone (teal lows, amber highs)
float lum = dot(mapped, vec3(0.2126, 0.7152, 0.0722));
mapped = mix(vec3(lum), mapped, 1.05);
float splitAmt = (rt.y >= 1.5) ? 0.045 : 0.020;
mapped += splitAmt * (mix(vec3(-0.3, 0.1, 0.55), vec3(0.65, 0.28, -0.25), smoothstep(0.18, 0.78, lum)) * (1.0 - hud));

// Subtle radial vignette (never darkens HUD corners noticeably)
float vig = 1.0 - 0.16 * smoothstep(0.42, 0.92, length((uv - 0.5) * vec2(1.15, 1.0))) * (1.0 - hud);
outColor = vec4(clamp(mapped * vig, 0.0, 1.0), 1.0);
```

### F. Recommended Uniform Tuning Table (Starting Defaults)

| Parameter | Morning (`rt.y=0`) | Noon (`rt.y=1`) | Sunset (`rt.y=2`) | Night (`rt.y=3`) | Notes |
|---|---|---|---|---|---|
| Exposure pre-ACES | `1.04` | `1.06` | `1.10` | `1.18` | Slightly lift night visibility without washing blacks |
| Bloom threshold / strength | `0.78 / 0.16` | `0.82 / 0.14` | `0.74 / 0.24` | `0.68 / 0.32` | Strongest glow on sodium lamps & Ruby taillights |
| Split-tone strength | `0.025` | `0.015` | `0.045` | `0.050` | Teal-slate shadows ↔ warm sodium-amber highlights |
| Vignette | `0.14` | `0.12` | `0.18` | `0.22` | Subtle optical lens framing; zero heavy tunnel vision |
| Wetness Fresnel max | `0.30` | `0.32` | `0.36` | `0.40` | Applies **only** when `drive.y > 0.5` and `l.b > 0.82` |
| Speed motion / CA start | `22 m/s` | `22 m/s` | `22 m/s` | `19 m/s` | Caps gently at `58 m/s` (~130 mph); max CA `0.0018` |
| Heat haze | `0.0` | `0.00055` | `0.00045` | `0.0` | Dry weather only, distant horizon (`depth > 0.92`) |
| Contact AO strength | `0.28` | `0.30` | `0.26` | `0.18` | Reduced at night so shadows don't muddy |

---

## 4. Pipeline Notes Beyond Post-FX
- **`materials.py` quick win** (lead agent): add `R2`, `R2C`, `R2I`, `R2_NO`, `R6`, `FREEWAY2`, `LMMALL_LOT` (+ `_FALL`/`_WIN`/`_N`) to `asphalt()`, and upscale `TEX16A/REFL_*` (preserving ARGB4444 + alpha!) — huge upgrade across every car in the city.
- **`lighting.comp` quick win** (lead agent): right now `sun` is fixed at `normalize(vec3(.61, 1., -.46))`. Lowering sun elevation for Sunset (`vec3(.88, .28, -.42)`) and disabling hard shadows for Night (`rt.y == 3`) makes the RT buffer match the skyboxes!
- **Retro-authentic guardrails**: never add heavy chromatic aberration (>0.003), muddy sepia filters, heavy film-grain noise overlays (fights RGB565 textures), or neon-cyan UI chrome. Clean shadows, sodium amber, Lake Michigan teal, and crisp typography carry the 2026 look effortlessly.
