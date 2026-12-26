/*
 * effect_next.glsl — Midtown Madness 1999-meets-2026 post-processing & native HUD.
 *
 * Concatenated after: header.glsl + vendor/ffx_a.h + vendor/ffx_fsr1.h
 * Validated with:
 *   cat header.glsl vendor/ffx_a.h vendor/ffx_fsr1.h effect_next.glsl | glslangValidator -S frag -
 *
 * Uniform layout (all vec4, uses existing glUniform4f — zero new GL imports):
 *   loc 0  drive      (speedMps, isRain, tipIndex, animPhase01)
 *   loc 1  rt         (rtLive, timeOfDay, rtReflLive, rtPackedV2)
 *   loc 2  uHudView   (outW, outH, hudMode [0=off,1=compact,2=cockpit], hintsVisible)
 *   loc 3  uHudMotion (speedKmh, rpm, redlineRpm, maxRpmScale)
 *   loc 4  uHudDrive  (gear [0=R,1=N,2+=fwd], wheelAngleRad, flags24, timeSec)
 *   loc 5  uHudVeh    (fuel01, tempC, damageFrac, clockSec)
 *   loc 6  uHudDmg    (dmgFront, dmgRear, dmgLeft, dmgRight)
 *   loc 7  uHudPost   (rcasStops, passMode [0=normal,1=rcas-only], hintsAlpha, dmgEngine)
 *
 * Sampler bindings:
 *   binding 0  scene    (from header.glsl)
 *   binding 1  depthMap (from header.glsl)
 *   binding 2  lighting (384x216 RT lighting; see notes/hud_and_shader.md)
 *   binding 3  rtRefl   (optional RGB=reflection/GI radiance, A=confidence; only read if rt.z > 0.5)
 *
 * Overlay passes (hardware GL_BLEND SRC_ALPHA, ONE_MINUS_SRC_ALPHA):
 *   size.x == 224.  -> build/native_guide.h   Viewport(1688, 160, 224, 760)
 *   size.x == 1020. -> build/native_hints.h   Viewport(450, 12, 1020, 42)
 *   size.x == 680.  -> build/native_tips.h    Menu: (620, 8, 680, 52) | Race: (18, 956, 680, 52)
 *   size.x == 640.  -> build/native_cluster.h Viewport(640, lift, 640, 132)
 */

layout(binding=2) uniform sampler2D lighting;
layout(binding=3) uniform sampler2D rtRefl;
layout(binding=4) uniform sampler2D hitUV;

layout(location=0) uniform vec4 drive;
layout(location=1) uniform vec4 rt;
layout(location=2) uniform vec4 uHudView;
layout(location=3) uniform vec4 uHudMotion;
layout(location=4) uniform vec4 uHudDrive;
layout(location=5) uniform vec4 uHudVeh;
layout(location=6) uniform vec4 uHudDmg;
layout(location=7) uniform vec4 uHudPost;

// Shared bitflags inside uHudDrive.z (18 bits used, exact in IEEE-754 float32)
const uint F_TURN_L    = (1u << 1);
const uint F_TURN_R    = (1u << 2);
const uint F_HAZARD    = (1u << 3);
const uint F_HIGH_BEAM = (1u << 4);
const uint F_LOW_BEAM  = (1u << 5);
const uint F_HANDBRAKE = (1u << 6);
const uint F_ABS       = (1u << 7);
const uint F_IN_PARK   = (1u << 11);
const uint F_AUTO      = (1u << 12);
const uint F_SHIFT_UP  = (1u << 16);
const uint F_BLINK_EXT = (1u << 17);

// Native 1999-meets-2026 Midtown dashboard palette (warm charcoal + amber/gold)
const vec3 PAL_AMBER_HI  = vec3(1.000, 0.808, 0.259); // #ffce42
const vec3 PAL_AMBER     = vec3(0.910, 0.659, 0.125); // #e8a820
const vec3 PAL_STEEL_BLU = vec3(0.361, 0.498, 0.851); // #5c7fd9
const vec3 PAL_GREEN     = vec3(0.235, 0.820, 0.376); // #3cd160
const vec3 PAL_RED       = vec3(0.875, 0.239, 0.204); // #df3d34
const vec3 PAL_BLUE      = vec3(0.294, 0.569, 0.910); // #4b91e8
const vec3 PAL_TEXT      = vec3(0.941, 0.933, 0.902); // #f0eee6
const vec3 PAL_MUTED     = vec3(0.612, 0.592, 0.537); // #9c9789
const vec3 PAL_WELL      = vec3(0.031, 0.031, 0.027); // #080807
const vec3 PAL_SLOT_OFF  = vec3(0.122, 0.114, 0.098); // #1f1d19
const vec3 PAL_LAMP_OFF  = vec3(0.165, 0.153, 0.133); // #2a2722

// --- Minimal anti-aliased SDF primitives for dynamic lamps, digits & glyphs ---
float aaCov(float d, float w) { return 1.0 - smoothstep(-w, w, d); }

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdSegment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h);
}

// 7-segment table: bits 0=top,1=tr,2=br,3=bot,4=bl,5=tl,6=mid
const int SEG7[10] = int[10](0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F);

float sdSeg7(vec2 p, int mask, float thick) {
    float d = 1e5;
    if ((mask &  1) != 0) d = min(d, sdSegment(p, vec2(-0.30,  0.84), vec2( 0.30,  0.84)));
    if ((mask &  2) != 0) d = min(d, sdSegment(p, vec2( 0.36,  0.74), vec2( 0.36,  0.08)));
    if ((mask &  4) != 0) d = min(d, sdSegment(p, vec2( 0.36, -0.08), vec2( 0.36, -0.74)));
    if ((mask &  8) != 0) d = min(d, sdSegment(p, vec2(-0.30, -0.84), vec2( 0.30, -0.84)));
    if ((mask & 16) != 0) d = min(d, sdSegment(p, vec2(-0.36, -0.08), vec2(-0.36, -0.74)));
    if ((mask & 32) != 0) d = min(d, sdSegment(p, vec2(-0.36,  0.74), vec2(-0.36,  0.08)));
    if ((mask & 64) != 0) d = min(d, sdSegment(p, vec2(-0.28,  0.00), vec2( 0.28,  0.00)));
    return d - thick;
}

float sdGearChar(vec2 p, int g, bool inPark, float thick) {
    if (inPark) { // 'P'
        float d = sdSegment(p, vec2(-0.34, -0.82), vec2(-0.34, 0.82));
        d = min(d, sdSegment(p, vec2(-0.34,  0.82), vec2( 0.26, 0.82)));
        d = min(d, sdSegment(p, vec2(-0.34,  0.06), vec2( 0.26, 0.06)));
        d = min(d, sdSegment(p, vec2( 0.26,  0.82), vec2( 0.34, 0.44)));
        d = min(d, sdSegment(p, vec2( 0.34,  0.44), vec2( 0.26, 0.06)));
        return d - thick;
    }
    if (g == 0) { // 'R'
        float d = sdSegment(p, vec2(-0.34, -0.82), vec2(-0.34, 0.82));
        d = min(d, sdSegment(p, vec2(-0.34,  0.82), vec2( 0.24, 0.82)));
        d = min(d, sdSegment(p, vec2(-0.34,  0.06), vec2( 0.24, 0.06)));
        d = min(d, sdSegment(p, vec2( 0.24,  0.82), vec2( 0.32, 0.44)));
        d = min(d, sdSegment(p, vec2( 0.32,  0.44), vec2( 0.24, 0.06)));
        d = min(d, sdSegment(p, vec2( 0.02,  0.06), vec2( 0.36, -0.82)));
        return d - thick;
    }
    if (g == 1) { // 'N'
        float d = sdSegment(p, vec2(-0.34, -0.82), vec2(-0.34, 0.82));
        d = min(d, sdSegment(p, vec2( 0.34, -0.82), vec2( 0.34, 0.82)));
        d = min(d, sdSegment(p, vec2(-0.34,  0.82), vec2( 0.34, -0.82)));
        return d - thick;
    }
    return sdSeg7(p, SEG7[clamp(g - 1, 0, 9)], thick);
}

float sdRightInt(vec2 p, int value, int maxDigits, float cellW, float halfH, float thick) {
    float d = 1e5;
    int v = max(value, 0);
    for (int i = 0; i < 3; ++i) {
        if (i >= maxDigits) break;
        if (i > 0 && v == 0) break;
        vec2 dp = (p + vec2(float(i) * cellW, 0.0)) / vec2(halfH * 0.56, halfH);
        if (abs(dp.x) < 0.72 && abs(dp.y) < 1.15)
            d = min(d, sdSeg7(dp, SEG7[v % 10], thick));
        v /= 10;
    }
    return d;
}

float sdTurnArrow(vec2 p, float dir) { // dir = -1 left, +1 right
    p.x *= dir;
    float head = max(abs(p.y) - (0.65 - p.x * 0.85), p.x - 0.82);
    head = max(head, -p.x - 0.08);
    float stem = sdRoundBox(p - vec2(-0.36, 0.0), vec2(0.42, 0.25), 0.04);
    return min(head, stem);
}

float sdShiftUp(vec2 p) {
    float head = max(abs(p.x) - (0.68 - p.y * 0.90), p.y - 0.80);
    head = max(head, -p.y - 0.02);
    float stem = sdRoundBox(p - vec2(0.0, -0.35), vec2(0.24, 0.40), 0.04);
    return min(head, stem);
}

float sdHeadlightIcon(vec2 p, bool highBeam) {
    float lens = max(abs(length(p - vec2(0.14, 0.0)) - 0.48) - 0.09, -p.x + 0.04);
    float back = sdSegment(p, vec2(0.04, -0.46), vec2(0.04, 0.46)) - 0.08;
    float tilt = highBeam ? 0.0 : -0.22;
    float r0 = sdSegment(p, vec2(-0.14,  0.32), vec2(-0.78,  0.32 + tilt));
    float r1 = sdSegment(p, vec2(-0.14,  0.00), vec2(-0.78,  tilt));
    float r2 = sdSegment(p, vec2(-0.14, -0.32), vec2(-0.78, -0.32 + tilt));
    return min(min(lens, back), min(r0, min(r1, r2)) - 0.07);
}

float sdCircleLamp(vec2 p) {
    float ring = abs(length(p) - 0.62) - 0.08;
    float arcs = max(abs(length(p) - 0.85) - 0.07, abs(p.y) - 0.48);
    return min(ring, arcs);
}

vec3 dmgZoneColor(float dmg) {
    float d = clamp(dmg, 0.0, 1.0);
    vec3 ok  = vec3(0.22, 0.46, 0.25); // muted native dash green
    vec3 mid = PAL_AMBER;
    vec3 bad = PAL_RED;
    if (d < 0.08) return mix(ok * 0.82, ok, d / 0.08);
    if (d < 0.50) return mix(ok, mid, (d - 0.08) / 0.42);
    return mix(mid, bad, (d - 0.50) / 0.50);
}

// --- Native AMD FSR 1 RCAS kernel (uses FsrRcasCon from vendor/ffx_fsr1.h) ---
// Safe div guards eliminate 0*Inf NaN poisoning on solid black/white pixels.
vec3 rcas5Tap(vec3 e, vec3 b, vec3 d, vec3 f, vec3 h, uvec4 con, float denoise) {
    float bL = b.b * 0.5 + (b.r * 0.5 + b.g);
    float dL = d.b * 0.5 + (d.r * 0.5 + d.g);
    float eL = e.b * 0.5 + (e.r * 0.5 + e.g);
    float fL = f.b * 0.5 + (f.r * 0.5 + f.g);
    float hL = h.b * 0.5 + (h.r * 0.5 + h.g);

    float maxL = max(max(max(bL, dL), eL), max(fL, hL));
    float minL = min(min(min(bL, dL), eL), min(fL, hL));
    float nz = 0.25 * (bL + dL + fL + hL) - eL;
    nz = clamp(abs(nz) / max(maxL - minL, 1e-4), 0.0, 1.0);
    nz = mix(1.0, 1.0 - 0.5 * nz, denoise);

    vec3 mn4 = min(min(b, d), min(f, h));
    vec3 mx4 = max(max(b, d), max(f, h));

    vec3 hitMin = min(mn4, e) / max(4.0 * mx4, vec3(1e-5));
    vec3 hitMax = (1.0 - max(mx4, e)) / min(4.0 * mn4 - 4.0, vec3(-1e-5));
    vec3 lobeRGB = max(-hitMin, hitMax);
    float peakLobe = max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b));
    float sharp = uintBitsToFloat(con.x);
    float lobe = max(-FSR_RCAS_LIMIT, min(peakLobe, 0.0)) * sharp * nz;
    float rcpL = 1.0 / (4.0 * lobe + 1.0);
    return clamp((lobe * (b + d + f + h) + e) * rcpL, 0.0, 1.0);
}

// --- Native Midtown Madness 1999 HUD protection mask (OpenGL bottom-left UV) ---
float rectMask(vec2 uv, vec2 lo, vec2 hi, float pad) {
    vec2 a = smoothstep(lo - pad, lo, uv);
    vec2 b = 1.0 - smoothstep(hi, hi + pad, uv);
    return a.x * a.y * b.x * b.y;
}

float nativeHudMask(vec2 uv) {
    float p = 0.004;
    float m = 0.0;
    // Verified from state-a.png & menu-01.png (1920x1080):
    m = max(m, rectMask(uv, vec2(0.000, 0.925), vec2(0.145, 1.000), p)); // Top-left Check: X/Y
    m = max(m, rectMask(uv, vec2(0.425, 0.940), vec2(0.575, 1.000), p)); // Top-center Timer
    m = max(m, rectMask(uv, vec2(0.615, 0.865), vec2(1.000, 1.000), p)); // Top-right Mirror
    m = max(m, rectMask(uv, vec2(0.000, 0.000), vec2(0.118, 0.120), p)); // Bottom-left Dash
    m = max(m, rectMask(uv, vec2(0.782, 0.000), vec2(0.968, 0.268), p)); // Bottom-right Minimap
    return clamp(m, 0.0, 1.0);
}

// Short-ray depth contact shadow AO (cars, kerbs, lamp posts)
float contactAO(vec2 uv) {
    float z = texture(depthMap, uv).r;
    if (z >= 0.99999 || z <= 0.00001) return 0.0;
    float slope = max(0.000012, (1.0 - z) * 0.004);
    float hit = 0.0;
    for (int i = 1; i <= 10; ++i) {
        float t = float(i);
        vec2 q = uv + vec2(-0.0009, 0.0012) * t;
        float sep = (z - slope * t) - texture(depthMap, q).r;
        float w = smoothstep(slope, 3.0 * slope, sep)
                * (1.0 - smoothstep(12.0 * slope, 38.0 * slope, sep));
        hit = max(hit, w * (1.0 - t / 12.0));
    }
    return hit;
}

// Normalized ACES filmic curve (pure white stays crisp white, soft highlight roll-off)
vec3 acesNorm(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    const float white = 1.05;
    vec3 num = (x * (a * x + b)) / (x * (c * x + d) + e);
    float den = (white * (a * white + b)) / (white * (c * white + d) + e);
    return clamp(num / den, 0.0, 1.0);
}

bool blinkPulse(uint flags, float timeSec) {
    if ((flags & F_BLINK_EXT) != 0u) return true;
    return fract(timeSec * 1.45) < 0.5;
}

// --- Dynamic live overlay inside native_tips.h (680x52, NO orb) ---
vec4 drawNativeTipBar(vec2 fragPx) {
    bool isRace = (fragPx.y >= 500.0);
    vec2 origin = isRace ? vec2(18.0, 956.0) : vec2(620.0, 8.0);
    vec2 xy = fragPx - origin;
    if (xy.x < 0.0 || xy.x >= 680.0 || xy.y < 0.0 || xy.y >= 52.0)
        return vec4(0.0);

    int row = max(0, int(drive.z + 0.5));
    vec4 tex = texelFetch(scene, ivec2(xy) + ivec2(0, row * 52), 0);
    vec3 col = tex.rgb;

    // Only illuminate the 6-lamp instrument bay on driving rows (10+)
    if (isRace && row >= 10) {
        uint fl = uint(uHudDrive.z + 0.5);
        bool haz = (fl & F_HAZARD) != 0u;
        bool blk = blinkPulse(fl, uHudDrive.w);
        bool tL = (haz || (fl & F_TURN_L) != 0u) && blk;
        bool tR = (haz || (fl & F_TURN_R) != 0u) && blk;
        bool hi = (fl & F_HIGH_BEAM) != 0u;
        bool lo = (fl & F_LOW_BEAM) != 0u;
        bool absOn = (fl & F_ABS) != 0u;
        bool hb = (fl & F_HANDBRAKE) != 0u;
        bool shift = (fl & F_SHIFT_UP) != 0u;
        int g = int(uHudDrive.x + 0.5);
        bool inRev = (g == 0);
        bool inNeu = (g == 1);

        // Lamp centers match hud_native.py: x = 24, 48, 72, 96, 120, 144; y = 26
        if (xy.x >= 12.0 && xy.x <= 156.0 && xy.y >= 10.0 && xy.y <= 42.0) {
            vec3 c;
            float a;
            // 1. Turn Left
            c = tL ? PAL_GREEN : PAL_LAMP_OFF;
            a = aaCov(sdTurnArrow((xy - vec2(24.0, 26.0)) / 8.5, -1.0), 0.12);
            if (tL) col = mix(col, c, a);
            // 2. Headlight / High Beam
            if (hi || lo) {
                a = aaCov(sdHeadlightIcon((xy - vec2(48.0, 26.0)) / 8.0, hi), 0.12);
                col = mix(col, hi ? PAL_BLUE : PAL_GREEN, a);
            }
            // 3. ABS / Handbrake lamp
            if (absOn || hb) {
                vec3 lc = absOn ? PAL_AMBER_HI : PAL_RED;
                a = aaCov(sdCircleLamp((xy - vec2(72.0, 26.0)) / 8.5), 0.12);
                col = mix(col, lc, a);
            }
            // 4. Shift-Up amber lamp
            if (shift) {
                a = aaCov(sdShiftUp((xy - vec2(96.0, 26.0)) / 8.0), 0.12);
                col = mix(col, PAL_AMBER_HI, a);
            }
            // 5. Reverse / Neutral / Stall lamp
            if (inRev || inNeu || row == 17) {
                vec3 gc = (inRev || row == 17) ? PAL_RED : PAL_AMBER;
                vec2 gp = (xy - vec2(120.0, 26.0)) / vec2(4.2, 5.2);
                if (abs(gp.x) < 1.2 && abs(gp.y) < 1.2) {
                    float bgA = aaCov(sdRoundBox(xy - vec2(120.0, 26.0), vec2(7.0, 7.0), 1.8), 0.8);
                    col = mix(col, PAL_WELL, bgA);
                    int glyph = (row == 17) ? 0 : (inRev ? 0 : 1);
                    float dG = (row == 17) ? sdSeg7(gp, 0x6D, 0.18) : sdGearChar(gp, glyph, false, 0.17);
                    col = mix(col, gc, aaCov(dG, 0.18));
                }
            }
            // 6. Turn Right
            if (tR) {
                a = aaCov(sdTurnArrow((xy - vec2(144.0, 26.0)) / 8.5, 1.0), 0.12);
                col = mix(col, PAL_GREEN, a);
            }
        }
    }
    return vec4(col, tex.a);
}

// --- Dynamic live overlay inside native_cluster.h (640x132) ---
vec4 drawNativeCluster(vec2 fragPx) {
    float lift = (uHudView.w > 0.5) ? 62.0 : 12.0;
    vec2 xy = fragPx - vec2(640.0, lift);
    if (xy.x < 0.0 || xy.x >= 640.0 || xy.y < 0.0 || xy.y >= 132.0)
        return vec4(0.0);

    vec4 tex = texelFetch(scene, ivec2(xy), 0);
    vec3 col = tex.rgb;
    float nightDim = (rt.y > 2.5) ? 0.88 : 1.0;

    uint fl = uint(uHudDrive.z + 0.5);
    bool haz = (fl & F_HAZARD) != 0u;
    bool blk = blinkPulse(fl, uHudDrive.w);
    bool tL = (haz || (fl & F_TURN_L) != 0u) && blk;
    bool tR = (haz || (fl & F_TURN_R) != 0u) && blk;
    bool hi = (fl & F_HIGH_BEAM) != 0u;
    bool lo = (fl & F_LOW_BEAM) != 0u;
    bool absOn = (fl & F_ABS) != 0u;
    bool hb = (fl & F_HANDBRAKE) != 0u;
    bool inPark = (fl & F_IN_PARK) != 0u;
    bool isAuto = (fl & F_AUTO) != 0u;
    bool shift = (fl & F_SHIFT_UP) != 0u;

    // 1. Speed well (x=14..202, GL y=14..118): amber 7-seg KM/H + crisp MPH
    float spdKmh = max(0.0, uHudMotion.x);
    int kmh = int(spdKmh + 0.5);
    int mph = int(spdKmh * 0.621371 + 0.5);
    if (xy.x >= 20.0 && xy.x <= 152.0 && xy.y >= 18.0 && xy.y <= 104.0) {
        float dKmh = sdRightInt(xy - vec2(126.0, 74.0), kmh, 3, 29.0, 24.0, 0.14);
        col = mix(col, PAL_AMBER_HI * nightDim, aaCov(dKmh, 0.9));
        float dMph = sdRightInt(xy - vec2(134.0, 32.0), mph, 3, 12.0, 9.0, 0.16);
        col = mix(col, PAL_TEXT * nightDim, aaCov(dMph, 0.8));
    }

    // 2. Gear well (x=212..298, GL y=14..118)
    if (xy.x >= 216.0 && xy.x <= 294.0 && xy.y >= 20.0 && xy.y <= 108.0) {
        int g = int(uHudDrive.x + 0.5);
        vec3 gc = (shift && fract(uHudDrive.w * 5.0) < 0.5) ? PAL_AMBER_HI
                : (g == 0 ? PAL_RED : (inPark || g == 1 ? PAL_AMBER : PAL_TEXT));
        float dG = sdGearChar((xy - vec2(255.0, 68.0)) / vec2(20.0, 25.0), g, inPark, 0.14);
        col = mix(col, gc * nightDim, aaCov(dG, 0.06));
        // Auto/Manual tiny indicator pill glow dot inside bottom box (y_gl = 29)
        float dDot = length(xy - vec2(236.0, 29.5)) - 2.6;
        col = mix(col, isAuto ? PAL_GREEN : PAL_AMBER, aaCov(dDot, 0.7));
    }

    // 3. Telltale rail (x=312..500, GL y=84..116, centered at y_gl=100)
    if (xy.x >= 312.0 && xy.x <= 500.0 && xy.y >= 84.0 && xy.y <= 116.0) {
        if (tL) col = mix(col, PAL_GREEN, aaCov(sdTurnArrow((xy - vec2(330.0, 100.0)) / 8.5, -1.0), 0.12));
        if (hi || lo) col = mix(col, hi ? PAL_BLUE : PAL_GREEN, aaCov(sdHeadlightIcon((xy - vec2(366.0, 100.0)) / 8.0, hi), 0.12));
        if (absOn) col = mix(col, PAL_AMBER_HI, aaCov(sdCircleLamp((xy - vec2(404.0, 100.0)) / 8.8), 0.12));
        if (hb) col = mix(col, PAL_RED, aaCov(sdCircleLamp((xy - vec2(442.0, 100.0)) / 8.4), 0.12));
        if (tR) col = mix(col, PAL_GREEN, aaCov(sdTurnArrow((xy - vec2(480.0, 100.0)) / 8.5, 1.0), 0.12));
    }

    // 4. 24-tick Midtown Madness vertical RPM bar graph (x=318..496, GL y=36..64)
    if (xy.x >= 318.0 && xy.x <= 498.0 && xy.y >= 34.0 && xy.y <= 66.0) {
        float maxRpm = max(uHudMotion.w, max(uHudMotion.z * 1.12, 8000.0));
        float rpmFrac = clamp(uHudMotion.y / maxRpm, 0.0, 1.0);
        float redFrac = clamp(uHudMotion.z / maxRpm, 0.5, 1.0);
        float fi = floor((xy.x - 320.0) / 7.3);
        if (fi >= 0.0 && fi < 24.0) {
            float bx = 320.0 + fi * 7.3;
            float bh = 10.0 + fi * 0.72;
            float localX = xy.x - bx;
            if (localX >= 0.0 && localX <= 4.8 && xy.y >= 36.0 && xy.y <= 36.0 + bh) {
                float f = (fi + 0.5) / 24.0;
                vec3 barCol = (f >= redFrac) ? PAL_RED
                            : (f >= redFrac * 0.85) ? PAL_AMBER_HI
                            : PAL_STEEL_BLU;
                col = (f <= rpmFrac) ? barCol * nightDim : PAL_SLOT_OFF;
            }
        }
    }

    // 5. Top-down 5-zone car damage silhouette (cx=570, y_top=74 -> GL cy=58)
    if (xy.x >= 544.0 && xy.x <= 596.0 && xy.y >= 20.0 && xy.y <= 96.0) {
        float dF = max(uHudDmg.x, 0.0);
        float dR = max(uHudDmg.y, 0.0);
        float dL = max(uHudDmg.z, 0.0);
        float dRi = max(uHudDmg.w, 0.0);
        float dE = (uHudPost.w > 0.0) ? uHudPost.w : uHudVeh.z;
        // Zone boxes match hud_native.py converted to GL y = 132 - y_top:
        // Front: x[554..586], y_top[40..51] -> y_gl[81..92]
        // Rear:  x[554..586], y_top[97..108] -> y_gl[24..35]
        // Left:  x[550..560], y_top[53..95] -> y_gl[37..79]
        // Right: x[580..590], y_top[53..95] -> y_gl[37..79]
        // Eng:   x[562..578], y_top[55..78] -> y_gl[54..77]
        float mF = aaCov(sdRoundBox(xy - vec2(570.0, 86.5), vec2(15.0, 4.5), 3.0), 0.7);
        float mR = aaCov(sdRoundBox(xy - vec2(570.0, 29.5), vec2(15.0, 4.5), 3.0), 0.7);
        float mL = aaCov(sdRoundBox(xy - vec2(555.0, 58.0), vec2(4.2, 20.0), 1.5), 0.7);
        float mRi = aaCov(sdRoundBox(xy - vec2(585.0, 58.0), vec2(4.2, 20.0), 1.5), 0.7);
        float mE = aaCov(sdRoundBox(xy - vec2(570.0, 65.5), vec2(7.0, 10.5), 1.5), 0.7);
        if (mF > 0.0) col = mix(col, dmgZoneColor(dF), mF * 0.78);
        if (mR > 0.0) col = mix(col, dmgZoneColor(dR), mR * 0.78);
        if (mL > 0.0) col = mix(col, dmgZoneColor(dL), mL * 0.78);
        if (mRi > 0.0) col = mix(col, dmgZoneColor(dRi), mRi * 0.78);
        if (mE > 0.0) col = mix(col, dmgZoneColor(dE), mE * 0.78);
    }

    return vec4(col, tex.a);
}

void main() {
    vec2 outSize = (uHudView.x > 100.0 && uHudView.y > 100.0)
                 ? uHudView.xy : vec2(1920.0, 1080.0);
    vec2 uv = gl_FragCoord.xy / outSize;
    vec2 size = textureSize(scene, 0);

    // --- Hardware-alpha-blended native HUD overlay passes (NO orb!) ---
    if (size.x == 680.0) {
        outColor = drawNativeTipBar(gl_FragCoord.xy);
        return;
    }
    if (size.x == 640.0) {
        outColor = drawNativeCluster(gl_FragCoord.xy);
        return;
    }
    if (size.x == 1020.0) {
        vec2 xy = gl_FragCoord.xy - vec2(450.0, 12.0);
        if (xy.x < 0.0 || xy.x >= 1020.0 || xy.y < 0.0 || xy.y >= 42.0) {
            outColor = vec4(0.0);
            return;
        }
        vec4 tex = texelFetch(scene, ivec2(xy), 0);
        float alphaScale = (uHudView.x > 0.0) ? clamp(uHudPost.z, 0.0, 1.0) : 1.0;
        outColor = vec4(tex.rgb, tex.a * alphaScale);
        return;
    }
    if (size.x == 224.0) {
        vec2 xy = gl_FragCoord.xy - vec2(1688.0, 160.0);
        if (xy.x < 0.0 || xy.x >= 224.0 || xy.y < 0.0 || xy.y >= 760.0) {
            outColor = vec4(0.0);
            return;
        }
        outColor = texelFetch(scene, ivec2(xy), 0);
        return;
    }

    // --- Dedicated FSR 1 RCAS-only second pass (optional two-pass mode) ---
    float hudMask = nativeHudMask(uv);
    float invHud = 1.0 - hudMask;
    if (uHudPost.y > 0.5) {
        uvec4 rCon;
        float stops = (uHudPost.x > 0.01) ? uHudPost.x : 0.45;
        FsrRcasCon(rCon, stops);
        ivec2 maxP = ivec2(size) - 1;
        ivec2 sp = clamp(ivec2(gl_FragCoord.xy), ivec2(0), maxP);
        vec3 e = texelFetch(scene, sp, 0).rgb;
        vec3 b = texelFetch(scene, clamp(sp + ivec2( 0, -1), ivec2(0), maxP), 0).rgb;
        vec3 d = texelFetch(scene, clamp(sp + ivec2(-1,  0), ivec2(0), maxP), 0).rgb;
        vec3 f = texelFetch(scene, clamp(sp + ivec2( 1,  0), ivec2(0), maxP), 0).rgb;
        vec3 h = texelFetch(scene, clamp(sp + ivec2( 0,  1), ivec2(0), maxP), 0).rgb;
        vec3 sharp = rcas5Tap(e, b, d, f, h, rCon, 1.0);
        outColor = vec4(mix(e, sharp, invHud), 1.0);
        return;
    }

    // --- 1. Upscale (AMD FSR 1 EASU) + FSR 1 RCAS sharpening ---
    vec3 rgb;
    if (size.x < outSize.x - 1.0) {
        uvec4 a, b, c, d;
        FsrEasuCon(a, b, c, d, size.x, size.y, size.x, size.y, outSize.x, outSize.y);
        FsrEasuF(rgb, uvec2(gl_FragCoord.xy), a, b, c, d);
        // Single-pass post-EASU RCAS refinement (skipped if caller runs dedicated pass 2)
        uvec4 rCon;
        float stops = (uHudPost.x > 0.01) ? uHudPost.x : 0.65;
        FsrRcasCon(rCon, stops);
        vec2 stepUV = 0.72 / size;
        vec3 rb = texture(scene, uv + vec2(0.0, -stepUV.y)).rgb;
        vec3 rd = texture(scene, uv + vec2(-stepUV.x, 0.0)).rgb;
        vec3 rf = texture(scene, uv + vec2( stepUV.x, 0.0)).rgb;
        vec3 rh = texture(scene, uv + vec2(0.0,  stepUV.y)).rgb;
        rgb = mix(rgb, rcas5Tap(rgb, rb, rd, rf, rh, rCon, 1.0), invHud);
    } else {
        vec3 e = texture(scene, uv).rgb;
        // Native 1080p subtle RCAS (exact 1px cross, zero haloing over HUD)
        uvec4 rCon;
        float stops = (uHudPost.x > 0.01) ? uHudPost.x : 0.90;
        FsrRcasCon(rCon, stops);
        ivec2 maxP = ivec2(size) - 1;
        ivec2 sp = clamp(ivec2(uv * size), ivec2(0), maxP);
        vec3 rb = texelFetch(scene, clamp(sp + ivec2( 0, -1), ivec2(0), maxP), 0).rgb;
        vec3 rd = texelFetch(scene, clamp(sp + ivec2(-1,  0), ivec2(0), maxP), 0).rgb;
        vec3 rf = texelFetch(scene, clamp(sp + ivec2( 1,  0), ivec2(0), maxP), 0).rgb;
        vec3 rh = texelFetch(scene, clamp(sp + ivec2( 0,  1), ivec2(0), maxP), 0).rgb;
        rgb = mix(e, rcas5Tap(e, rb, rd, rf, rh, rCon, 1.0), invHud * 0.75);
    }

    vec3 origHudSafe = rgb;
    float z = texture(depthMap, uv).r;
    float notSky = 1.0 - smoothstep(0.9994, 0.99995, z);

    // Sample RT lighting (backward compatible with binding=2 light.bin layout)
    vec4 lSample = vec4(0.0);
    float rtMask = 0.0;
    float carMask = 1.0 - smoothstep(0.75, 1.08, length((uv - vec2(0.5, 0.39)) / vec2(0.132, 0.205)));
    vec4 specular = vec4(0.);
    if (rt.x > 0.5 && invHud > 0.01) {
        lSample = texture(lighting, uv);
        float valid = (rt.w > 0.5) ? step(0.10, lSample.a) : smoothstep(0.5, 1.0, lSample.a);
        rtMask = valid * invHud * notSky;
        if (rt.z > .5) {
            specular = texture(rtRefl,uv);
            vec2 q = texture(hitUV,uv).rg;
            if(q.x>.01 && q.y>.12 && q.y<.84)
                specular.rgb=mix(specular.rgb,textureLod(scene,q,0.).rgb,.76);
            float paint = smoothstep(.74,.98,specular.a);
            float gloss = mix(.12,.28,1.-abs(lSample.b));
            rgb = mix(rgb,specular.rgb,gloss*paint*rtMask*(rt.y==3.0?.22:1.));
        }
    }

    // --- 2. Physically motivated wet-road reflection & dry asphalt clearcoat ---
    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float chroma = max(rgb.r, max(rgb.g, rgb.b)) - min(rgb.r, min(rgb.g, rgb.b));
    float neutral = 1.0 - smoothstep(0.045, 0.16, chroma);
    // Separate dark asphalt from bright gray concrete sidewalks!
    float asphaltLuma = (1.0 - smoothstep(0.30, 0.48, luma)) * smoothstep(0.03, 0.085, luma);
    float roadBand = (1.0 - smoothstep(0.30, 0.47, uv.y)) * smoothstep(0.05, 0.15, uv.y);
    // When RT normal is live, require upward-facing road surface (reject walls/buildings!)
    float upNormal = 1.0;
    if (rt.x > 0.5) {
        float ny = (rt.w > 0.5) ? clamp((lSample.a - 0.1) / 0.9, 0.0, 1.0) : lSample.b;
        upNormal = mix(1.0, smoothstep(0.55, 0.88, ny), smoothstep(0.3, 0.9, lSample.a));
    }
    float wet = step(0.5, drive.y);
    float roadMask = roadBand * neutral * asphaltLuma * upNormal * (1.0 - carMask * 0.92) * invHud * notSky;

    if (roadMask > 0.01) {
        // Grazing Schlick Fresnel (stronger near horizon, weaker directly under bumper)
        float cosTheta = clamp((0.49 - uv.y) * 2.15, 0.06, 1.0);
        float f0 = wet > 0.5 ? 0.045 : 0.025;
        float fresnel = f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);

        if (rt.z > 0.5 && rtMask > 0.01) {
            // Optional upgraded binding=3 RT reflection texture (RGB=color, A=confidence)
            vec4 reflRT = specular;
            float rStr = (wet > 0.5 ? .18 + .75*fresnel : .025 + .19*fresnel) * roadMask
                * rtMask * step(.3,reflRT.a) * (rt.y==3.0?.28:1.);
            rgb = mix(rgb * (wet > 0.5 ? 0.86 : 0.98), reflRT.rgb, clamp(rStr, 0.0, 0.46));
        } else if (wet > 0.5) {
            // Graceful fallback: subtle screen-space wet puddle reflection + rain ripples
            float t = 6.2831853 * drive.w;
            float r1 = sin(uv.x * 95.0 + uv.y * 410.0 + t * 2.0);
            float r2 = sin(uv.x * 180.0 - uv.y * 620.0 - t * 3.0);
            vec2 ripple = vec2(r1 * 0.0012, (r1 + r2) * 0.0018);
            vec2 q = clamp(vec2(uv.x, 0.92 - uv.y) + ripple, vec2(0.01, 0.45), vec2(0.99, 0.90));
            // Suppress reflection pull from HUD/mirror bands or harsh sky whites
            vec3 s0 = texture(scene, q).rgb;
            vec3 s1 = texture(scene, q + vec2(0.0, 0.006)).rgb;
            vec3 s2 = texture(scene, q - vec2(0.0, 0.006)).rgb;
            vec3 refl = (s0 * 2.0 + s1 + s2) * 0.25;
            refl = min(refl, vec3(0.88));
            float skyVis = (rt.x > 0.5) ? mix(0.45, 1.0, lSample.g) : 0.80;
            float rAmt = clamp(fresnel * 0.88 * roadMask * skyVis, 0.0, 0.30);
            rgb = mix(rgb * 0.88, refl, rAmt);
        } else {
            // Dry asphalt subtle grazing sky clearcoat (restrained 2026 PBR depth)
            vec3 skyTint = (rt.y == 3.0) ? vec3(0.14, 0.18, 0.26) : vec3(0.48, 0.62, 0.80);
            rgb += skyTint * fresnel * 0.09 * roadMask * (rt.x > 0.5 ? lSample.g : 0.65);
        }
    }

    // --- 3. RT direct sun / soft-shadow + sky-bounce GI shading ---
    if (rtMask > 0.01) {
        if (rt.w > 0.5) {
            // Optional packed V2: r=softSun, g=hemiAO, b=skyGI, a=upNormal/hit
            float sun = lSample.r;
            float ao = mix(0.68, 1.0, lSample.g);
            vec3 keyCol = (rt.y == 3.0) ? vec3(0.72, 0.78, 0.92) : mix(vec3(0.78, 0.83, 0.92), vec3(1.10, 1.07, 1.01), sun);
            rgb *= mix(vec3(1.0), keyCol * ao, rtMask * 0.74);
            rgb += vec3(0.42, 0.56, 0.78) * lSample.b * rtMask * 0.055 * (rt.y == 3.0 ? 0.35 : 1.0);
        } else {
            // Existing light.bin: r=sunLit, g=skyVis, b=max(n.y,0), a=hitValid
            vec3 daylight = (rt.y == 3.0)
                          ? mix(vec3(0.80, 0.82, 0.88), vec3(1.02, 1.00, 0.96), lSample.g)
                          : mix(vec3(0.73, 0.79, 0.90), vec3(1.11, 1.07, 1.01), lSample.r);
            rgb *= mix(vec3(1.0), daylight * (.84 + .25*lSample.g), rtMask * .86);
            float spec = (wet > 0.5 ? 0.12 : 0.032) * lSample.g * lSample.b * rtMask * neutral * asphaltLuma;
            rgb += vec3(0.54, 0.68, 0.90) * spec;
        }
    }

    // --- 4. Speed sensation: peripheral radial streaks (60 -> 280 km/h) ---
    vec2 centered = uv - vec2(0.5, 0.48);
    float speedT = smoothstep(16.67, 77.78, drive.x); // 60 km/h .. 280 km/h
    float radDist = length(vec2(centered.x * 1.12, centered.y));
    float streakMask = speedT * smoothstep(0.30, 0.60, radDist) * invHud * (1.0 - carMask);
    if (streakMask > 0.01) {
        vec2 dir = centered * (0.015 * streakMask);
        vec3 s = texture(scene, clamp(uv - dir, 0.002, 0.998)).rgb * 0.40
               + texture(scene, clamp(uv - dir * 2.0, 0.002, 0.998)).rgb * 0.35
               + texture(scene, clamp(uv - dir * 3.2, 0.002, 0.998)).rgb * 0.25;
        rgb = mix(rgb, s, clamp(streakMask * 0.52, 0.0, 0.48));
    }

    // --- 5. Contact AO + subtle normalized ACES filmic grade ---
    float ao = 1.0 - 0.28 * contactAO(uv) * invHud;
    vec3 lin = pow(max(rgb * ao, vec3(0.0)), vec3(2.2));
    // Gentle exposure bias keeps 1999 Chicago daylight crisp & bright (never muddy)
    vec3 film = acesNorm(lin * 1.08);
    vec3 balanced = mix(lin, film, 0.42);
    // Warm sunlit highlights / subtly cool shadows (restored gently for night)
    if (rt.y != 3.0) {
        float lumL = dot(balanced, vec3(0.2126, 0.7152, 0.0722));
        balanced *= mix(vec3(0.98, 0.99, 1.02), vec3(1.02, 1.01, 0.985), smoothstep(0.15, 0.75, lumL));
    }
    vec3 graded = pow(clamp(balanced, 0.0, 1.0), vec3(1.0 / 2.2));
    float gLum = dot(graded, vec3(0.2126, 0.7152, 0.0722));
    graded = clamp(mix(vec3(gLum), graded, 1.04), 0.0, 1.0);

    // Subtle speed-reactive micro-vignette (strictly outside HUD & center road)
    float vigStrength = mix(0.045, 0.16, speedT);
    float vig = 1.0 - vigStrength * smoothstep(0.36, 0.80, radDist) * invHud;
    graded *= vig;

    // Optional restrained cabin framing ONLY when Cockpit mode (hudMode == 2)
    if (int(uHudView.z + 0.5) == 2 && invHud > 0.01) {
        float roof = smoothstep(0.935, 0.995, uv.y) * 0.48;
        float ax = min(uv.x, 1.0 - uv.x);
        float pillarW = mix(0.044, 0.022, uv.y);
        float pillar = (1.0 - smoothstep(pillarW - 0.004, pillarW + 0.004, ax)) * 0.65;
        graded = mix(graded, vec3(0.022, 0.022, 0.020), max(roof, pillar) * invHud);
    }

    // Preserve native Midtown HUD pixel-sharp (no RT, blur, AO, grade, or vignette)
    outColor = vec4(mix(graded, origHudSafe, hudMask), 1.0);
}
