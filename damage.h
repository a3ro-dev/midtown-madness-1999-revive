/*
 * damage.h — Freestanding realistic vehicle damage & consequences model
 * for Midtown Madness Remix (Open1560 build 104).
 *
 * Design rules:
 *   - 100% freestanding 32-bit-friendly C: zero libc headers, zero malloc,
 *     zero math.h. Safe to include directly inside the MinGW i686 DLL
 *     (renderer.c / driving.h) AND inside Linux x86_64 host tests.
 *   - Every symbol is prefixed `dmg` / `Dmg` / `DMG_` and functions are
 *     `static` to avoid clashing with driving.h (`absolute`, `bounded`,
 *     `vSin`, `vCos`, `smooth`, `F`, `I`, `PTR`) or vehicle.h (`veh*`).
 *   - SI units throughout: kg, m, s, m/s, N, N*s, J, rad, deg C.
 *
 * Coordinate convention (car-local frame, anchored at CG):
 *   x : +RIGHT  (-x = left),    dot(worldVec,  ICS.World.m0)
 *   y : +UP     (-y = down),    dot(worldVec,  ICS.World.m1)
 *   z : +FRONT  (-z = rear),    dot(worldVec, -ICS.World.m2)
 *
 * Note on signed outputs:
 *   - `steeringOffset` > 0 pulls RIGHT (+x); < 0 pulls LEFT (-x).
 *     In stock mmCarSim::Steering, + is LEFT, so negate when writing stock!
 *   - `brakeBiasShift` > 0 pulls RIGHT under braking (left brake weaker);
 *     < 0 pulls LEFT under braking (right brake weaker).
 *   - `toeOffset[i]` > 0 = toe-in (wheel angled toward car centerline).
 *   - `camberOffset[i]` > 0 = negative camber lost / leans outward (positive
 *     camber convention: top of wheel tilted away from centerline).
 *
 * Wheel index order matches mmCarSim:
 *   0 = FL (Front Left), 1 = FR (Front Right),
 *   2 = BL (Back Left),  3 = BR (Back Right).
 */
#ifndef DAMAGE_H
#define DAMAGE_H

/* ── Constants & enums ────────────────────────────────────────────────── */

#define DMG_WHEEL_FL 0
#define DMG_WHEEL_FR 1
#define DMG_WHEEL_BL 2
#define DMG_WHEEL_BR 3
#define DMG_NUM_WHEELS 4

#define DMG_ZONE_FRONT 0
#define DMG_ZONE_REAR 1
#define DMG_ZONE_LEFT 2
#define DMG_ZONE_RIGHT 3
#define DMG_ZONE_ROOF 4
#define DMG_ZONE_UNDERBODY 5
#define DMG_NUM_ZONES 6

/* Warning flags exposed in DmgSummary.warningFlags */
#define DMG_WARN_ENGINE    (1u << 0)
#define DMG_WARN_OVERHEAT  (1u << 1)
#define DMG_WARN_COOLANT   (1u << 2)
#define DMG_WARN_TRANS     (1u << 3)
#define DMG_WARN_STEERING  (1u << 4)
#define DMG_WARN_BRAKES    (1u << 5)
#define DMG_WARN_TYRE      (1u << 6)
#define DMG_WARN_WHEEL     (1u << 7)
#define DMG_WARN_WRITEOFF  (1u << 8)
#define DMG_WARN_STALLED   (1u << 9)

/* Thermal constants (degrees Celsius) */
#define DMG_TEMP_AMBIENT_C     22.0f
#define DMG_TEMP_NOMINAL_C     88.0f
#define DMG_TEMP_WARN_C       105.0f
#define DMG_TEMP_FADE_START_C 108.0f
#define DMG_TEMP_OVERHEAT_C   125.0f
#define DMG_TEMP_COOL_RESET_C 102.0f

/* ── Data structures ──────────────────────────────────────────────────── */

typedef struct {
  float x, y, z;
} DmgVec3;

/* Vehicle geometry & physical specification (all SI).
 * Zeroed fields receive sensible passenger-car defaults in dmgInit(). */
typedef struct {
  float mass;         /* kg (default 1300) */
  float length;       /* bumper-to-bumper m (default 4.2) */
  float width;        /* overall body width m (default 1.8) */
  float height;       /* roof-to-sill body height m (default 1.4) */
  float wheelbase;    /* front-to-rear axle distance m (default 2.6) */
  float track;        /* left-to-right tyre centerline m (default 1.5) */
  DmgVec3 cgOffset;   /* CG offset relative to geometric center (m, car-local) */
  float yawInertia;   /* kg*m^2 about vertical axis (0 -> box estimate) */
  float pitchInertia; /* kg*m^2 about lateral axis (0 -> box estimate) */
  float rollInertia;  /* kg*m^2 about longitudinal axis (0 -> box estimate) */
  float ruggedness;   /* structural strength factor (0 -> mass-scaled default) */
  float initialTempC; /* starting coolant temp (0 -> DMG_TEMP_NOMINAL_C) */
  int engineRear;     /* 0 = front engine (default), 1 = rear/mid engine */
  int drivetrainType; /* 0 = RWD, 1 = FWD, 2 = AWD */
  int numForwardGears;/* forward gears (default 5, range 1..7) */
  int _pad;
} DmgCarSpec;

/* Single collision input in car-local frame (CG origin, x=right, y=up, z=fwd). */
typedef struct {
  /* Velocity of THIS car relative to the other object (v_car - v_other), m/s.
   * Example: 50 km/h head-on into static wall => (0, 0, +13.89).
   * Example: stationary car T-boned from left by 14 m/s car => (-14, 0, 0).
   * Example: stationary car rear-ended by 12 m/s car => (0, 0, -12). */
  DmgVec3 closingVel;
  /* Contact point relative to car CG (m, car-local). */
  DmgVec3 contactOffset;
  /* Optional unit normal pointing OUTWARD from car toward obstacle.
   * Leave (0,0,0) to infer from the car bounding-box face at contactOffset. */
  DmgVec3 normalOutward;
  /* Mass of the other object in kg. <= 0 means static/immovable (wall/kerb). */
  float otherMass;
  /* Optional surface friction coefficient for scrape (0 -> default 0.35). */
  float friction;
  /* Optional override multiplier for impact hardness (0 -> default 1.0). */
  float hardness;
} DmgImpact;

/* Per-corner mechanical state (0 = pristine, 1 = destroyed). */
typedef struct {
  float suspension;    /* spring/damper structural damage (0..1) */
  float alignment;     /* wishbone/knuckle bend magnitude (0..1) */
  float tyre;          /* carcass/sidewall structural damage (0..1) */
  float tyrePressure;  /* inflation ratio (1 = full, 0 = flat/shredded) */
  float punctureRate;  /* pressure loss rate (1/s) */
  float wheelLock;     /* hub/bearing seizure or fender rub (0..1) */
  float brake;         /* caliper/line/rotor damage (0..1) */
  float toeOffset;     /* rad, + = toe-in */
  float camberOffset;  /* rad, + = positive camber lean-out */
  int detached;        /* 1 = wheel detached from hub */
} DmgWheelState;

/* Outputs consumed by vehicle.h / driving.h / suspension.h each frame. */
typedef struct {
  /* Powertrain */
  float enginePower;       /* 0..1 torque/HP multiplier */
  float engineRoughness;   /* 0..1 misfire roughness for haptics/audio */
  float transEfficiency;   /* 0..1 drivetrain torque efficiency */
  float shiftDelayMul;     /* >= 1.0 shift duration multiplier */
  int stuckGear;           /* -1 = free, else locked mmTransmission gear id */
  int stalled;             /* 1 = engine currently stopped (dead or overheat) */
  int overheated;          /* 1 = thermal overheat latch active */
  int writtenOff;          /* 1 = chassis integrity depleted */

  /* Steering & braking */
  float steeringOffset;    /* rad, + = pulls RIGHT, - = pulls LEFT */
  float steeringLockMul;   /* 0.45..1.0 multiplier on max road-wheel angle */
  float steeringPlay;      /* 0..0.20 deadzone/lash fraction */
  float brakeForceMul;     /* 0..1 overall braking multiplier */
  float brakeBiasShift;    /* -1..+1, + = pulls RIGHT under braking */

  /* Aerodynamics & body */
  float extraAeroDrag;     /* additive dimensionless drag delta (e.g. 0..0.45) */
  float downforceMul;      /* 0.45..1.0 multiplier on downforce */
  float smokeIntensity;    /* 0..1 hood smoke/steam visual & cue level */

  /* Per-wheel (FL, FR, BL, BR) */
  float tyreGrip[DMG_NUM_WHEELS];       /* 0.25..1.0 grip multiplier */
  float wheelDragRatio[DMG_NUM_WHEELS]; /* drag / (m*g/4), >= 0 */
  float wheelDragN[DMG_NUM_WHEELS];     /* extra drag force (N), >= 0 */
  float springMul[DMG_NUM_WHEELS];      /* 0.30..1.0 spring rate multiplier */
  float damperMul[DMG_NUM_WHEELS];      /* 0.15..1.0 damper rate multiplier */
  float toeOffset[DMG_NUM_WHEELS];      /* rad, + = toe-in */
  float camberOffset[DMG_NUM_WHEELS];   /* rad, + = positive camber */
  float wheelWobble[DMG_NUM_WHEELS];    /* 0..1 wobble/flat-spot amplitude */
  int wheelDetached[DMG_NUM_WHEELS];    /* 0/1 */

  /* Health & thermal readouts */
  float coolantTempC;      /* deg C */
  float coolantLevel;      /* 0..1 */
  float integrity;         /* 0..1 remaining structural integrity */
  float overallDamage;     /* 0..1 weighted total damage */
} DmgEffects;

/* Per-impact event descriptor for haptics, audio, and telemetry cues. */
typedef struct {
  int accepted;            /* 1 if impact crossed noise floor */
  int hitZone;             /* DMG_ZONE_* */
  int hitWheel;            /* -1 if none, else 0..3 (FL,FR,BL,BR) */
  float deltaV;            /* CG delta-v magnitude (m/s) */
  float closingNormal;     /* normal closing speed v_n (m/s) */
  float closingTangent;    /* scrape tangential speed v_t (m/s) */
  float impulseNs;         /* normal impulse magnitude J_n (N*s) */
  float crushEnergyJ;      /* plastic deformation energy (J) */
  float scrapeEnergyJ;     /* frictional scrape energy (J) */
  float specificEnergy;    /* crush energy / (mass * ruggedness), J/kg */
  float severity;          /* normalized 0..1 severity for FX/haptics */
  DmgVec3 impulseDir;      /* unit force direction applied TO car (car-local) */

  /* Haptic cue channels (0..1) */
  float hapticLeft;        /* directional left-side emphasis */
  float hapticRight;       /* directional right-side emphasis */
  float hapticBrake;       /* brake/front-end kick */
  float hapticThump;       /* low-frequency chassis thump */
  float hapticScrape;      /* high-frequency metallic scrape */
  float durationMs;        /* suggested pulse duration in ms */

  /* Discrete state transitions triggered by this impact */
  unsigned puncturedMask;  /* bit i = wheel i punctured this hit */
  int bentSteering;        /* 1 if steering bias changed noticeably */
  int radiatorBurst;       /* 1 if radiator crossed leak threshold */
  int triggeredWriteOff;   /* 1 if chassis hit write-off on this impact */
} DmgImpactEvent;

/* Integer-percent summary for HUD / agent telemetry / logging. */
typedef struct {
  int overallPct;          /* 0..100 */
  int structurePct;        /* 0..100 */
  int enginePct;           /* 0..100 */
  int radiatorPct;         /* 0..100 */
  int transmissionPct;     /* 0..100 */
  int steeringPct;         /* 0..100 */
  int brakesPct;           /* 0..100 (average brake loss) */
  int bodyPct;             /* 0..100 */
  int coolantPct;          /* 0..100 remaining coolant */
  int coolantTempC;        /* rounded deg C */
  int wheelPct[DMG_NUM_WHEELS];       /* combined corner damage 0..100 */
  int tyrePct[DMG_NUM_WHEELS];        /* tyre/flat damage 0..100 */
  int suspPct[DMG_NUM_WHEELS];        /* suspension damage 0..100 */
  int brakeCornerPct[DMG_NUM_WHEELS]; /* corner brake damage 0..100 */
  int zonePct[DMG_NUM_ZONES];         /* FRONT,REAR,LEFT,RIGHT,ROOF,UNDER */
  int stalled;
  int overheated;
  int writtenOff;
  int stuckGear;
  unsigned warningFlags;
} DmgSummary;

/* Persistent per-vehicle damage state. */
typedef struct {
  DmgCarSpec spec;

  /* Core subsystem damages (0 = pristine, 1 = destroyed) */
  float engine;
  float radiator;
  float transmission;
  float steering;
  float steeringBias;      /* signed persistent rack/tie-rod bias, rad */
  float body;
  float structure;
  float bodyZone[DMG_NUM_ZONES];
  DmgWheelState wheel[DMG_NUM_WHEELS];

  /* Thermal & runtime state */
  float coolantLevel;      /* 1 = full, 0 = dry */
  float coolantTempC;      /* deg C */
  float misfirePhase;      /* rad, deterministic rough-running phase */
  float simTime;           /* s elapsed since init/reset */
  int stuckGear;           /* -1 = normal, else locked gear index */
  int engineDead;          /* 1 = permanent mechanical seizure */
  int overheated;          /* 1 = latched until cooled below reset temp */
  int writtenOff;          /* 1 = structural write-off */
  unsigned impactCount;

  /* Derived outputs & last impact */
  DmgEffects effects;
  DmgImpactEvent lastEvent;
} DmgState;

/* Freestanding inline qualifier avoids -Wunused-function when a TU calls
 * only a subset of helpers. */
#if defined(__GNUC__) || defined(__clang__)
#define DMG_FN static inline __attribute__((unused))
#else
#define DMG_FN static inline
#endif

/* ── Freestanding math helpers (dmg-prefixed, no libc/math.h) ─────────── */

DMG_FN float dmgAbs(float x) { return x < 0.0f ? -x : x; }

DMG_FN float dmgMin(float a, float b) { return a < b ? a : b; }

DMG_FN float dmgMax(float a, float b) { return a > b ? a : b; }

DMG_FN float dmgClamp(float x, float lo, float hi) {
  if (!(x == x))
    return lo;
  return x < lo ? lo : (x > hi ? hi : x);
}

DMG_FN int dmgFinite(float x) {
  return (x == x) && (x <= 3.4e38f) && (x >= -3.4e38f);
}

DMG_FN float dmgClean(float x, float fallback) {
  return dmgFinite(x) ? x : fallback;
}

DMG_FN float dmgLerp(float a, float b, float t) { return a + (b - a) * t; }

DMG_FN float dmgSmooth(float e0, float e1, float x) {
  float denom = e1 - e0;
  if (dmgAbs(denom) < 1e-6f)
    return x >= e1 ? 1.0f : 0.0f;
  float t = dmgClamp((x - e0) / denom, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

DMG_FN float dmgSqrt(float x) {
  if (!dmgFinite(x) || x <= 0.0f)
    return 0.0f;
  union {
    float f;
    unsigned u;
  } v;
  v.f = x;
  v.u = 0x1fbd1df5u + (v.u >> 1);
  float g = v.f;
  g = 0.5f * (g + x / g);
  g = 0.5f * (g + x / g);
  g = 0.5f * (g + x / g);
  g = 0.5f * (g + x / g);
  return g;
}

/* Fast exp(x) for thermal relaxation; accurate to <1e-5 for x in [-40, 20]. */
DMG_FN float dmgExp(float x) {
  if (!dmgFinite(x))
    return 0.0f;
  if (x <= -80.0f)
    return 0.0f;
  if (x >= 20.0f)
    return 485165195.0f;
  const float invLn2 = 1.4426950408889634f;
  const float ln2 = 0.6931471805599453f;
  float kf = x * invLn2;
  int k = (int)(kf >= 0.0f ? (kf + 0.5f) : (kf - 0.5f));
  float r = x - (float)k * ln2;
  /* Degree-5 Taylor around 0 with |r| <= 0.347 */
  float p = 1.0f + r * (1.0f + r * (0.5f + r * (0.16666667f +
            r * (0.041666668f + r * 0.008333334f))));
  if (k < -126)
    return 0.0f;
  if (k > 127)
    return 3.4e38f;
  union {
    float f;
    unsigned u;
  } s;
  s.u = (unsigned)(k + 127) << 23;
  return p * s.f;
}

DMG_FN float dmgSin(float x) {
  if (!dmgFinite(x))
    return 0.0f;
  const float pi = 3.14159265f;
  const float twoPi = 6.28318530f;
  float q = (float)(int)(x / twoPi);
  x -= q * twoPi;
  if (x > pi)
    x -= twoPi;
  if (x < -pi)
    x += twoPi;
  int neg = x < 0.0f;
  if (neg)
    x = -x;
  float t = x * (pi - x);
  float y = (16.0f * t) / (49.348022f - 4.0f * t);
  return neg ? -y : y;
}

DMG_FN int dmgPct(float x) {
  float c = dmgClamp(x, 0.0f, 1.0f) * 100.0f + 0.5f;
  int p = (int)c;
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}

DMG_FN DmgVec3 dmgVecZero(void) {
  DmgVec3 v;
  v.x = 0.0f;
  v.y = 0.0f;
  v.z = 0.0f;
  return v;
}

DMG_FN float dmgDot(DmgVec3 a, DmgVec3 b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

DMG_FN float dmgLen(DmgVec3 v) { return dmgSqrt(dmgDot(v, v)); }

DMG_FN DmgVec3 dmgNormalize(DmgVec3 v, DmgVec3 fallback) {
  float l = dmgLen(v);
  if (l < 1e-5f || !dmgFinite(l))
    return fallback;
  float inv = 1.0f / l;
  DmgVec3 r;
  r.x = v.x * inv;
  r.y = v.y * inv;
  r.z = v.z * inv;
  return r;
}

/* ── Spec sanitization & wheel geometry ───────────────────────────────── */

DMG_FN DmgCarSpec dmgDefaultSpec(void) {
  DmgCarSpec s;
  s.mass = 1300.0f;
  s.length = 4.2f;
  s.width = 1.8f;
  s.height = 1.4f;
  s.wheelbase = 2.6f;
  s.track = 1.5f;
  s.cgOffset = dmgVecZero();
  s.yawInertia = 0.0f;
  s.pitchInertia = 0.0f;
  s.rollInertia = 0.0f;
  s.ruggedness = 0.0f;
  s.initialTempC = DMG_TEMP_NOMINAL_C;
  s.engineRear = 0;
  s.drivetrainType = 0;
  s.numForwardGears = 5;
  s._pad = 0;
  return s;
}

DMG_FN void dmgSanitizeSpec(DmgCarSpec *dst, const DmgCarSpec *src) {
  DmgCarSpec d = src ? *src : dmgDefaultSpec();
  d.mass = dmgClamp(dmgClean(d.mass, 1300.0f), 300.0f, 50000.0f);
  d.length = dmgClamp(dmgClean(d.length, 4.2f), 1.8f, 18.0f);
  d.width = dmgClamp(dmgClean(d.width, 1.8f), 1.0f, 4.0f);
  d.height = dmgClamp(dmgClean(d.height, 1.4f), 0.7f, 4.8f);
  d.wheelbase = dmgClamp(dmgClean(d.wheelbase, d.length * 0.62f), 1.2f, 12.0f);
  d.track = dmgClamp(dmgClean(d.track, d.width * 0.84f), 0.8f, 3.2f);
  d.cgOffset.x = dmgClamp(dmgClean(d.cgOffset.x, 0.0f), -0.5f, 0.5f);
  d.cgOffset.y = dmgClamp(dmgClean(d.cgOffset.y, 0.0f), -0.8f, 0.8f);
  d.cgOffset.z = dmgClamp(dmgClean(d.cgOffset.z, 0.0f), -d.length * 0.35f,
                          d.length * 0.35f);
  if (d.yawInertia <= 10.0f || !dmgFinite(d.yawInertia))
    d.yawInertia = (d.mass * (d.width * d.width + d.length * d.length) / 12.0f) *
                   0.88f;
  if (d.pitchInertia <= 10.0f || !dmgFinite(d.pitchInertia))
    d.pitchInertia =
        (d.mass * (d.length * d.length + d.height * d.height) / 12.0f) * 0.88f;
  if (d.rollInertia <= 10.0f || !dmgFinite(d.rollInertia))
    d.rollInertia =
        (d.mass * (d.width * d.width + d.height * d.height) / 12.0f) * 0.88f;
  if (d.ruggedness <= 0.1f || !dmgFinite(d.ruggedness)) {
    /* Heavy trucks/buses naturally carry stiffer frames per kg (up to 1.55x) */
    if (d.mass > 1800.0f) {
      float heavy = dmgSqrt(dmgSqrt(d.mass / 1300.0f));
      d.ruggedness = dmgClamp(heavy, 1.0f, 1.55f);
    } else {
      d.ruggedness = 1.0f;
    }
  } else {
    d.ruggedness = dmgClamp(d.ruggedness, 0.3f, 5.0f);
  }
  if (d.initialTempC < 1.0f || !dmgFinite(d.initialTempC))
    d.initialTempC = DMG_TEMP_NOMINAL_C;
  d.initialTempC = dmgClamp(d.initialTempC, DMG_TEMP_AMBIENT_C, 110.0f);
  d.engineRear = d.engineRear ? 1 : 0;
  if (d.drivetrainType < 0 || d.drivetrainType > 2)
    d.drivetrainType = 0;
  if (d.numForwardGears < 1 || d.numForwardGears > 7)
    d.numForwardGears = 5;
  *dst = d;
}

DMG_FN DmgVec3 dmgWheelPos(const DmgCarSpec *spec, int i) {
  float sx = (i == DMG_WHEEL_FR || i == DMG_WHEEL_BR) ? 0.5f : -0.5f;
  float sz = (i == DMG_WHEEL_FL || i == DMG_WHEEL_FR) ? 0.5f : -0.5f;
  DmgVec3 p;
  p.x = sx * spec->track - spec->cgOffset.x;
  p.y = -spec->height * 0.32f - spec->cgOffset.y;
  p.z = sz * spec->wheelbase - spec->cgOffset.z;
  return p;
}

/* ── Derived effects computation ──────────────────────────────────────── */

DMG_FN void dmgRecomputeEffects(DmgState *st) {
  DmgEffects *e = &st->effects;
  const DmgCarSpec *s = &st->spec;
  float cornerWeight = s->mass * 9.81f * 0.25f;

  /* 1. Thermal power fade & overheat stall hysteresis */
  float temp = dmgClamp(dmgClean(st->coolantTempC, DMG_TEMP_NOMINAL_C),
                        DMG_TEMP_AMBIENT_C, 160.0f);
  float thermalFade = 1.0f;
  if (temp > DMG_TEMP_FADE_START_C) {
    float t = dmgSmooth(DMG_TEMP_FADE_START_C, DMG_TEMP_OVERHEAT_C, temp);
    thermalFade = 1.0f - 0.55f * t;
  }

  /* 2. Engine power derate: intact up to ~12%, progressive loss, dead >= 92% */
  float engLoss = dmgSmooth(0.10f, 0.92f, st->engine);
  float engMul = 1.0f - 0.88f * engLoss;
  /* Coolant damage / dry block adds subtle rough-running torque sag */
  if (st->engine > 0.35f) {
    float rough = dmgSmooth(0.35f, 0.90f, st->engine);
    e->engineRoughness = dmgClamp(rough, 0.0f, 1.0f);
    float misfire = 0.5f + 0.5f * dmgSin(st->misfirePhase);
    engMul *= (1.0f - 0.20f * rough * misfire);
  } else {
    e->engineRoughness = 0.0f;
  }
  if (st->engineDead || st->writtenOff || st->overheated) {
    engMul = 0.0f;
  }
  e->enginePower = dmgClamp(engMul * thermalFade, 0.0f, 1.0f);
  e->stalled = (st->engineDead || st->writtenOff || st->overheated) ? 1 : 0;
  e->overheated = st->overheated;
  e->writtenOff = st->writtenOff;

  /* 3. Transmission slip / shift lag / stuck gear */
  float trLoss = dmgSmooth(0.15f, 0.95f, st->transmission);
  e->transEfficiency = dmgClamp(1.0f - 0.65f * trLoss, 0.35f, 1.0f);
  e->shiftDelayMul = 1.0f + 2.5f * trLoss;
  e->stuckGear = st->stuckGear;

  /* 4. Steering rack bend + front wheel alignment/setback + flat-tyre pull.
   * All positive offsets pull RIGHT (+x), negative pull LEFT (-x). */
  float flatFL = 1.0f - st->wheel[DMG_WHEEL_FL].tyrePressure;
  float flatFR = 1.0f - st->wheel[DMG_WHEEL_FR].tyrePressure;
  float alignPull = (st->wheel[DMG_WHEEL_FR].alignment -
                     st->wheel[DMG_WHEEL_FL].alignment) * 0.075f;
  float rearSetbackPull = (st->wheel[DMG_WHEEL_BR].alignment -
                           st->wheel[DMG_WHEEL_BL].alignment) * 0.025f;
  /* Left toe-in (+toeOffset[FL]) pushes nose RIGHT; right toe-in pushes LEFT */
  float toePull = (st->wheel[DMG_WHEEL_FL].toeOffset -
                   st->wheel[DMG_WHEEL_FR].toeOffset) * 0.25f;
  float flatPull = (flatFR - flatFL) * 0.065f +
                   ((1.0f - st->wheel[DMG_WHEEL_BR].tyrePressure) -
                    (1.0f - st->wheel[DMG_WHEEL_BL].tyrePressure)) * 0.020f;
  e->steeringOffset = dmgClamp(st->steeringBias + alignPull + rearSetbackPull +
                               toePull + flatPull,
                               -0.30f, 0.30f);
  float steerLoss = dmgSmooth(0.12f, 1.0f, st->steering);
  e->steeringLockMul = dmgClamp(1.0f - 0.48f * steerLoss, 0.45f, 1.0f);
  e->steeringPlay = dmgClamp(0.18f * steerLoss, 0.0f, 0.20f);

  /* 5. Per-wheel suspension, grip, drag, wobble, detachment */
  float brakeEffL = 0.0f, brakeEffR = 0.0f, brakeTotal = 0.0f;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    const DmgWheelState *w = &st->wheel[i];
    int isRight = (i == DMG_WHEEL_FR || i == DMG_WHEEL_BR);
    int isFront = (i == DMG_WHEEL_FL || i == DMG_WHEEL_FR);
    float axleW = isFront ? 0.65f : 0.35f;

    float suspLoss = dmgSmooth(0.08f, 1.0f, w->suspension);
    e->springMul[i] = dmgClamp(1.0f - 0.62f * suspLoss, 0.30f, 1.0f);
    e->damperMul[i] = dmgClamp(1.0f - 0.80f * suspLoss, 0.15f, 1.0f);

    float pDef = dmgClamp(1.0f - w->tyrePressure, 0.0f, 1.0f);
    float tyreLoss = dmgSmooth(0.10f, 1.0f, w->tyre);
    float alignLoss = dmgSmooth(0.12f, 1.0f, w->alignment);
    float grip = 1.0f - 0.38f * pDef - 0.18f * tyreLoss - 0.14f * alignLoss;
    if (w->detached)
      grip = 0.25f; /* bare hub/chassis scraping ground */
    e->tyreGrip[i] = dmgClamp(grip, 0.25f, 1.0f);

    /* Rolling drag ratio relative to static corner weight (dimensionless) */
    float flatDrag = 0.14f * pDef * pDef;          /* deflated tyre resistance */
    float alignDrag = 0.04f * alignLoss;           /* scrubbing toe/camber */
    float lockLoss = dmgSmooth(0.15f, 1.0f, w->wheelLock);
    float hubDrag = 0.55f * lockLoss * lockLoss;   /* rubbing/seized bearing */
    if (w->detached)
      hubDrag = dmgMax(hubDrag, 0.45f);
    float dragRatio = dmgClamp(flatDrag + alignDrag + hubDrag, 0.0f, 0.85f);
    e->wheelDragRatio[i] = dragRatio;
    e->wheelDragN[i] = dragRatio * cornerWeight;

    e->toeOffset[i] = dmgClamp(w->toeOffset, -0.22f, 0.22f);
    e->camberOffset[i] = dmgClamp(w->camberOffset, -0.20f, 0.20f);
    float wob = dmgClamp(0.45f * w->alignment + 0.55f * pDef +
                         0.25f * w->wheelLock, 0.0f, 1.0f);
    e->wheelWobble[i] = wob;
    e->wheelDetached[i] = w->detached ? 1 : 0;

    float bEff = dmgClamp(1.0f - 0.85f * dmgSmooth(0.10f, 1.0f, w->brake),
                          0.12f, 1.0f);
    if (w->detached)
      bEff = 0.0f;
    if (isRight)
      brakeEffR += bEff * axleW;
    else
      brakeEffL += bEff * axleW;
    brakeTotal += bEff * axleW;
  }

  /* Overall brake force & L/R pull bias (+ = pulls RIGHT when left weaker) */
  e->brakeForceMul = dmgClamp(brakeTotal * 0.5f, 0.08f, 1.0f);
  float sumLR = brakeEffR + brakeEffL;
  e->brakeBiasShift = (sumLR > 0.05f)
                          ? dmgClamp((brakeEffR - brakeEffL) / sumLR, -1.0f, 1.0f)
                          : 0.0f;

  /* 6. Bodywork aero drag & downforce loss */
  float aeroCrush = 0.35f * st->bodyZone[DMG_ZONE_FRONT] +
                    0.20f * st->bodyZone[DMG_ZONE_REAR] +
                    0.18f * (st->bodyZone[DMG_ZONE_LEFT] +
                             st->bodyZone[DMG_ZONE_RIGHT]) * 0.5f +
                    0.15f * st->bodyZone[DMG_ZONE_ROOF] +
                    0.12f * st->bodyZone[DMG_ZONE_UNDERBODY];
  e->extraAeroDrag = dmgClamp(0.45f * dmgMax(aeroCrush, st->body * 0.6f),
                              0.0f, 0.45f);
  e->downforceMul = dmgClamp(1.0f - 0.45f * st->bodyZone[DMG_ZONE_FRONT] -
                             0.20f * st->bodyZone[DMG_ZONE_REAR], 0.45f, 1.0f);

  /* 7. Smoke/steam intensity (engine damage, radiator overheat/leak) */
  float steam = dmgSmooth(98.0f, DMG_TEMP_OVERHEAT_C, temp) *
                (0.25f + 0.75f * st->radiator);
  float engSmoke = dmgSmooth(0.30f, 0.90f, st->engine);
  e->smokeIntensity = dmgClamp(dmgMax(steam, engSmoke), 0.0f, 1.0f);

  e->coolantTempC = temp;
  e->coolantLevel = dmgClamp(st->coolantLevel, 0.0f, 1.0f);
  e->integrity = dmgClamp(1.0f - st->structure, 0.0f, 1.0f);

  float wheelAvg = 0.0f;
  float brakeAvg = 0.0f;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    float wc = dmgMax(st->wheel[i].suspension,
                      dmgMax(st->wheel[i].alignment,
                             dmgMax(1.0f - st->wheel[i].tyrePressure,
                                    st->wheel[i].wheelLock)));
    wheelAvg += wc;
    brakeAvg += st->wheel[i].brake;
  }
  wheelAvg *= 0.25f;
  brakeAvg *= 0.25f;
  e->overallDamage = dmgClamp(
      0.24f * st->structure + 0.20f * st->engine + 0.10f * st->radiator +
      0.10f * st->transmission + 0.10f * st->steering + 0.12f * wheelAvg +
      0.06f * brakeAvg + 0.08f * st->body,
      0.0f, 1.0f);
}

/* ── Lifecycle: init, reset, repair ───────────────────────────────────── */

DMG_FN float dmgDriverSteer(const DmgEffects *e, float input, float speed, float brake) {
  float pull = e->steeringOffset * 1.8f + .09f * e->brakeBiasShift * dmgClamp(brake,0,1);
  return dmgClamp(input * dmgClamp(e->steeringLockMul,.78f,1.f) +
      dmgClamp(pull,-.14f,.14f) * dmgClamp(speed / 6.f,0,1), -1.f,1.f);
}

DMG_FN void dmgZeroEvent(DmgImpactEvent *ev) {
  ev->accepted = 0;
  ev->hitZone = DMG_ZONE_FRONT;
  ev->hitWheel = -1;
  ev->deltaV = 0.0f;
  ev->closingNormal = 0.0f;
  ev->closingTangent = 0.0f;
  ev->impulseNs = 0.0f;
  ev->crushEnergyJ = 0.0f;
  ev->scrapeEnergyJ = 0.0f;
  ev->specificEnergy = 0.0f;
  ev->severity = 0.0f;
  ev->impulseDir = dmgVecZero();
  ev->hapticLeft = 0.0f;
  ev->hapticRight = 0.0f;
  ev->hapticBrake = 0.0f;
  ev->hapticThump = 0.0f;
  ev->hapticScrape = 0.0f;
  ev->durationMs = 0.0f;
  ev->puncturedMask = 0u;
  ev->bentSteering = 0;
  ev->radiatorBurst = 0;
  ev->triggeredWriteOff = 0;
}

DMG_FN void dmgReset(DmgState *st) {
  if (!st)
    return;
  st->engine = 0.0f;
  st->radiator = 0.0f;
  st->transmission = 0.0f;
  st->steering = 0.0f;
  st->steeringBias = 0.0f;
  st->body = 0.0f;
  st->structure = 0.0f;
  for (int z = 0; z < DMG_NUM_ZONES; z++)
    st->bodyZone[z] = 0.0f;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    st->wheel[i].suspension = 0.0f;
    st->wheel[i].alignment = 0.0f;
    st->wheel[i].tyre = 0.0f;
    st->wheel[i].tyrePressure = 1.0f;
    st->wheel[i].punctureRate = 0.0f;
    st->wheel[i].wheelLock = 0.0f;
    st->wheel[i].brake = 0.0f;
    st->wheel[i].toeOffset = 0.0f;
    st->wheel[i].camberOffset = 0.0f;
    st->wheel[i].detached = 0;
  }
  st->coolantLevel = 1.0f;
  st->coolantTempC = st->spec.initialTempC;
  st->misfirePhase = 0.0f;
  st->simTime = 0.0f;
  st->stuckGear = -1;
  st->engineDead = 0;
  st->overheated = 0;
  st->writtenOff = 0;
  st->impactCount = 0u;
  dmgZeroEvent(&st->lastEvent);
  dmgRecomputeEffects(st);
}

DMG_FN void dmgInit(DmgState *st, const DmgCarSpec *spec) {
  if (!st)
    return;
  dmgSanitizeSpec(&st->spec, spec);
  dmgReset(st);
}

/* Repair all subsystems by `fraction` in [0, 1] (1.0 = factory fresh). */
DMG_FN void dmgRepair(DmgState *st, float fraction) {
  if (!st)
    return;
  float f = dmgClamp(fraction, 0.0f, 1.0f);
  if (f <= 0.0f)
    return;
  if (f >= 0.9999f) {
    dmgReset(st);
    return;
  }
  float keep = 1.0f - f;
  st->engine *= keep;
  st->radiator *= keep;
  st->transmission *= keep;
  st->steering *= keep;
  st->steeringBias *= keep;
  st->body *= keep;
  st->structure *= keep;
  for (int z = 0; z < DMG_NUM_ZONES; z++)
    st->bodyZone[z] *= keep;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    DmgWheelState *w = &st->wheel[i];
    w->suspension *= keep;
    w->alignment *= keep;
    w->tyre *= keep;
    w->tyrePressure = dmgLerp(w->tyrePressure, 1.0f, f);
    w->punctureRate *= keep;
    if (w->punctureRate < 0.002f)
      w->punctureRate = 0.0f;
    w->wheelLock *= keep;
    w->brake *= keep;
    w->toeOffset *= keep;
    w->camberOffset *= keep;
    if (f >= 0.4f)
      w->detached = 0;
  }
  st->coolantLevel = dmgLerp(st->coolantLevel, 1.0f, f);
  st->coolantTempC = dmgLerp(st->coolantTempC, st->spec.initialTempC, f);
  if (st->engine < 0.90f)
    st->engineDead = 0;
  if (st->coolantTempC < DMG_TEMP_OVERHEAT_C - 5.0f)
    st->overheated = 0;
  if (st->structure < 0.95f)
    st->writtenOff = 0;
  if (st->transmission < 0.70f)
    st->stuckGear = -1;
  dmgRecomputeEffects(st);
}

/* ── Contact geometry helpers ─────────────────────────────────────────── */

DMG_FN DmgVec3 dmgInferOutwardNormal(const DmgCarSpec *spec, DmgVec3 contact,
                                     DmgVec3 closingVel) {
  float hx = dmgMax(spec->width * 0.5f, 0.4f);
  float hy = dmgMax(spec->height * 0.5f, 0.4f);
  float hz = dmgMax(spec->length * 0.5f, 0.8f);
  /* Shift into geometric box center */
  float bx = contact.x + spec->cgOffset.x;
  float by = contact.y + spec->cgOffset.y;
  float bz = contact.z + spec->cgOffset.z;
  float nx = dmgAbs(bx) / hx;
  float ny = dmgAbs(by) / hy;
  float nz = dmgAbs(bz) / hz;

  DmgVec3 out = dmgVecZero();
  if (nx < 0.05f && ny < 0.05f && nz < 0.05f) {
    /* Contact right at CG: fall back to closing velocity direction */
    DmgVec3 fb;
    fb.x = 0.0f;
    fb.y = 0.0f;
    fb.z = 1.0f;
    return dmgNormalize(closingVel, fb);
  }
  if (nz >= nx && nz >= ny)
    out.z = bz >= 0.0f ? 1.0f : -1.0f;
  else if (nx >= ny)
    out.x = bx >= 0.0f ? 1.0f : -1.0f;
  else
    out.y = by >= 0.0f ? 1.0f : -1.0f;
  return out;
}

DMG_FN int dmgClassifyZone(const DmgCarSpec *spec, DmgVec3 contact,
                           DmgVec3 nOut) {
  float hx = dmgMax(spec->width * 0.5f, 0.4f);
  float hy = dmgMax(spec->height * 0.5f, 0.4f);
  float hz = dmgMax(spec->length * 0.5f, 0.8f);
  float nx = dmgAbs(nOut.x);
  float ny = dmgAbs(nOut.y);
  float nz = dmgAbs(nOut.z);
  if (ny >= 0.72f) {
    /* Ground/kerb hit vs roof rollover */
    return nOut.y > 0.0f ? DMG_ZONE_ROOF : DMG_ZONE_UNDERBODY;
  }
  if (nz >= nx && nz >= ny)
    return nOut.z >= 0.0f ? DMG_ZONE_FRONT : DMG_ZONE_REAR;
  if (nx > nz && nx >= ny)
    return nOut.x >= 0.0f ? DMG_ZONE_RIGHT : DMG_ZONE_LEFT;

  float bx = (contact.x + spec->cgOffset.x) / hx;
  float by = (contact.y + spec->cgOffset.y) / hy;
  float bz = (contact.z + spec->cgOffset.z) / hz;
  if (dmgAbs(by) > dmgAbs(bx) && dmgAbs(by) > dmgAbs(bz))
    return by > 0.0f ? DMG_ZONE_ROOF : DMG_ZONE_UNDERBODY;
  if (dmgAbs(bz) >= dmgAbs(bx))
    return bz >= 0.0f ? DMG_ZONE_FRONT : DMG_ZONE_REAR;
  return bx >= 0.0f ? DMG_ZONE_RIGHT : DMG_ZONE_LEFT;
}

/* Returns proximity weight [0..1] for each wheel corner given local contact. */
DMG_FN void dmgWheelProximity(const DmgCarSpec *spec, DmgVec3 contact,
                              float outW[DMG_NUM_WHEELS], int *closestIdx,
                              float *closestDist) {
  float bestD = 1e9f;
  int bestI = 0;
  /* Characteristic influence radius around each hub (~0.95m on a sedan) */
  float rad = dmgClamp(spec->wheelbase * 0.36f, 0.65f, 1.8f);
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    DmgVec3 wp = dmgWheelPos(spec, i);
    DmgVec3 d;
    d.x = contact.x - wp.x;
    d.y = (contact.y - wp.y) * 1.15f; /* lower impacts hit wheel harder */
    d.z = contact.z - wp.z;
    float dist = dmgLen(d);
    if (dist < bestD) {
      bestD = dist;
      bestI = i;
    }
    float t = dmgClamp(1.0f - dist / (rad * 1.45f), 0.0f, 1.0f);
    outW[i] = t * t;
  }
  *closestIdx = bestI;
  *closestDist = bestD;
}

/* ── Monotonic damage accumulation helper ─────────────────────────────── */

DMG_FN void dmgAdd(float *slot, float delta) {
  if (!dmgFinite(delta) || delta <= 0.0f)
    return;
  *slot = dmgClamp(*slot + delta, 0.0f, 1.0f);
}

/* ── Core collision solver ────────────────────────────────────────────── */

DMG_FN void dmgApplyImpact(DmgState *st, const DmgImpact *imp,
                           DmgImpactEvent *outEvent) {
  DmgImpactEvent ev;
  dmgZeroEvent(&ev);
  if (!st || !imp) {
    if (outEvent)
      *outEvent = ev;
    return;
  }
  const DmgCarSpec *s = &st->spec;

  /* Sanitize inputs */
  DmgVec3 v;
  v.x = dmgClamp(dmgClean(imp->closingVel.x, 0.0f), -150.0f, 150.0f);
  v.y = dmgClamp(dmgClean(imp->closingVel.y, 0.0f), -150.0f, 150.0f);
  v.z = dmgClamp(dmgClean(imp->closingVel.z, 0.0f), -150.0f, 150.0f);

  DmgVec3 r;
  r.x = dmgClamp(dmgClean(imp->contactOffset.x, 0.0f),
                 -s->width * 0.75f, s->width * 0.75f);
  r.y = dmgClamp(dmgClean(imp->contactOffset.y, 0.0f),
                 -s->height * 0.85f, s->height * 0.85f);
  r.z = dmgClamp(dmgClean(imp->contactOffset.z, 0.0f),
                 -s->length * 0.75f, s->length * 0.75f);

  DmgVec3 nRaw;
  nRaw.x = dmgClean(imp->normalOutward.x, 0.0f);
  nRaw.y = dmgClean(imp->normalOutward.y, 0.0f);
  nRaw.z = dmgClean(imp->normalOutward.z, 0.0f);
  float nLen = dmgLen(nRaw);
  DmgVec3 nOut = (nLen > 0.1f)
                     ? dmgNormalize(nRaw, dmgInferOutwardNormal(s, r, v))
                     : dmgInferOutwardNormal(s, r, v);

  /* Normal vs tangential closing velocity */
  float vN = dmgDot(v, nOut);
  if (vN < 0.0f)
    vN = 0.0f; /* separating contact */
  DmgVec3 vT;
  vT.x = v.x - vN * nOut.x;
  vT.y = v.y - vN * nOut.y;
  vT.z = v.z - vN * nOut.z;
  float vTmag = dmgLen(vT);

  /* Noise floor: ignore sub-0.35 m/s contacts unless brisk scrape */
  if (vN < 0.35f && vTmag < 1.5f) {
    st->lastEvent = ev;
    if (outEvent)
      *outEvent = ev;
    return;
  }

  /* Rigid-body effective mass along nOut (includes off-center rotation) */
  float tx = r.y * nOut.z - r.z * nOut.y; /* pitch lever */
  float ty = r.z * nOut.x - r.x * nOut.z; /* yaw lever */
  float tz = r.x * nOut.y - r.y * nOut.x; /* roll lever */
  float invM1 = (1.0f / s->mass) + (tx * tx) / s->pitchInertia +
                (ty * ty) / s->yawInertia + (tz * tz) / s->rollInertia;
  float otherM = dmgClean(imp->otherMass, 0.0f);
  float invM2 = (otherM > 1.0f) ? (1.0f / dmgClamp(otherM, 1.0f, 1e7f)) : 0.0f;
  float mEff = 1.0f / dmgMax(invM1 + invM2, 1e-7f);

  /* Velocity-dependent restitution: elastic bumper taps, plastic crashes */
  float eRest = dmgLerp(0.35f, 0.08f, dmgSmooth(2.0f, 12.0f, vN));
  float hardness = (imp->hardness > 0.05f && dmgFinite(imp->hardness))
                       ? dmgClamp(imp->hardness, 0.2f, 3.0f)
                       : 1.0f;
  float mu = (imp->friction > 0.01f && dmgFinite(imp->friction))
                 ? dmgClamp(imp->friction, 0.02f, 1.5f)
                 : 0.35f;

  float jN = (1.0f + eRest) * mEff * vN;
  float deltaV = jN / s->mass;
  float eCrush = 0.5f * mEff * (1.0f - eRest * eRest) * vN * vN * hardness;
  float jTmax = mu * jN;
  float jT = dmgMin(jTmax, mEff * vTmag);
  float eScrape = 0.5f * jT * vTmag;

  /* Specific deformation energy (J/kg, scaled by frame ruggedness) */
  float normDenom = dmgMax(s->mass * s->ruggedness, 100.0f);
  float eSpec = eCrush / normDenom;
  float sSpec = eScrape / normDenom;

  /* Classify contact zone & corner proximity */
  int zone = dmgClassifyZone(s, r, nOut);
  float wProx[DMG_NUM_WHEELS];
  int closestWheel = 0;
  float closestDist = 0.0f;
  dmgWheelProximity(s, r, wProx, &closestWheel, &closestDist);

  /* Track discrete state transitions */
  float prevRad = st->radiator;
  float prevBias = st->steeringBias;
  int prevWrittenOff = st->writtenOff;

  /* ── 1. Bodywork & zone crush ─────────────────────────────────────── */
  /* Body starts denting around eSpec ~0.5 J/kg (~1.1 m/s wall bump) or scrape */
  float bodyDelta = 0.0f;
  if (eSpec > 0.35f)
    bodyDelta += (eSpec - 0.35f) / 145.0f;
  if (sSpec > 0.6f)
    bodyDelta += dmgMin((sSpec - 0.6f) / 160.0f, 0.14f);
  dmgAdd(&st->bodyZone[zone], bodyDelta * 1.15f);
  dmgAdd(&st->body, bodyDelta * 0.72f);

  /* ── 2. Structural integrity / write-off ──────────────────────────── */
  /* Threshold: ~6 J/kg (~3.5 m/s wall hit). Full write-off ~220 J/kg
   * (~21 m/s / 76 km/h single rigid wall hit, or ~2-3 50 km/h hits). */
  if (eSpec > 6.0f) {
    float structFactor = (zone == DMG_ZONE_FRONT || zone == DMG_ZONE_REAR)
                             ? 1.0f
                             : (zone == DMG_ZONE_ROOF ? 1.15f : 0.88f);
    dmgAdd(&st->structure, ((eSpec - 6.0f) / 215.0f) * structFactor);
  }
  if (st->structure >= 0.995f)
    st->writtenOff = 1;

  /* ── 3. Engine & radiator (zone-aware, respects front vs rear engine) */
  float engZoneW = 0.0f;
  float radZoneW = 0.0f;
  float halfL = s->length * 0.5f;
  if (!s->engineRear) {
    if (zone == DMG_ZONE_FRONT) {
      engZoneW = 1.0f;
      radZoneW = 1.0f;
    } else if (zone == DMG_ZONE_LEFT || zone == DMG_ZONE_RIGHT) {
      float fwdFrac = dmgClamp((r.z + halfL * 0.25f) / (halfL * 1.05f),
                               0.0f, 1.0f);
      engZoneW = 0.12f + 0.52f * fwdFrac;
      radZoneW = 0.08f + 0.55f * fwdFrac;
    } else if (zone == DMG_ZONE_UNDERBODY) {
      float fwdFrac = dmgClamp((r.z + halfL * 0.2f) / halfL, 0.0f, 1.0f);
      engZoneW = 0.35f * fwdFrac;
      radZoneW = 0.25f * fwdFrac;
    } else {
      /* Rear/roof: minor inertia shock only */
      engZoneW = 0.06f;
      radZoneW = 0.03f;
    }
  } else {
    if (zone == DMG_ZONE_REAR) {
      engZoneW = 1.0f;
      radZoneW = 0.45f; /* front-mounted radiator common on rear-engine cars */
    } else if (zone == DMG_ZONE_FRONT) {
      engZoneW = 0.10f;
      radZoneW = 0.95f;
    } else if (zone == DMG_ZONE_LEFT || zone == DMG_ZONE_RIGHT) {
      float rearFrac = dmgClamp((-r.z + halfL * 0.25f) / (halfL * 1.05f),
                                0.0f, 1.0f);
      engZoneW = 0.12f + 0.50f * rearFrac;
      radZoneW = 0.20f;
    } else {
      engZoneW = 0.12f;
      radZoneW = 0.10f;
    }
  }
  /* Radiator is fragile (behind bumper): leaks past ~16 J/kg (~5.8 m/s front) */
  if (eSpec * radZoneW > 14.0f) {
    dmgAdd(&st->radiator, (eSpec * radZoneW - 14.0f) / 100.0f);
  }
  /* Engine block/mounts resist minor bumps: starts ~24 J/kg (~7 m/s front) */
  if (eSpec * engZoneW > 22.0f) {
    dmgAdd(&st->engine, (eSpec * engZoneW - 22.0f) / 120.0f);
  }
  if (st->engine >= 0.92f)
    st->engineDead = 1;

  /* ── 4. Transmission / drivetrain ─────────────────────────────────── */
  float trZoneW = 0.25f;
  if (zone == DMG_ZONE_UNDERBODY)
    trZoneW = 0.70f;
  else if (zone == DMG_ZONE_FRONT)
    trZoneW = s->drivetrainType == 1 ? 0.65f : 0.40f; /* FWD transaxle forward */
  else if (zone == DMG_ZONE_REAR)
    trZoneW = s->engineRear ? 0.70f : (s->drivetrainType == 0 ? 0.45f : 0.18f);
  else if (zone == DMG_ZONE_LEFT || zone == DMG_ZONE_RIGHT) {
    /* Central tunnel / gearbox sits near z ~ -0.3..+0.9 */
    float mid = 1.0f - dmgClamp(dmgAbs(r.z) / dmgMax(halfL, 0.8f), 0.0f, 1.0f);
    trZoneW = 0.20f + 0.42f * mid;
  }
  if (eSpec * trZoneW > 18.0f) {
    dmgAdd(&st->transmission, (eSpec * trZoneW - 18.0f) / 135.0f);
  }
  /* Severe gearbox damage can jam the transmission into a low/mid gear */
  if (st->transmission >= 0.78f && st->stuckGear < 0) {
    int lockG = 2 + (int)((st->impactCount + (unsigned)(zone)) %
                          (unsigned)(s->numForwardGears > 2 ? 2 : 1));
    if (lockG > s->numForwardGears + 1)
      lockG = 2; /* mmTransmission: 2 = 1st, 3 = 2nd */
    st->stuckGear = lockG;
  }

  /* ── 5. Steering rack & tie rods ──────────────────────────────────── */
  float frontProx = dmgMax(wProx[DMG_WHEEL_FL], wProx[DMG_WHEEL_FR]);
  float rackW = 0.0f;
  if (zone == DMG_ZONE_FRONT)
    rackW = 0.90f;
  else if (zone == DMG_ZONE_UNDERBODY)
    rackW = 0.45f * dmgClamp((r.z + halfL * 0.2f) / halfL, 0.0f, 1.0f);
  else
    rackW = 0.78f * frontProx;

  if (eSpec * rackW > 10.0f) {
    float rackAdd = (eSpec * rackW - 10.0f) / 135.0f;
    dmgAdd(&st->steering, rackAdd);
    /* Rack pull sign: offset contact bends tie-rod/subframe toward hit side.
     * Dead-center (|r.x| <= 0.02 and zero lateral impulse) stays symmetric! */
    float latSign = 0.0f;
    float latNorm = dmgClamp(r.x / dmgMax(s->track * 0.5f, 0.4f), -1.0f, 1.0f);
    if (dmgAbs(r.x) > 0.02f)
      latSign = latNorm;
    else if (dmgAbs(nOut.x) > 0.05f)
      latSign = dmgClamp(nOut.x, -1.0f, 1.0f);
    float biasAdd = latSign * rackAdd * 0.14f;
    st->steeringBias = dmgClamp(st->steeringBias + biasAdd, -0.20f, 0.20f);
  }

  /* ── 6. Per-wheel suspension, alignment, tyre, hub lock, brakes ───── */
  /* Side/kerb/corner impacts transfer far more load into the corner assembly
   * than flat roof hits; frontal/rear hits also transmit load through chassis
   * rails to the adjacent axle corners. */
  float lowFactor = 1.0f;
  if (zone == DMG_ZONE_ROOF)
    lowFactor = 0.08f;
  else if (r.y > 0.25f)
    lowFactor = 0.45f;
  else if (zone == DMG_ZONE_UNDERBODY)
    lowFactor = 1.25f;

  float halfW = dmgMax(s->width * 0.5f, 0.4f);
  float cornerRad = dmgClamp(s->wheelbase * 0.34f, 0.65f, 1.7f);
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    int isFront = (i == DMG_WHEEL_FL || i == DMG_WHEEL_FR);
    int isRight = (i == DMG_WHEEL_FR || i == DMG_WHEEL_BR);
    float sideFrac = dmgClamp(r.x / halfW, -1.0f, 1.0f);
    float sideW = isRight ? dmgClamp(0.55f + 0.55f * sideFrac, 0.15f, 1.0f)
                          : dmgClamp(0.55f - 0.55f * sideFrac, 0.15f, 1.0f);
    float railW = 0.0f;
    if (zone == DMG_ZONE_FRONT && isFront)
      railW = 0.42f * sideW;
    else if (zone == DMG_ZONE_REAR && !isFront)
      railW = 0.38f * sideW;
    else if ((zone == DMG_ZONE_LEFT && !isRight) ||
             (zone == DMG_ZONE_RIGHT && isRight))
      railW = 0.24f * (0.4f + 0.6f * wProx[i]);

    float w = dmgMax(wProx[i], railW) * lowFactor;
    if (w < 0.05f)
      continue;
    float wEnergy = eSpec * w;
    DmgWheelState *ws = &st->wheel[i];

    /* Suspension (springs/dampers) takes heavy kerb & corner hits (> 3.5 J/kg) */
    if (wEnergy > 3.5f) {
      dmgAdd(&ws->suspension, (wEnergy - 3.5f) / 30.0f);
    }
    /* Alignment (control arm / tie rod bend) starts ~3.8 J/kg */
    if (wEnergy > 3.8f) {
      float alAdd = (wEnergy - 3.8f) / 32.0f;
      dmgAdd(&ws->alignment, alAdd);
      /* Lateral impact bends steering knuckle/control arm; hitting ahead of
       * axle tends to push wheel into slight toe-out toward impacted corner. */
      DmgVec3 wp = dmgWheelPos(s, i);
      float toeDir = (r.z > wp.z) ? -1.0f : 1.0f;
      ws->toeOffset = dmgClamp(ws->toeOffset + toeDir * alAdd * 0.14f,
                               -0.22f, 0.22f);
      float cambDir = (r.y < -0.2f) ? 1.0f : -1.0f;
      ws->camberOffset =
          dmgClamp(ws->camberOffset + cambDir * alAdd * 0.13f, -0.20f, 0.20f);
    }
    /* Tyre sidewall damage & puncture (also susceptible to sharp kerb scrapes) */
    float tyreEnergy = wEnergy + 0.18f * sSpec * w;
    if (tyreEnergy > 3.0f) {
      float prevTyre = ws->tyre;
      dmgAdd(&ws->tyre, (tyreEnergy - 3.0f) / 22.0f);
      /* Sharp impact directly drops pressure; moderate bruise opens slow leak */
      if (ws->tyre > 0.20f) {
        float leak = (ws->tyre - 0.20f) * 0.16f; /* up to ~0.13 /s blowout */
        if (leak > ws->punctureRate)
          ws->punctureRate = leak;
        if (prevTyre <= 0.20f)
          ev.puncturedMask |= (1u << i);
      }
      if (ws->tyre > 0.35f) {
        float drop = (ws->tyre - 0.35f) * 0.65f;
        ws->tyrePressure = dmgMin(ws->tyrePressure, dmgMax(0.0f, 1.0f - drop));
      }
      if (ws->tyre >= 0.85f)
        ws->tyrePressure = 0.0f;
    }
    /* Hub/bearing seizure or crushed fender rubbing the wheel */
    if (wEnergy > 8.0f) {
      dmgAdd(&ws->wheelLock, (wEnergy - 8.0f) / 48.0f);
    }
    /* Brake caliper / rotor / flexible brake line damage */
    if (wEnergy > 5.5f) {
      dmgAdd(&ws->brake, (wEnergy - 5.5f) / 42.0f);
    }
    /* Wheel detachment at extreme direct corner impact or total write-off */
    if ((wEnergy > 65.0f && wProx[i] > 0.50f) ||
        (st->writtenOff && i == closestWheel && closestDist < cornerRad &&
         eSpec > 40.0f)) {
      ws->detached = 1;
      ws->tyrePressure = 0.0f;
      ws->wheelLock = dmgMax(ws->wheelLock, 0.85f);
    }
  }

  /* ── 7. Populate impact event & directional haptic channels ───────── */
  st->impactCount++;
  ev.accepted = 1;
  ev.hitZone = zone;
  ev.hitWheel = (closestDist < cornerRad * 1.25f) ? closestWheel : -1;
  ev.deltaV = deltaV;
  ev.closingNormal = vN;
  ev.closingTangent = vTmag;
  ev.impulseNs = jN;
  ev.crushEnergyJ = eCrush;
  ev.scrapeEnergyJ = eScrape;
  ev.specificEnergy = eSpec;
  ev.impulseDir.x = -nOut.x;
  ev.impulseDir.y = -nOut.y;
  ev.impulseDir.z = -nOut.z;

  float sev = dmgClamp(deltaV / 16.0f + dmgSqrt(dmgMax(eSpec, 0.0f)) * 0.045f +
                       dmgClamp(sSpec / 25.0f, 0.0f, 0.35f),
                       0.0f, 1.0f);
  ev.severity = sev;

  /* Left/right emphasis based on contact lateral position + impulse dir */
  float latBias = dmgClamp(r.x / dmgMax(s->width * 0.45f, 0.4f), -1.0f, 1.0f);
  if (dmgAbs(latBias) < 0.05f)
    latBias = dmgClamp(nOut.x, -1.0f, 1.0f);
  float leftW = dmgClamp(0.5f - 0.5f * latBias, 0.15f, 1.0f);
  float rightW = dmgClamp(0.5f + 0.5f * latBias, 0.15f, 1.0f);
  ev.hapticThump = dmgClamp(dmgSmooth(0.8f, 15.0f, deltaV), 0.0f, 1.0f);
  ev.hapticScrape = dmgClamp(dmgSmooth(1.5f, 14.0f, vTmag) *
                             (0.25f + 0.75f * sev), 0.0f, 1.0f);
  ev.hapticLeft = dmgClamp(ev.hapticThump * leftW + 0.35f * ev.hapticScrape * leftW,
                           0.0f, 1.0f);
  ev.hapticRight = dmgClamp(ev.hapticThump * rightW + 0.35f * ev.hapticScrape * rightW,
                            0.0f, 1.0f);
  float frontHit = (zone == DMG_ZONE_FRONT || ev.hitWheel == DMG_WHEEL_FL ||
                    ev.hitWheel == DMG_WHEEL_FR)
                       ? 1.0f
                       : 0.25f;
  ev.hapticBrake = dmgClamp(ev.hapticThump * frontHit, 0.0f, 1.0f);
  ev.durationMs = 45.0f + 215.0f * sev;

  ev.bentSteering = (dmgAbs(st->steeringBias - prevBias) > 0.005f) ? 1 : 0;
  ev.radiatorBurst = (prevRad <= 0.20f && st->radiator > 0.20f) ? 1 : 0;
  ev.triggeredWriteOff = (!prevWrittenOff && st->writtenOff) ? 1 : 0;

  st->lastEvent = ev;
  dmgRecomputeEffects(st);
  if (outEvent)
    *outEvent = ev;
}

/* ── Convenience adapter for stock mmCarSim collision sampling ────────── */

/* Builds a DmgImpact from stock mmCarSim delta-CurrentDamage (impulse |J|,
 * N*s) and car-local velocity before/after impact. Returns 1 if valid. */
DMG_FN int dmgImpactFromDelta(const DmgCarSpec *spec, float addedImpulseNs,
                              DmgVec3 vPrevLocal, DmgVec3 vNowLocal,
                              DmgImpact *out) {
  if (!spec || !out)
    return 0;
  if (!dmgFinite(addedImpulseNs) || addedImpulseNs <= 0.0f)
    return 0;
  /* Stock mmCar::Impact stores |J| in CurrentDamage. Compute dv = vPrev - vNow
   * (direction pointing outward toward obstacle). */
  DmgVec3 dv;
  dv.x = dmgClean(vPrevLocal.x - vNowLocal.x, 0.0f);
  dv.y = dmgClean(vPrevLocal.y - vNowLocal.y, 0.0f);
  dv.z = dmgClean(vPrevLocal.z - vNowLocal.z, 0.0f);
  float dvMag = dmgLen(dv);

  /* Prefer impulse/mass magnitude when larger and believable */
  float dvImp = addedImpulseNs / dmgMax(spec->mass, 300.0f);
  DmgVec3 nOut;
  if (dvMag > 0.25f) {
    nOut = dmgNormalize(dv, (DmgVec3){0.0f, 0.0f, 1.0f});
  } else {
    /* Fallback: assume front or rear along travel direction */
    nOut.x = 0.0f;
    nOut.y = 0.0f;
    nOut.z = vPrevLocal.z >= -0.5f ? 1.0f : -1.0f;
  }
  /* Infer approximate contact location on car perimeter along nOut */
  out->contactOffset.x = nOut.x * (spec->width * 0.48f);
  out->contactOffset.y = nOut.y * (spec->height * 0.35f);
  out->contactOffset.z = nOut.z * (spec->length * 0.48f);
  out->normalOutward = nOut;

  /* Closing velocity reconstructed as static-wall equivalent matching dv */
  float vN = dmgMax(dvMag, dmgClamp(dvImp * 0.88f, 0.0f, 60.0f));
  /* Preserve tangential scrape component orthogonal to nOut */
  float pDot = dmgDot(vPrevLocal, nOut);
  out->closingVel.x = vPrevLocal.x - pDot * nOut.x + vN * nOut.x;
  out->closingVel.y = vPrevLocal.y - pDot * nOut.y + vN * nOut.y;
  out->closingVel.z = vPrevLocal.z - pDot * nOut.z + vN * nOut.z;
  out->otherMass = 0.0f; /* already reflected in dv / addedImpulseNs */
  out->friction = 0.35f;
  out->hardness = 1.0f;
  return 1;
}

/* ── Time-based step (thermal, coolant leak, tyre deflation, misfire) ─── */

DMG_FN void dmgStep(DmgState *st, float dt, float throttle, float speedMs,
                    float rpmFrac) {
  if (!st)
    return;
  float h = dmgClamp(dmgClean(dt, 0.0f), 0.0f, 0.25f);
  if (h <= 0.0f)
    return;
  float thr = dmgClamp(dmgClean(throttle, 0.0f), 0.0f, 1.0f);
  float spd = dmgAbs(dmgClamp(dmgClean(speedMs, 0.0f), -120.0f, 120.0f));
  float rpm = dmgClamp(dmgClean(rpmFrac, 0.0f), 0.0f, 1.5f);

  st->simTime += h;

  /* 1. Radiator leak: drains coolant proportionally to damage & pressure */
  if (st->radiator > 0.20f && st->coolantLevel > 0.0f) {
    float rExcess = st->radiator - 0.20f;
    float pressureBoost = 0.65f + 0.85f * dmgSmooth(60.0f, 115.0f,
                                                    st->coolantTempC);
    float leakRate = 0.045f * rExcess * rExcess * pressureBoost;
    /* Severe burst (>0.65) drains faster */
    if (st->radiator > 0.65f)
      leakRate += 0.030f * (st->radiator - 0.65f);
    st->coolantLevel = dmgClamp(st->coolantLevel - leakRate * h, 0.0f, 1.0f);
  }

  /* 2. Coolant temperature ODE (exact exponential relaxation -> unconditionally
   *    stable for any frame dt). */
  int running = !(st->engineDead || st->writtenOff || st->overheated) &&
                (thr > 0.01f || rpm > 0.05f || spd > 0.5f);
  float heatGen;
  if (running) {
    heatGen = 0.22f + 0.78f * (0.25f + 0.75f * thr) * (0.35f + 0.65f * rpm);
    /* Damaged engine generates extra internal friction heat */
    heatGen *= (1.0f + 0.35f * st->engine);
  } else {
    heatGen = 0.0f;
  }

  /* Cooling capacity drops with smashed front grille, radiator damage,
   * and lost coolant. Healthy electric fan holds low-speed temp safe. */
  float grilleFactor = 1.0f - 0.45f * st->bodyZone[DMG_ZONE_FRONT];
  float radFactor = 1.0f - 0.55f * st->radiator;
  float fluidFactor = 0.20f + 0.80f * st->coolantLevel;
  float ramAir = 0.65f + 0.35f * dmgSmooth(0.0f, 35.0f, spd);
  float coolCap = dmgMax(0.11f, grilleFactor * radFactor * fluidFactor * ramAir);

  /* Equilibrium temperature: healthy car holds ~88-98 C across loads;
   * burst/leaking radiator under load climbs past 125 C. */
  float tEq;
  if (!running) {
    tEq = DMG_TEMP_AMBIENT_C;
  } else {
    float nominalRise = 56.0f;
    tEq = DMG_TEMP_AMBIENT_C +
          nominalRise * (heatGen / dmgMax(coolCap * 1.15f, 0.14f));
    /* Thermostat regulates healthy operating floor around 88-92 C */
    float thermostat = 88.0f + 4.0f * thr * rpm;
    if (tEq < thermostat && st->coolantLevel > 0.3f)
      tEq = thermostat;
    tEq = dmgClamp(tEq, DMG_TEMP_AMBIENT_C, 155.0f);
  }

  /* Thermal time constant: faster when coolant is gone (less thermal mass) */
  float tau = running ? (11.0f + 22.0f * st->coolantLevel) : 28.0f;
  float alpha = 1.0f - dmgExp(-h / tau);
  st->coolantTempC = dmgClamp(st->coolantTempC + (tEq - st->coolantTempC) * alpha,
                              DMG_TEMP_AMBIENT_C, 155.0f);

  /* Overheat latch & recovery hysteresis */
  if (st->coolantTempC >= DMG_TEMP_OVERHEAT_C) {
    st->overheated = 1;
  } else if (st->overheated && st->coolantTempC <= DMG_TEMP_COOL_RESET_C) {
    st->overheated = 0;
  }
  /* Extreme boiling heat with almost no coolant cooks the engine block */
  if (st->coolantTempC >= DMG_TEMP_OVERHEAT_C - 3.0f &&
      st->coolantLevel < 0.15f && !st->engineDead && !st->writtenOff) {
    dmgAdd(&st->engine, 0.004f * h);
  }
  if (st->engine >= 0.92f)
    st->engineDead = 1;

  /* 3. Tyre slow/fast deflation + rolling on flat degrades carcass */
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    DmgWheelState *w = &st->wheel[i];
    if (w->punctureRate > 0.0f && w->tyrePressure > 0.0f) {
      w->tyrePressure = dmgClamp(w->tyrePressure - w->punctureRate * h,
                                 0.0f, 1.0f);
    }
    if (w->tyrePressure < 0.35f && spd > 2.0f && !w->detached) {
      float shred = 0.008f * (0.35f - w->tyrePressure) * dmgMin(spd / 15.0f, 2.0f);
      dmgAdd(&w->tyre, shred * h);
    }
  }

  /* 4. Deterministic rough-running misfire phase */
  if (running && st->engine > 0.35f) {
    float freq = 5.0f + 12.0f * rpm;
    st->misfirePhase += freq * h;
    if (st->misfirePhase > 62.831853f)
      st->misfirePhase -= 62.831853f;
  }

  dmgRecomputeEffects(st);
}

/* ── HUD / Telemetry summary ──────────────────────────────────────────── */

DMG_FN void dmgGetSummary(const DmgState *st, DmgSummary *out) {
  if (!st || !out)
    return;
  out->overallPct = dmgPct(st->effects.overallDamage);
  out->structurePct = dmgPct(st->structure);
  out->enginePct = dmgPct(st->engine);
  out->radiatorPct = dmgPct(st->radiator);
  out->transmissionPct = dmgPct(st->transmission);
  out->steeringPct = dmgPct(st->steering);
  out->bodyPct = dmgPct(st->body);
  out->coolantPct = dmgPct(st->coolantLevel);
  out->coolantTempC = (int)(dmgClean(st->coolantTempC, DMG_TEMP_NOMINAL_C) + 0.5f);

  float bSum = 0.0f;
  unsigned flags = 0u;
  int tyreWarn = 0, wheelWarn = 0, brakeWarn = 0;
  for (int i = 0; i < DMG_NUM_WHEELS; i++) {
    const DmgWheelState *w = &st->wheel[i];
    float tyreDmg = dmgMax(w->tyre, 1.0f - w->tyrePressure);
    float suspDmg = dmgMax(w->suspension, w->alignment);
    float comb = dmgMax(dmgMax(tyreDmg, suspDmg), w->wheelLock);
    if (w->detached)
      comb = 1.0f;
    out->wheelPct[i] = dmgPct(comb);
    out->tyrePct[i] = dmgPct(tyreDmg);
    out->suspPct[i] = dmgPct(suspDmg);
    out->brakeCornerPct[i] = dmgPct(w->brake);
    bSum += w->brake;
    if (tyreDmg > 0.30f || w->tyrePressure < 0.65f)
      tyreWarn = 1;
    if (suspDmg > 0.35f || w->wheelLock > 0.35f || w->detached)
      wheelWarn = 1;
    if (w->brake > 0.30f)
      brakeWarn = 1;
  }
  out->brakesPct = dmgPct(bSum * 0.25f);
  for (int z = 0; z < DMG_NUM_ZONES; z++)
    out->zonePct[z] = dmgPct(st->bodyZone[z]);

  out->stalled = st->effects.stalled;
  out->overheated = st->overheated;
  out->writtenOff = st->writtenOff;
  out->stuckGear = st->stuckGear;

  if (st->engine > 0.30f || st->engineDead)
    flags |= DMG_WARN_ENGINE;
  if (st->coolantTempC >= DMG_TEMP_WARN_C || st->overheated)
    flags |= DMG_WARN_OVERHEAT;
  if (st->coolantLevel < 0.65f || st->radiator > 0.25f)
    flags |= DMG_WARN_COOLANT;
  if (st->transmission > 0.30f || st->stuckGear >= 0)
    flags |= DMG_WARN_TRANS;
  if (st->steering > 0.25f || dmgAbs(st->effects.steeringOffset) > 0.025f)
    flags |= DMG_WARN_STEERING;
  if (brakeWarn)
    flags |= DMG_WARN_BRAKES;
  if (tyreWarn)
    flags |= DMG_WARN_TYRE;
  if (wheelWarn)
    flags |= DMG_WARN_WHEEL;
  if (st->writtenOff)
    flags |= DMG_WARN_WRITEOFF;
  if (st->effects.stalled)
    flags |= DMG_WARN_STALLED;
  out->warningFlags = flags;
}

#endif /* DAMAGE_H */
