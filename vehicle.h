/* Midtown Madness Remix - Realistic Vehicle Dynamics Module
 *
 * Freestanding 32-bit-friendly C header (no libc, no malloc, no math.h).
 * Safe to include from driving.h (after Byte / U typedefs) or standalone with
 * -DVEH_HOST_TEST. All symbols carry the `veh` / `VEH_` prefix to avoid
 * colliding with driving.h, suspension.h, and agent.h.
 *
 * Coordinate & Sign Conventions (verified against Open1560 live telemetry):
 *   - World frame: right-handed, +Y up.
 *   - Forward unit vector: e_f = -ICS.World.m2
 *   - Right unit vector:   e_r = cross(e_f, up) = (-e_f.z, 0, e_f.x)
 *   - Left unit vector:    e_l = -e_r = (e_f.z, 0, -e_f.x)
 *   - Body velocity:       vLong = v . e_f, vLat = v . e_l (+ = sliding left)
 *   - Yaw rate (internal): omega = +ICS.AngularVelocity.y (+ = CCW / turn left)
 *   - Road wheel angle:    delta (+ = left turn, - = right turn)
 *   - External steer cmd:  steerInput in [-1, +1] (+1 = right, -1 = left),
 *                          matching SDL axis 0 (LX) and mmCarSim::Steering.
 *   - Ackermann / bicycle yaw moment: M_z = a * Fyf * cos(delta) - b * Fyr.
 *   - Gears (MM1 convention): 0 = R, 1 = N, 2..7 = forward gears.
 */
#ifndef VEHICLE_H
#define VEHICLE_H

#ifdef VEH_HOST_TEST
#ifndef VEH_TYPES_DEFINED
#define VEH_TYPES_DEFINED
typedef unsigned char Byte;
typedef unsigned int U;
#endif
#endif

#include "carpack.h"

/* -------------------------------------------------------------------------- */
/* Constants & enums                                                          */
/* -------------------------------------------------------------------------- */

#define VEH_PI       3.14159265358979323846f
#define VEH_TWO_PI   6.28318530717958647692f
#define VEH_HALF_PI  1.57079632679489661923f
#define VEH_LN2      0.69314718055994530942f
#define VEH_INV_LN2  1.44269504088896340736f
#define VEH_DEG2RAD  0.01745329251994329577f
#define VEH_RAD2DEG  57.2957795130823208768f
#define VEH_GRAVITY  9.80665f

/* Wheel indices (match mmCarSim order: FrontLeft, FrontRight, BackLeft, BackRight) */
enum {
    VEH_WHL_FL = 0,
    VEH_WHL_FR = 1,
    VEH_WHL_BL = 2,
    VEH_WHL_BR = 3,
    VEH_WHL_COUNT = 4
};

/* Steering input mode */
enum {
    VEH_STEER_PAD   = 0, /* speed-sensitive rack + progressive curve + caster SAT */
    VEH_STEER_WHEEL = 1  /* 1:1 linear steering wheel (zero cubic distortion) */
};

/* Turn signal states */
enum {
    VEH_SIG_OFF    = 0,
    VEH_SIG_LEFT   = 1,
    VEH_SIG_RIGHT  = 2,
    VEH_SIG_HAZARD = 3
};

/* Headlight modes */
enum {
    VEH_LIGHT_OFF  = 0,
    VEH_LIGHT_LOW  = 1,
    VEH_LIGHT_HIGH = 2
};

/* Bitflags for vehApplyToSim() */
enum {
    VEH_APPLY_STEERING   = (1 << 0), /* mmCarSim::Steering (+6156) */
    VEH_APPLY_BRAKES     = (1 << 1), /* mmCarSim::Brakes (+6148) with ABS modulation */
    VEH_APPLY_DAMAGE     = (1 << 2), /* mmCarSim::CurrentDamage (+6272) */
    VEH_APPLY_HORN       = (1 << 3), /* mmCarSim::HornPlaying (+7948) */
    VEH_APPLY_WHEEL_BIAS = (1 << 4), /* mmWheel::BrakeRatio (+160) per wheel */
    VEH_APPLY_GRIP_FIX   = (1 << 5)  /* BrakeFront/BackFricMultiplier (+8060/+8064) */
};

/* Verified Open1560 build 104 mmCarSim byte offsets (carsim.h + PDB) */
#define VEH_OFF_ICS_M2         184
#define VEH_OFF_ICS_M3         196
#define VEH_OFF_ICS_VEL        284
#define VEH_OFF_ICS_ANGVEL     296
#define VEH_OFF_DRIVETRAIN     2152
#define VEH_OFF_REAL_DT        2156
#define VEH_OFF_WHEEL_BASE     2376
#define VEH_OFF_WHEEL_STRIDE   616
#define VEH_OFF_WHL_BRAKE_RAT  160
#define VEH_OFF_WHL_TRAVEL     472
#define VEH_OFF_WHL_ONGROUND   496
#define VEH_OFF_WHL_LAT_SLIP   528
#define VEH_OFF_WHL_LONG_SLIP  532
#define VEH_OFF_WHL_FRIC_MUL   564
#define VEH_OFF_WHL_STEER_MUL  568
#define VEH_OFF_ENG_BASE       5760
#define VEH_OFF_ENG_MAXHP      (VEH_OFF_ENG_BASE + 0)
#define VEH_OFF_ENG_MAXRPM     (VEH_OFF_ENG_BASE + 40)
#define VEH_OFF_ENG_THROTTLE   (VEH_OFF_ENG_BASE + 92)
#define VEH_OFF_ENG_RPM        (VEH_OFF_ENG_BASE + 104)
#define VEH_OFF_ENG_CARSIM     (VEH_OFF_ENG_BASE + 116)
#define VEH_OFF_TRANS_BASE     5884
#define VEH_OFF_TRANS_CARSIM   (VEH_OFF_TRANS_BASE + 32)
#define VEH_OFF_TRANS_AUTO     (VEH_OFF_TRANS_BASE + 36)
#define VEH_OFF_TRANS_CLUTCH   (VEH_OFF_TRANS_BASE + 40)
#define VEH_OFF_TRANS_NUMGEARS (VEH_OFF_TRANS_BASE + 52)
#define VEH_OFF_TRANS_GEARS    (VEH_OFF_TRANS_BASE + 56)
#define VEH_OFF_TRANS_MNUMG    (VEH_OFF_TRANS_BASE + 184)
#define VEH_OFF_TRANS_CURGEAR  (VEH_OFF_TRANS_BASE + 200)
#define VEH_OFF_BRAKES         6148
#define VEH_OFF_HANDBRAKE      6152
#define VEH_OFF_STEERING       6156
#define VEH_OFF_MASS           6188
#define VEH_OFF_SPEED          6192
#define VEH_OFF_ENABLE_DMG     6238
#define VEH_OFF_CUR_DMG        6272
#define VEH_OFF_MAX_DMG        6284
#define VEH_OFF_MAX_DMG_SCALED 6292
#define VEH_OFF_HORN_PLAYING   7948
#define VEH_OFF_BRK_FRIC_F     8060
#define VEH_OFF_BRK_FRIC_R     8064
#define VEH_OFF_STEER_MUL      8068

/* -------------------------------------------------------------------------- */
/* Freestanding math helpers (strictly veh-prefixed, no math.h)               */
/* -------------------------------------------------------------------------- */

static float vehAbs(float v) { return v < 0.0f ? -v : v; }
static float vehMin(float a, float b) { return a < b ? a : b; }
static float vehMax(float a, float b) { return a > b ? a : b; }
static float vehClamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
static float vehLerp(float a, float b, float t) { return a + (b - a) * t; }
static float vehSign(float v) { return v > 0.0f ? 1.0f : (v < 0.0f ? -1.0f : 0.0f); }
static float vehSmoothstep(float a, float b, float x) {
    float denom = b - a;
    float t;
    if (vehAbs(denom) < 1.0e-7f) {
        return x >= b ? 1.0f : 0.0f;
    }
    t = vehClamp((x - a) / denom, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float vehSqrt(float x) {
    union { float f; U u; } conv;
    float r;
    int i;
    if (x <= 0.0f) {
        return 0.0f;
    }
    conv.f = x;
    conv.u = 0x1fbd1df5u + (conv.u >> 1);
    r = conv.f;
    for (i = 0; i < 4; i++) {
        r = 0.5f * (r + x / r);
    }
    return r;
}

static float vehSin(float x) {
    float k, x2;
    /* Range reduce to [-pi, pi] */
    if (x > VEH_PI || x < -VEH_PI) {
        k = (float)(int)(x / VEH_TWO_PI + (x >= 0.0f ? 0.5f : -0.5f));
        x -= k * VEH_TWO_PI;
    }
    /* Fold into [-pi/2, pi/2] */
    if (x > VEH_HALF_PI) {
        x = VEH_PI - x;
    } else if (x < -VEH_HALF_PI) {
        x = -VEH_PI - x;
    }
    x2 = x * x;
    return x * (1.0f + x2 * (-0.16666667f +
           x2 * (0.0083333338f +
           x2 * (-0.00019841270f +
           x2 * 0.0000027557319f))));
}

static float vehCos(float x) { return vehSin(x + VEH_HALF_PI); }

static float vehAtan(float x) {
    int neg = 0, inv = 0, red = 0;
    float x2, y;
    const float SQRT3 = 1.73205081f;
    const float TAN_PI_12 = 0.26794919f;
    const float PI_OVER_6 = 0.52359878f;
    if (x < 0.0f) {
        neg = 1;
        x = -x;
    }
    if (x > 1.0f) {
        inv = 1;
        x = 1.0f / x;
    }
    if (x > TAN_PI_12) {
        red = 1;
        x = (SQRT3 * x - 1.0f) / (SQRT3 + x);
    }
    x2 = x * x;
    y = x * (1.0f + x2 * (-0.33333333f +
        x2 * (0.20000000f +
        x2 * (-0.14285714f +
        x2 * 0.11111111f))));
    if (red) {
        y += PI_OVER_6;
    }
    if (inv) {
        y = VEH_HALF_PI - y;
    }
    return neg ? -y : y;
}

static float vehAtan2(float y, float x) {
    if (x > 0.0f) {
        return vehAtan(y / x);
    }
    if (x < 0.0f) {
        return y >= 0.0f ? vehAtan(y / x) + VEH_PI : vehAtan(y / x) - VEH_PI;
    }
    if (y > 0.0f) {
        return VEH_HALF_PI;
    }
    if (y < 0.0f) {
        return -VEH_HALF_PI;
    }
    return 0.0f;
}

static float vehExp(float x) {
    int k;
    float r, p, scale;
    union { float f; U u; } conv;
    if (x < -20.0f) {
        return 0.0f;
    }
    if (x > 20.0f) {
        x = 20.0f;
    }
    k = (int)(x * VEH_INV_LN2 + (x >= 0.0f ? 0.5f : -0.5f));
    r = x - (float)k * VEH_LN2;
    p = 1.0f + r * (1.0f + r * (0.5f + r * (0.16666667f +
        r * (0.041666668f + r * 0.0083333338f))));
    conv.u = (U)(k + 127) << 23;
    scale = conv.f;
    return p * scale;
}

static float vehLog(float x) {
    union { float f; U u; } conv;
    int e;
    float m, u, u2;
    if (x <= 1.0e-12f) {
        return -27.631f;
    }
    conv.f = x;
    e = (int)((conv.u >> 23) & 0xffu) - 127;
    conv.u = (conv.u & 0x007fffffu) | 0x3f800000u;
    m = conv.f;
    if (m > 1.41421356f) {
        m *= 0.5f;
        e += 1;
    }
    u = (m - 1.0f) / (m + 1.0f);
    u2 = u * u;
    return (float)e * VEH_LN2 + 2.0f * u *
           (1.0f + u2 * (0.33333333f + u2 * (0.20000000f + u2 * 0.14285714f)));
}

static float vehPow(float base, float exponent) {
    if (base <= 0.0f) {
        return 0.0f;
    }
    if (vehAbs(exponent - 1.0f) < 1.0e-6f) {
        return base;
    }
    return vehExp(exponent * vehLog(base));
}

/* -------------------------------------------------------------------------- */
/* Public structs                                                             */
/* -------------------------------------------------------------------------- */

typedef struct {
    int mode;                /* VEH_STEER_PAD or VEH_STEER_WHEEL */
    /* Gamepad tuning */
    float padDeadzone;       /* default 0.06 */
    float padLinearityBlend; /* 0 = pure linear, 1 = quadratic (default 0.30) */
    float padLatGBudget;     /* max comfortable lateral g on pad (default 1.08) */
    float padTurnRate;       /* normalized rack turn-in rate (1/s, default 3.8) */
    float padReturnRate;     /* base caster return rate (1/s, default 4.2) */
    /* Steering wheel mode tuning (strictly linear when wheelGamma == 1.0) */
    float wheelMaxAngleDeg;  /* half lock-to-lock (deg); 0 uses carpack default */
    float wheelDeadzone;     /* default 0.005 */
    float wheelGamma;        /* 1.0 = exact linear (zero distortion) */
    int wheelInvert;         /* 0 normal, 1 invert */
    /* Driver aids */
    int absEnabled;          /* 1 = 4-wheel ABS active near real lockup */
    int stallProtection;     /* 1 = auto-dip clutch to avoid hard stalls */
} VehConfig;

typedef struct {
    float steer;             /* [-1..+1], +1 = right (SDL LX / MM1 sign) */
    float throttle;          /* [0..1] */
    float brake;             /* [0..1] */
    float handbrake;         /* [0..1] */
    float clutch;            /* [0..1], 0 = engaged, 1 = disengaged (manual) */
    int manualMode;          /* 0 = auto, 1 = manual transmission */
    int requestGear;         /* -1 = no request, else 0=R, 1=N, 2..7=forward */
    int shiftUp;             /* edge: 1 to request upshift */
    int shiftDown;           /* edge: 1 to request downshift */
    /* Driver controls (edge pulses except hornHeld) */
    int toggleLeftSignal;
    int toggleRightSignal;
    int toggleHazard;
    int cycleLights;         /* 0->low->high->0 */
    int setLights;           /* -1 = unchanged, else VEH_LIGHT_* */
    int hornHeld;            /* 1 while horn active */
    int toggleSeatbelt;
    int ignitionRestart;     /* 1 to restart after stall */
    /* Environment */
    float surfaceMu;         /* <=0 treated as 1.0 (dry asphalt) */
    float wetness;           /* [0..1], reduces tire mu smoothly */
    float surfaceRoughness;  /* [0..1], drives roadTex haptics */
    float kerbCompressVel;   /* max suspension compression velocity (m/s) */
} VehInput;

typedef struct {
    float loadN;             /* vertical normal load Fz (N) */
    float omega;             /* wheel angular speed (rad/s) */
    float slipRatio;         /* longitudinal slip kappa */
    float slipAngle;         /* lateral slip angle alpha (rad) */
    float combinedSlip;      /* normalized combined slip s */
    float fx;                /* longitudinal tire force in wheel frame (N) */
    float fy;                /* lateral tire force in wheel frame (N) */
    float muEff;             /* effective local friction coefficient */
    float brakeTorque;       /* applied brake torque (N*m) */
    float travel;            /* suspension position (m, live sync) */
    int onGround;            /* 1 = touching road */
    int absActive;           /* 1 = wheel currently in ABS release/modulate */
    float absPhase;          /* internal modulator phase (0..1) */
} VehWheelState;

typedef struct {
    float front;             /* [0..1] bumper / radiator / hood */
    float rear;              /* [0..1] trunk / rear bumper */
    float left;              /* [0..1] left quarter / doors / suspension */
    float right;             /* [0..1] right quarter / doors / suspension */
    float undercarriage;     /* [0..1] oil pan / suspension mounts */
    float engine;            /* [0..1] engine block / cooling health */
    float total;             /* [0..1] overall chassis damage */
    float alignBiasRad;      /* steering pull bias (+ left, - right) */
    float brakeBalanceShift; /* shift added to brakeBiasFront */
    float brakeEfficiency;   /* [0.45..1.0] brake force multiplier */
    float enginePowerCeil;   /* [0.25..1.0] max engine power fraction */
    float lastImpactDv;      /* magnitude of most recent impact (m/s) */
    float lastSideSign;      /* +1 left hit, -1 right hit */
    int lastZone;            /* 0=none,1=F,2=R,3=L,4=Rgt,5=Under */
} VehDamageState;

typedef struct {
    int turnSignal;          /* VEH_SIG_OFF / LEFT / RIGHT / HAZARD */
    int signalArmed;         /* 1 once wheel entered signaled turn */
    float signalTimer;       /* blinker phase accumulator (s) */
    float centerHoldTime;    /* time wheel spent centered after turn (s) */
    int blinkOn;             /* 1 during illuminated half-cycle (~1.5 Hz) */
    int lights;              /* VEH_LIGHT_OFF / LOW / HIGH */
    int brakeLights;         /* 1 when foot brake applied */
    int reverseLights;       /* 1 when in reverse (gear == 0) */
    int parkingBrakeInd;     /* 1 when handbrake applied */
    int hornActive;          /* 1 while horn sounded */
    int seatbeltFastened;    /* 1 buckled, 0 unbuckled */
    int seatbeltWarning;     /* 1 when unbuckled & moving */
    int stallWarning;        /* 1 when lugging near stall */
    int engineStalled;       /* 1 when engine stalled */
    int absWarning;          /* 1 when any wheel ABS actively modulating */
    int checkEngine;         /* 1 when engine damage > 55% */
    int damageWarning;       /* 1 when total damage > 50% */
} VehSignals;

/* Non-spammy 1:1 Force-Feedback & Haptics Output Struct.
 * Strictly zero at rest (speed==0, throttle==0, no impact/shift/kerb).
 */
typedef struct {
    float satTorque;         /* [-1..+1] signed steering self-aligning torque */
    float roadTex;           /* [0..1] speed-scaled surface texture */
    float kerbImpact;        /* [0..1] suspension compression spike */
    float engineHarmonic;    /* [0..1] throttle load * RPM harmonic */
    float brakeScrub;        /* [0..1] continuous braking decel scrub */
    float absPulse;          /* [0..1] ABS modulation (only near real lockup) */
    float frontSlip;         /* [0..1] front tire excess slip */
    float rearSlip;          /* [0..1] rear tire excess slip */
    float shiftKick;         /* [0..1] driveline shift shock transient */
    float impactThump;       /* [0..1] low-freq chassis impact transient */
    float impactCrack;       /* [0..1] high-freq impact transient */
    float speedWind;         /* [0..1] aero wind / chassis load */
} VehHaptics;

typedef struct {
    const VehCarSpec *spec;
    VehConfig cfg;

    /* Steering rack state */
    float steerNorm;         /* [-1..+1] shaped rack (+1 right, -1 left) */
    float steerWheelAngleDeg;/* current virtual/physical wheel angle (deg) */
    float steerAngleRad;     /* effective road-wheel angle delta (+left, -right) */
    float steerVelRad;       /* road-wheel angular rate (rad/s) */
    float simSteerCmd;       /* [-1..+1] writeback value for mmCarSim::Steering */
    float satNm;             /* raw self-aligning torque (N*m) */
    float satNorm;           /* normalized SAT [-1..+1] */

    /* Body kinematics (internal right-handed frame: +left, +yaw left) */
    float vLong;             /* forward velocity (m/s) */
    float vLat;              /* lateral velocity (+ left, m/s) */
    float yawRate;           /* yaw angular velocity (+ left/CCW, rad/s) */
    float aLong;             /* longitudinal acceleration (m/s^2) */
    float aLat;              /* lateral acceleration (+ left, m/s^2) */
    float aLongFilt;         /* pitch load-transfer filtered accel (m/s^2) */
    float aLatFilt;          /* roll load-transfer filtered accel (m/s^2) */
    float speed;             /* planar speed (m/s) */

    /* Engine & manual transmission */
    int gear;                /* 0=R, 1=N, 2..7=forward */
    float rpm;
    float engineTorqueNm;
    float clutchEngaged;     /* [0..1] 1=locked, 0=disengaged */
    float shiftTimer;        /* remaining shift cut time (s) */
    float shiftTotal;
    int pendingGear;
    float lowRpmTimer;       /* stall accumulator (s) */
    float revMatchBlip;      /* [0..1] decaying downshift blip signal */
    float shiftShock;        /* [0..1] decaying driveline shock magnitude */
    int lastShiftFrom;
    int lastShiftTo;

    /* Wheels, damage, signals, haptics */
    VehWheelState wheels[VEH_WHL_COUNT];
    VehDamageState dmg;
    VehSignals sig;
    VehHaptics hap;

    /* Transient haptic envelope states */
    float envKerb;
    float envThump;
    float envCrack;
    float kerbCooldown;
    float prevDamageRaw;
    int prevSimGear;
    const Byte *lastSimPtr;
} VehState;

/* -------------------------------------------------------------------------- */
/* Helpers: coordinate conversion, defaults, initialization                   */
/* -------------------------------------------------------------------------- */

static void vehFillBodyVel(const float forward[3], const float velWorld[3],
                           float yawRateWorldY, float *outVLong,
                           float *outVLatLeft, float *outOmegaLeft) {
    float fx = forward[0], fz = forward[2];
    float flen = vehSqrt(fx * fx + fz * fz);
    float lx, lz;
    if (flen < 1.0e-5f) {
        fx = 0.0f;
        fz = -1.0f;
    } else {
        fx /= flen;
        fz /= flen;
    }
    /* Right-handed +Y up: right = cross(forward, up) = (-fz, 0, fx); left = -right */
    lx = fz;
    lz = -fx;
    if (outVLong) {
        *outVLong = velWorld[0] * fx + velWorld[2] * fz;
    }
    if (outVLatLeft) {
        *outVLatLeft = velWorld[0] * lx + velWorld[2] * lz;
    }
    if (outOmegaLeft) {
        *outOmegaLeft = yawRateWorldY;
    }
}

static VehConfig vehDefaultConfig(void) {
    VehConfig c;
    c.mode = VEH_STEER_PAD;
    c.padDeadzone = 0.06f;
    c.padLinearityBlend = 0.30f;
    c.padLatGBudget = 1.08f;
    c.padTurnRate = 3.8f;
    c.padReturnRate = 4.2f;
    c.wheelMaxAngleDeg = 0.0f; /* use carpack wheelLockDeg */
    c.wheelDeadzone = 0.005f;
    c.wheelGamma = 1.0f;
    c.wheelInvert = 0;
    c.absEnabled = 1;
    c.stallProtection = 0;
    return c;
}

static VehInput vehDefaultInput(void) {
    VehInput in;
    int i;
    Byte *p = (Byte *)&in;
    for (i = 0; i < (int)sizeof(VehInput); i++) {
        p[i] = 0;
    }
    in.requestGear = -1;
    in.setLights = -1;
    in.surfaceMu = 1.0f;
    return in;
}

static void vehZeroBytes(void *ptr, int n) {
    Byte *p = (Byte *)ptr;
    int i;
    for (i = 0; i < n; i++) {
        p[i] = 0;
    }
}

static void vehInit(VehState *st, const VehCarSpec *spec) {
    int i;
    float fzF, fzR;
    vehZeroBytes(st, (int)sizeof(VehState));
    st->spec = spec ? spec : &vehCarSpecs[VEH_CAR_DEFAULT];
    st->cfg = vehDefaultConfig();
    st->gear = 2; /* 1st gear ready */
    st->prevSimGear = 2;
    st->pendingGear = -1;
    st->rpm = st->spec->idleRpm;
    st->clutchEngaged = 1.0f;
    st->dmg.brakeEfficiency = 1.0f;
    st->dmg.enginePowerCeil = 1.0f;
    st->sig.seatbeltFastened = 1;
    fzF = 0.5f * st->spec->mass * VEH_GRAVITY * st->spec->frontWeightFrac;
    fzR = 0.5f * st->spec->mass * VEH_GRAVITY * (1.0f - st->spec->frontWeightFrac);
    for (i = 0; i < VEH_WHL_COUNT; i++) {
        st->wheels[i].loadN = (i < 2) ? fzF : fzR;
        st->wheels[i].muEff = (i < 2) ? st->spec->tireMuFront : st->spec->tireMuRear;
        st->wheels[i].onGround = 1;
    }
}

static float vehEffectiveMu(const VehInput *in) {
    float base = (in->surfaceMu > 0.0f) ? in->surfaceMu : 1.0f;
    float wet = vehClamp(in->wetness, 0.0f, 1.0f);
    return vehClamp(base * (1.0f - 0.40f * wet), 0.12f, 1.8f);
}

/* -------------------------------------------------------------------------- */
/* Pacejka-inspired combined-slip Magic Formula                               */
/* -------------------------------------------------------------------------- */

/* Evaluates normalized force factor phi(s) in [0, 1]:
 *   phi(0) = 0, phi(1) = 1.0 (exact peak at optimal slip),
 *   phi(s -> inf) = slideFrac.
 */
static float vehPacejkaPhi(float s, float slideFrac, float *outCB) {
    float sf = vehClamp(slideFrac, 0.55f, 0.96f);
    float cShape = 1.0f + (2.0f / VEH_PI) * vehAtan2(vehSqrt(1.0f - sf * sf), sf);
    float halfPiOverC = VEH_HALF_PI / cShape;
    float bStiff = vehSin(halfPiOverC) / vehMax(vehCos(halfPiOverC), 0.08f);
    if (outCB) {
        *outCB = cShape * bStiff;
    }
    if (s <= 0.0f) {
        return 0.0f;
    }
    return vehSin(cShape * vehAtan(bStiff * s));
}

/* Compute per-wheel combined-slip tire forces in wheel coordinates.
 * Returns normalized combined slip s.
 */
static float vehTireCombinedForces(float kappa, float alpha, float fzN,
                                   float fzNominalN, float muBase,
                                   float slideFrac, float optSlip,
                                   float optAlpha, float *outFx,
                                   float *outFy, float *outMuEff,
                                   float *outCB) {
    float loadRatio, muLoad, sx, sy, s, phi;
    if (fzN <= 1.0f) {
        if (outFx) *outFx = 0.0f;
        if (outFy) *outFy = 0.0f;
        if (outMuEff) *outMuEff = muBase;
        if (outCB) *outCB = 0.0f;
        return 0.0f;
    }
    /* Tire load sensitivity: higher vertical load slightly reduces mu */
    loadRatio = (fzN - fzNominalN) / vehMax(fzNominalN, 100.0f);
    muLoad = vehClamp(muBase * (1.0f - 0.12f * loadRatio),
                      muBase * 0.65f, muBase * 1.15f);
    sx = kappa / vehMax(optSlip, 0.02f);
    sy = alpha / vehMax(optAlpha, 0.03f);
    s = vehSqrt(sx * sx + sy * sy);
    phi = vehPacejkaPhi(s, slideFrac, outCB);
    if (outMuEff) {
        *outMuEff = muLoad;
    }
    if (s < 1.0e-5f) {
        if (outFx) *outFx = 0.0f;
        if (outFy) *outFy = 0.0f;
        return 0.0f;
    }
    if (outFx) {
        *outFx = (sx / s) * muLoad * fzN * phi;
    }
    if (outFy) {
        *outFy = -(sy / s) * muLoad * fzN * phi;
    }
    return s;
}

/* -------------------------------------------------------------------------- */
/* Engine torque curve & manual transmission                                  */
/* -------------------------------------------------------------------------- */

static float vehEngineTorqueCurve(const VehCarSpec *sp, float rpm,
                                  float throttle, float powerCeil) {
    float thr = vehClamp(throttle, 0.0f, 1.0f);
    float peakTqRpm = vehClamp(sp->optRpm * 0.78f, sp->idleRpm + 800.0f, sp->maxRpm * 0.85f);
    float norm, shaped, tqFull, tqBrake, limiter = 1.0f;
    if (rpm < 200.0f) {
        return 0.0f;
    }
    if (rpm <= peakTqRpm) {
        norm = vehClamp((rpm - sp->idleRpm) / vehMax(peakTqRpm - sp->idleRpm, 100.0f), 0.0f, 1.0f);
        shaped = sp->torqueLowFrac + (1.0f - sp->torqueLowFrac) * (1.0f - (1.0f - norm) * (1.0f - norm));
    } else {
        norm = vehClamp((rpm - peakTqRpm) / vehMax(sp->maxRpm - peakTqRpm, 100.0f), 0.0f, 1.0f);
        shaped = 1.0f - (1.0f - sp->torqueRedlineFrac) * (norm * norm);
    }
    tqFull = sp->peakTorqueNm * vehClamp(shaped, 0.35f, 1.0f) * vehClamp(powerCeil, 0.25f, 1.0f);
    if (rpm > sp->maxRpm * 0.97f) {
        limiter = vehClamp((sp->maxRpm * 1.02f - rpm) / (sp->maxRpm * 0.05f), 0.0f, 1.0f);
    }
    /* Negative engine braking torque rises linearly with RPM above idle */
    tqBrake = -sp->engineBrakeNm * (0.25f + 0.75f * vehClamp((rpm - sp->idleRpm) /
              vehMax(sp->maxRpm - sp->idleRpm, 100.0f), 0.0f, 1.0f));
    return vehLerp(tqBrake, tqFull * limiter, thr);
}

static int vehHighestForwardGear(const VehCarSpec *sp) {
    int g;
    for (g = 7; g >= 2; g--) {
        if (sp->gearRatios[g] > 0.01f) {
            return g;
        }
    }
    return 2;
}

static float vehGearRatio(const VehCarSpec *sp, int gear) {
    if (gear < 0 || gear > 7) {
        return 0.0f;
    }
    return sp->gearRatios[gear];
}

static void vehTriggerShift(VehState *st, int targetGear, int manualMode) {
    const VehCarSpec *sp = st->spec;
    int maxG = vehHighestForwardGear(sp);
    float newRatio, wheelOmega, targetRpm, mismatch, q;
    if (targetGear < 0) targetGear = 0;
    if (targetGear > maxG) targetGear = maxG;
    if (targetGear == st->gear || (targetGear >= 2 && vehAbs(sp->gearRatios[targetGear]) < 0.01f)) {
        return;
    }
    st->lastShiftFrom = st->gear;
    st->lastShiftTo = targetGear;
    st->pendingGear = targetGear;
    st->shiftTotal = sp->gcl * (manualMode ? 1.0f : 0.80f);
    st->shiftTimer = st->shiftTotal;
    newRatio = vehAbs(vehGearRatio(sp, targetGear));
    wheelOmega = vehAbs(st->vLong) / vehMax(sp->wheelRadius, 0.1f);
    targetRpm = wheelOmega * newRatio * 60.0f / VEH_TWO_PI;
    mismatch = vehClamp(vehAbs(st->rpm - targetRpm) / vehMax(sp->maxRpm, 1000.0f), 0.0f, 1.0f);
    q = manualMode ? 1.0f : 0.68f;

    /* Downshift rev-match blip signal */
    if (targetGear >= 2 && st->gear > targetGear) {
        st->revMatchBlip = vehClamp((0.28f + 0.90f * mismatch) * q, 0.18f, 1.0f);
        st->shiftShock = vehClamp((0.22f + 0.85f * mismatch) * q, 0.15f, 1.0f);
    } else if (targetGear == 1) {
        st->revMatchBlip = 0.0f;
        st->shiftShock = 0.12f * q;
    } else if (targetGear == 0) {
        st->revMatchBlip = 0.0f;
        st->shiftShock = vehClamp((0.30f + 0.60f * vehClamp(st->speed / 8.0f, 0.0f, 1.0f)) * q, 0.15f, 1.0f);
    } else {
        /* Upshift or engage from N/R */
        st->revMatchBlip = 0.0f;
        st->shiftShock = vehClamp((0.24f + 0.65f * mismatch) * q, 0.16f, 1.0f);
    }
}

/* -------------------------------------------------------------------------- */
/* Speed-sensitive steering rack + wheel mode + SAT                           */
/* -------------------------------------------------------------------------- */

static float vehSpeedSteerLimitRad(const VehState *st, float muEff) {
    const VehCarSpec *sp = st->spec;
    float v = vehAbs(st->vLong);
    float aBudget = muEff * VEH_GRAVITY * st->cfg.padLatGBudget;
    /* Kinematic Ackermann + understeer gradient allowance */
    float understeerGrad = 0.0046f * (2.6f / vehClamp(sp->wheelbase, 2.0f, 6.0f));
    float limit = (sp->wheelbase * aBudget) / (v * v + 10.0f) + understeerGrad * aBudget;
    float rearSlip = vehMax(vehAbs(st->wheels[VEH_WHL_BL].slipAngle),
                            vehAbs(st->wheels[VEH_WHL_BR].slipAngle));
    /* Allow extra countersteer headroom when the rear axle is sliding */
    if (rearSlip > 0.05f) {
        limit += vehClamp((rearSlip - 0.05f) * 0.90f, 0.0f, 0.18f);
    }
    return vehClamp(limit, 0.055f, sp->steerLockRad);
}

static void vehStepSteering(VehState *st, const VehInput *in, float muEff, float dt) {
    const VehCarSpec *sp = st->spec;
    float raw = vehClamp(in->steer, -1.0f, 1.0f);
    float prevDelta = st->steerAngleRad;
    float targetDelta;

    if (st->cfg.mode == VEH_STEER_WHEEL) {
        /* Strict linear steering-wheel path: zero cubic distortion, zero speed clamp */
        float dz = vehClamp(st->cfg.wheelDeadzone, 0.0f, 0.10f);
        float mag, shaped;
        float maxDeg = st->cfg.wheelMaxAngleDeg > 10.0f
                           ? st->cfg.wheelMaxAngleDeg
                           : sp->wheelLockDeg;
        if (st->cfg.wheelInvert) {
            raw = -raw;
        }
        mag = vehAbs(raw);
        if (mag <= dz) {
            shaped = 0.0f;
        } else {
            shaped = (mag - dz) / vehMax(1.0f - dz, 0.01f);
            if (vehAbs(st->cfg.wheelGamma - 1.0f) > 1.0e-4f) {
                shaped = vehPow(shaped, vehClamp(st->cfg.wheelGamma, 0.4f, 3.0f));
            }
        }
        st->steerNorm = raw < 0.0f ? -shaped : shaped;
        st->steerWheelAngleDeg = st->steerNorm * maxDeg;
        /* Convert steering wheel input directly to road wheel angle (+ = left) */
        targetDelta = -st->steerNorm * sp->steerLockRad + st->dmg.alignBiasRad;
        st->steerAngleRad = vehClamp(targetDelta, -sp->steerLockRad, sp->steerLockRad);
    } else {
        /* Gamepad path: smooth deadzone, gentle center blend, speed-sensitive lock,
         * rate-limited rack + progressive caster self-aligning return. */
        float dz = vehClamp(st->cfg.padDeadzone, 0.0f, 0.25f);
        float mag = vehAbs(raw);
        float shaped = 0.0f;
        float deltaMax = vehSpeedSteerLimitRad(st, muEff);
        float returnMask, stepRate, maxStep, diff;
        if (mag > dz) {
            float m = (mag - dz) / vehMax(1.0f - dz, 0.01f);
            float blend = vehClamp(st->cfg.padLinearityBlend, 0.0f, 1.0f);
            shaped = vehLerp(m, m * m, blend);
        }
        targetDelta = -(raw < 0.0f ? -shaped : shaped) * deltaMax + st->dmg.alignBiasRad;
        targetDelta = vehClamp(targetDelta, -sp->steerLockRad, sp->steerLockRad);

        /* Returning toward center (or countersteering) gets caster SAT assistance */
        returnMask = (vehAbs(targetDelta) < vehAbs(st->steerAngleRad) ||
                      targetDelta * st->steerAngleRad < 0.0f) ? 1.0f : 0.0f;
        if (returnMask > 0.5f) {
            stepRate = (st->cfg.padReturnRate +
                        3.2f * vehAbs(st->satNorm) +
                        1.8f * vehClamp(st->speed / 30.0f, 0.0f, 1.0f)) *
                       sp->steerLockRad;
        } else {
            float speedDamp = vehLerp(1.0f, 0.72f, vehClamp(st->speed / 45.0f, 0.0f, 1.0f));
            stepRate = st->cfg.padTurnRate * speedDamp * sp->steerLockRad;
        }
        diff = targetDelta - st->steerAngleRad;
        maxStep = stepRate * dt;
        if (vehAbs(diff) <= maxStep) {
            st->steerAngleRad = targetDelta;
        } else {
            st->steerAngleRad += vehSign(diff) * maxStep;
        }
        st->steerNorm = vehClamp(-st->steerAngleRad / vehMax(sp->steerLockRad, 0.05f), -1.0f, 1.0f);
        st->steerWheelAngleDeg = st->steerNorm * sp->wheelLockDeg;
    }

    st->steerVelRad = (dt > 1.0e-5f) ? (st->steerAngleRad - prevDelta) / dt : 0.0f;
    /* mmCarSim::Steering sign matches SDL (+ = right, - = left) */
    st->simSteerCmd = vehClamp(-st->steerAngleRad / vehMax(sp->steerLockRad, 0.05f), -1.0f, 1.0f);
}

/* Update self-aligning torque from front tire lateral forces and caster trail. */
static void vehUpdateSAT(VehState *st) {
    const VehCarSpec *sp = st->spec;
    float alphaF = 0.5f * (vehAbs(st->wheels[VEH_WHL_FL].slipAngle) +
                           vehAbs(st->wheels[VEH_WHL_FR].slipAngle));
    /* Pneumatic trail collapses smoothly as the front tires saturate/understeer */
    float pneuTrail = sp->casterTrail * 0.58f *
                      vehClamp(1.0f - alphaF / vehMax(3.0f * sp->tireOptAlpha, 0.15f), 0.0f, 1.0f);
    float mechTrail = sp->casterTrail * 0.42f;
    float fyFront = st->wheels[VEH_WHL_FL].fy + st->wheels[VEH_WHL_FR].fy;
    /* Physical torque aligning wheel toward velocity vector (+ left torque when wheel turned right) */
    float torqueNm = -(pneuTrail + mechTrail) * fyFront * vehCos(st->steerAngleRad);
    float dmgPullNm = st->dmg.alignBiasRad * sp->mass * 0.16f *
                      vehClamp(st->speed / 12.0f, 0.0f, 1.0f);
    float refNm = vehMax(sp->mass * VEH_GRAVITY * sp->frontWeightFrac *
                         sp->tireMuFront * sp->casterTrail * 0.90f, 40.0f);
    if (st->speed < 0.25f) {
        st->satNm = 0.0f;
        st->satNorm = 0.0f;
        return;
    }
    st->satNm = torqueNm + dmgPullNm;
    st->satNorm = vehClamp(st->satNm / refNm, -1.0f, 1.0f);
}

/* -------------------------------------------------------------------------- */
/* Zone-based realistic damage model                                          */
/* -------------------------------------------------------------------------- */

static void vehRecomputeDamageEffects(VehState *st) {
    VehDamageState *d = &st->dmg;
    d->front = vehClamp(d->front, 0.0f, 1.0f);
    d->rear = vehClamp(d->rear, 0.0f, 1.0f);
    d->left = vehClamp(d->left, 0.0f, 1.0f);
    d->right = vehClamp(d->right, 0.0f, 1.0f);
    d->undercarriage = vehClamp(d->undercarriage, 0.0f, 1.0f);
    d->engine = vehClamp(d->engine, 0.0f, 1.0f);

    /* Weighted chassis health */
    d->total = vehClamp(
        0.30f * d->front + 0.14f * d->rear +
        0.16f * d->left + 0.16f * d->right +
        0.10f * d->undercarriage + 0.26f * d->engine,
        0.0f, 1.0f);

    /* Bent front/side suspension introduces realistic steering pull (+left, -right) */
    d->alignBiasRad = vehClamp(
        (d->left - d->right) * 0.042f +
        (d->front > 0.25f ? (d->front - 0.25f) * 0.015f * d->lastSideSign : 0.0f),
        -0.075f, 0.075f);

    /* Front damage hurts front brakes -> shifts bias rearward; rear shifts forward */
    d->brakeBalanceShift = vehClamp(0.12f * (d->rear - d->front), -0.12f, 0.12f);
    d->brakeEfficiency = vehClamp(
        1.0f - 0.24f * d->front - 0.12f * d->rear - 0.10f * d->undercarriage,
        0.45f, 1.0f);

    /* Engine damage degrades peak power down to limp-home ceiling (25%) */
    d->enginePowerCeil = vehClamp(1.0f - 0.65f * d->engine, 0.25f, 1.0f);
}

/* Record an impact given world velocity delta (m/s), vehicle forward vector,
 * and optional raw MM1 damage delta (for blending with engine impacts).
 */
static void vehRecordImpact(VehState *st, float dvWorldX, float dvWorldY,
                            float dvWorldZ, const float forward[3],
                            float rawGameDamageDelta) {
    const VehCarSpec *sp = st->spec;
    float dvLong, dvLatLeft, dvVert, dvMag;
    float tapScale, energyFrac, absLong, absLat, sumAxes;
    float wFront = 0.0f, wRear = 0.0f, wLeft = 0.0f, wRight = 0.0f, wUnder = 0.0f;
    float maxComp = 0.0f;
    int zone = 0;
    float dvVec[3];
    dvVec[0] = dvWorldX;
    dvVec[1] = dvWorldY;
    dvVec[2] = dvWorldZ;

    vehFillBodyVel(forward, dvVec, 0.0f, &dvLong, &dvLatLeft, 0);
    dvVert = dvWorldY;
    dvMag = vehSqrt(dvWorldX * dvWorldX + dvWorldY * dvWorldY + dvWorldZ * dvWorldZ);
    if (dvMag < 0.05f && rawGameDamageDelta <= 0.0f) {
        return;
    }
    /* Tiny parking taps (< 0.8 m/s) are attenuated to zero structural damage */
    if (dvMag < 0.8f) {
        tapScale = 0.0f;
    } else if (dvMag < 3.0f) {
        tapScale = 0.06f + 0.34f * vehSmoothstep(0.8f, 3.0f, dvMag);
    } else {
        tapScale = 1.0f;
    }

    /* Kinetic energy normalized by stock MaxDamage (in Joules) */
    energyFrac = (0.5f * sp->mass * dvMag * dvMag) / vehMax(sp->maxDamage, 100000.0f);
    if (rawGameDamageDelta > 0.0f) {
        float rawFrac = rawGameDamageDelta / vehMax(sp->maxDamage, 100000.0f);
        float rawDvEst = rawGameDamageDelta / vehMax(sp->mass, 100.0f);
        float rawScale = 0.45f + 0.55f * vehClamp((rawDvEst - 2.0f) / 14.0f, 0.0f, 1.0f);
        energyFrac = vehMax(energyFrac, rawFrac * rawScale);
    }
    energyFrac *= tapScale;

    absLong = vehAbs(dvLong);
    absLat = vehAbs(dvLatLeft);
    if (dvLong < -0.1f) { wFront = -dvLong; }
    else if (dvLong > 0.1f) { wRear = dvLong; }
    if (dvLatLeft < -0.1f) { wLeft = -dvLatLeft; }
    else if (dvLatLeft > 0.1f) { wRight = dvLatLeft; }
    if (dvVert > 0.6f) { wUnder = dvVert; }

    sumAxes = wFront + wRear + wLeft + wRight + wUnder;
    if (sumAxes < 1.0e-4f) {
        /* Fallback to frontal if zero direction info */
        wFront = 1.0f;
        sumAxes = 1.0f;
    }
    wFront /= sumAxes;
    wRear  /= sumAxes;
    wLeft  /= sumAxes;
    wRight /= sumAxes;
    wUnder /= sumAxes;

    if (wFront > maxComp) { maxComp = wFront; zone = 1; }
    if (wRear  > maxComp) { maxComp = wRear;  zone = 2; }
    if (wLeft  > maxComp) { maxComp = wLeft;  zone = 3; }
    if (wRight > maxComp) { maxComp = wRight; zone = 4; }
    if (wUnder > maxComp) { maxComp = wUnder; zone = 5; }

    st->dmg.front         += energyFrac * wFront * 1.35f;
    st->dmg.rear          += energyFrac * wRear  * 0.90f;
    st->dmg.left          += energyFrac * wLeft  * 1.55f;
    st->dmg.right         += energyFrac * wRight * 1.55f;
    st->dmg.undercarriage += energyFrac * wUnder * 1.10f;

    if (wLeft > wRight + 0.05f) {
        st->dmg.lastSideSign = 1.0f;
    } else if (wRight > wLeft + 0.05f) {
        st->dmg.lastSideSign = -1.0f;
    } else if (absLong > absLat && st->dmg.lastSideSign == 0.0f) {
        st->dmg.lastSideSign = (st->steerAngleRad >= 0.0f) ? 1.0f : -1.0f;
    }

    /* Severe frontal and undercarriage hits damage engine / radiator */
    if (dvMag > 3.2f) {
        float sev = vehClamp((dvMag - 3.2f) / 10.0f, 0.0f, 1.0f);
        st->dmg.engine += energyFrac * (wFront * (0.40f + 0.70f * sev) +
                                        wUnder * (0.25f + 0.45f * sev));
    }

    st->dmg.lastImpactDv = dvMag;
    st->dmg.lastZone = zone;
    vehRecomputeDamageEffects(st);

    /* Non-spammy impact haptic envelopes (zero for tiny taps < 0.8 m/s) */
    if (dvMag >= 0.8f) {
        float s = vehClamp((dvMag - 0.8f) / 15.0f, 0.08f, 1.0f);
        if (s > st->envThump) st->envThump = s;
        if (s * 0.92f > st->envCrack) st->envCrack = s * 0.92f;
    }
}

/* -------------------------------------------------------------------------- */
/* Driver-training simulator state machine (signals, lights, indicators)      */
/* -------------------------------------------------------------------------- */

static void vehStepSignals(VehState *st, const VehInput *in, float dt) {
    VehSignals *sg = &st->sig;
    int prevSig = sg->turnSignal;

    /* Edge-triggered stalk switches */
    if (in->toggleHazard) {
        sg->turnSignal = (sg->turnSignal == VEH_SIG_HAZARD)
                             ? VEH_SIG_OFF : VEH_SIG_HAZARD;
        sg->signalArmed = 0;
        sg->centerHoldTime = 0.0f;
    } else if (in->toggleLeftSignal) {
        sg->turnSignal = (sg->turnSignal == VEH_SIG_LEFT)
                             ? VEH_SIG_OFF : VEH_SIG_LEFT;
        sg->signalArmed = 0;
        sg->centerHoldTime = 0.0f;
    } else if (in->toggleRightSignal) {
        sg->turnSignal = (sg->turnSignal == VEH_SIG_RIGHT)
                             ? VEH_SIG_OFF : VEH_SIG_RIGHT;
        sg->signalArmed = 0;
        sg->centerHoldTime = 0.0f;
    }

    if (sg->turnSignal != prevSig && sg->turnSignal != VEH_SIG_OFF) {
        sg->signalTimer = 0.0f; /* start immediately illuminated */
    }

    /* Steering-column auto-cancel cam (never cancels hazard) */
    if (sg->turnSignal == VEH_SIG_LEFT || sg->turnSignal == VEH_SIG_RIGHT) {
        int wantLeft = (sg->turnSignal == VEH_SIG_LEFT);
        float dirDelta = wantLeft ? st->steerAngleRad : -st->steerAngleRad;
        float dirInput = wantLeft ? -in->steer : in->steer;
        if (!sg->signalArmed) {
            if (st->speed > 1.0f && (dirDelta >= 0.12f || dirInput >= 0.35f)) {
                sg->signalArmed = 1;
                sg->centerHoldTime = 0.0f;
            }
        } else {
            int centered = (vehAbs(st->steerAngleRad) <= 0.045f &&
                            vehAbs(in->steer) <= 0.12f);
            if (centered) {
                sg->centerHoldTime += dt;
                if (sg->centerHoldTime >= 0.12f) {
                    sg->turnSignal = VEH_SIG_OFF;
                    sg->signalArmed = 0;
                    sg->centerHoldTime = 0.0f;
                }
            } else {
                sg->centerHoldTime = 0.0f;
            }
        }
    }

    /* 1.5 Hz FMVSS/ECE flasher (~333 ms on, ~333 ms off) */
    if (sg->turnSignal != VEH_SIG_OFF) {
        sg->signalTimer += dt;
        if (sg->signalTimer >= 0.6667f) {
            sg->signalTimer -= 0.6667f;
        }
        sg->blinkOn = (sg->signalTimer < 0.3333f) ? 1 : 0;
    } else {
        sg->signalTimer = 0.0f;
        sg->blinkOn = 0;
    }

    /* Headlights */
    if (in->setLights >= VEH_LIGHT_OFF && in->setLights <= VEH_LIGHT_HIGH) {
        sg->lights = in->setLights;
    } else if (in->cycleLights) {
        sg->lights = (sg->lights + 1) % 3;
    }

    if (in->toggleSeatbelt) {
        sg->seatbeltFastened = sg->seatbeltFastened ? 0 : 1;
    }

    sg->brakeLights = (in->brake > 0.04f) ? 1 : 0;
    sg->reverseLights = (st->gear == 0) ? 1 : 0;
    sg->parkingBrakeInd = (in->handbrake > 0.10f) ? 1 : 0;
    sg->hornActive = in->hornHeld ? 1 : 0;
    sg->seatbeltWarning = (!sg->seatbeltFastened && st->speed > 1.5f) ? 1 : 0;
    sg->checkEngine = (st->dmg.engine > 0.55f) ? 1 : 0;
    sg->damageWarning = (st->dmg.total > 0.50f) ? 1 : 0;
}

/* -------------------------------------------------------------------------- */
/* Haptics & FFB output synthesis (strictly zero at rest)                     */
/* -------------------------------------------------------------------------- */

static void vehUpdateHaptics(VehState *st, const VehInput *in, float dt) {
    VehHaptics *h = &st->hap;
    float kmh = st->speed * 3.6f;
    float rpmNorm = vehClamp((st->rpm - st->spec->idleRpm) /
                             vehMax(st->spec->maxRpm - st->spec->idleRpm, 100.0f),
                             0.0f, 1.0f);
    float fSlip = 0.0f, rSlip = 0.0f, absP = 0.0f;
    int i, anyAbs = 0;

    /* Decay transient envelopes cleanly */
    st->envThump = vehMax(0.0f, st->envThump - dt * 5.2f);
    st->envCrack = vehMax(0.0f, st->envCrack - dt * 11.5f);
    st->envKerb  = vehMax(0.0f, st->envKerb  - dt * 12.0f);
    st->revMatchBlip = vehMax(0.0f, st->revMatchBlip - dt * 5.5f);
    st->shiftShock   = vehMax(0.0f, st->shiftShock   - dt * 8.0f);
    if (st->kerbCooldown > 0.0f) {
        st->kerbCooldown = vehMax(0.0f, st->kerbCooldown - dt);
    }

    if (st->speed > 2.2f && in->kerbCompressVel > 0.42f && st->kerbCooldown <= 0.0f) {
        float ks = vehClamp((in->kerbCompressVel - 0.32f) / 1.90f, 0.10f, 1.0f);
        if (ks > st->envKerb) st->envKerb = ks;
        st->kerbCooldown = 0.11f;
    }

    for (i = 0; i < VEH_WHL_COUNT; i++) {
        const VehWheelState *w = &st->wheels[i];
        if (!w->onGround) continue;
        if (w->combinedSlip > 0.90f && st->speed > 2.0f) {
            float ex = vehClamp((w->combinedSlip - 0.90f) / 2.20f, 0.0f, 1.0f);
            if (i < 2 && ex > fSlip) fSlip = ex;
            if (i >= 2 && ex > rSlip) rSlip = ex;
        }
        if (w->absActive && st->speed > 2.5f) {
            float p = 0.5f - 0.5f * vehCos(w->absPhase * VEH_TWO_PI);
            if (p > absP) absP = p;
            anyAbs = 1;
        }
    }
    st->sig.absWarning = anyAbs;

    h->satTorque = st->satNorm;
    h->roadTex = (kmh > 6.0f)
        ? vehSmoothstep(6.0f, 180.0f, kmh) * (0.28f + 0.72f * vehClamp(in->surfaceRoughness, 0.0f, 1.0f))
        : 0.0f;
    h->kerbImpact = st->envKerb;
    /* Load-based engine harmonic: strictly 0 when off-throttle or stalled */
    h->engineHarmonic = (st->sig.engineStalled || in->throttle < 0.01f)
        ? 0.0f
        : vehClamp(in->throttle * (0.25f + 0.75f * rpmNorm), 0.0f, 1.0f);
    h->brakeScrub = (kmh > 2.5f && in->brake > 0.02f)
        ? vehClamp(in->brake * vehClamp(kmh / 95.0f, 0.25f, 1.0f) * st->dmg.brakeEfficiency, 0.0f, 1.0f)
        : 0.0f;
    h->absPulse = absP;
    h->frontSlip = fSlip;
    h->rearSlip = rSlip;
    h->shiftKick = st->shiftShock;
    h->impactThump = st->envThump;
    h->impactCrack = st->envCrack;
    h->speedWind = (kmh > 10.0f) ? vehClamp((st->speed * st->speed) / (60.0f * 60.0f), 0.0f, 1.0f) : 0.0f;
}

/* Convenience mixer converting 12-channel VehHaptics to dual-motor gamepad rumble. */
static void vehMixDualMotor(const VehHaptics *h, float *outLow, float *outHigh) {
    float low = 0.0f, high = 0.0f;
    low  += 0.26f * h->speedWind + 0.14f * h->roadTex;
    high += 0.11f * h->speedWind + 0.08f * h->roadTex;
    low  += 0.10f * h->engineHarmonic;
    high += 0.12f * h->engineHarmonic;
    low  += 0.45f * h->brakeScrub * (1.0f - 0.55f * h->absPulse);
    high += 0.08f * h->brakeScrub + 0.14f * h->absPulse;
    low  = vehMax(low, 0.18f * vehMax(h->frontSlip, h->rearSlip));
    high = vehMax(high, 0.52f * vehMax(h->frontSlip, h->rearSlip));
    low  = vehMax(low, 0.54f * h->kerbImpact);
    high = vehMax(high, 0.20f * h->kerbImpact);
    low  = vehMax(low, 0.56f * h->shiftKick);
    high = vehMax(high, 0.28f * h->shiftKick);
    low  = vehMax(low, 0.98f * h->impactThump);
    high = vehMax(high, 0.78f * h->impactCrack);
    if (low < 0.015f) low = 0.0f;
    if (high < 0.015f) high = 0.0f;
    if (outLow)  *outLow  = vehClamp(low, 0.0f, 1.0f);
    if (outHigh) *outHigh = vehClamp(high, 0.0f, 1.0f);
}

/* -------------------------------------------------------------------------- */
/* Full standalone vehicle dynamics step                                      */
/* -------------------------------------------------------------------------- */

static void vehStep(VehState *st, const VehInput *in, float dt) {
    const VehCarSpec *sp = st->spec;
    float muEnv = vehEffectiveMu(in);
    float m = vehMax(sp->mass, 200.0f);
    float L = vehMax(sp->wheelbase, 1.0f);
    float a = L * (1.0f - sp->frontWeightFrac); /* CG to front axle */
    float b = L * sp->frontWeightFrac;          /* CG to rear axle */
    float trAvg = 0.5f * (sp->trackFront + sp->trackRear);
    float R = vehMax(sp->wheelRadius, 0.12f);
    float Iz = vehMax(sp->yawInertia, 200.0f);
    float rollSplitF = sp->antiRollFront / vehMax(sp->antiRollFront + sp->antiRollRear, 1.0f);
    float wheelI = vehMax(0.55f * (0.018f * m) * R * R, 1.0f);
    float thr = vehClamp(in->throttle, 0.0f, 1.0f);
    float brk = vehClamp(in->brake, 0.0f, 1.0f);
    float hb  = vehClamp(in->handbrake, 0.0f, 1.0f);
    float biasF = vehClamp(sp->brakeBiasFront + st->dmg.brakeBalanceShift, 0.45f, 0.80f);
    int substeps = 4, s, i;
    float subDt, totalFx, totalFy, totalMz, delta, cosD, sinD;
    float sumLong = 0.0f, sumLat = 0.0f;

    if (!in || !st) {
        return;
    }
    dt = vehClamp(dt, 0.0f, 0.05f);
    if (dt <= 0.0f) {
        return;
    }

    /* Restart after stall if requested or stall protection active */
    if (st->sig.engineStalled && (in->ignitionRestart || st->cfg.stallProtection)) {
        st->sig.engineStalled = 0;
        st->rpm = sp->idleRpm;
        st->lowRpmTimer = 0.0f;
    }

    /* Shift requests */
    if (in->requestGear >= 0) {
        vehTriggerShift(st, in->requestGear, in->manualMode);
    } else if (in->shiftUp) {
        vehTriggerShift(st, st->gear + 1, in->manualMode);
    } else if (in->shiftDown) {
        vehTriggerShift(st, st->gear - 1, in->manualMode);
    }

    /* Automatic transmission shift logic (when !manualMode and forward gear) */
    if (!in->manualMode && st->shiftTimer <= 0.0f && st->gear >= 2) {
        int maxG = vehHighestForwardGear(sp);
        if (st->rpm > sp->maxRpm * 0.90f && st->gear < maxG) {
            vehTriggerShift(st, st->gear + 1, 0);
        } else if (st->rpm < sp->optRpm * 0.46f && st->gear > 2) {
            vehTriggerShift(st, st->gear - 1, 0);
        }
    }

    /* Update shift timer & clutch engagement ramp */
    if (st->shiftTimer > 0.0f) {
        st->shiftTimer -= dt;
        st->clutchEngaged = vehMax(0.0f, st->clutchEngaged - dt * 12.0f);
        if (st->shiftTimer <= 0.0f && st->pendingGear >= 0) {
            st->gear = st->pendingGear;
            st->pendingGear = -1;
            st->shiftTimer = 0.0f;
        }
    } else {
        float targetClutch;
        if (in->manualMode) {
            targetClutch = 1.0f - vehClamp(in->clutch, 0.0f, 1.0f);
        } else {
            /* Smooth automatic launch clutch engagement */
            targetClutch = (st->gear == 1) ? 0.0f
                           : (st->speed < 2.2f ? vehClamp(0.20f + 0.80f * thr, 0.0f, 1.0f) : 1.0f);
        }
        /* Stall protection auto-dips clutch near stall */
        if (st->cfg.stallProtection && st->gear != 1 && st->rpm < sp->idleRpm * 0.75f && thr < 0.2f) {
            targetClutch = 0.0f;
        }
        if (targetClutch > st->clutchEngaged) {
            st->clutchEngaged = vehMin(targetClutch, st->clutchEngaged + dt * 5.5f);
        } else {
            st->clutchEngaged = vehMax(targetClutch, st->clutchEngaged - dt * 10.0f);
        }
    }

    /* Steering rack update */
    vehStepSteering(st, in, muEnv, dt);
    delta = st->steerAngleRad;
    cosD = vehCos(delta);
    sinD = vehSin(delta);

    /* Substepped tire / wheel / rigid-body dynamics for unconditional stability */
    if (dt > 0.016f) substeps = 6;
    if (dt > 0.032f) substeps = 10;
    subDt = dt / (float)substeps;

    for (s = 0; s < substeps; s++) {
        float fDown = sp->aeroDownforceCoeff * st->vLong * vehAbs(st->vLong);
        float dFzLong = (m * st->aLongFilt * sp->cgHeight) / L;
        float dFzLat  = (m * st->aLatFilt  * sp->cgHeight) / vehMax(trAvg, 1.0f);
        float fzFrontNom = 0.5f * m * VEH_GRAVITY * sp->frontWeightFrac;
        float fzRearNom  = 0.5f * m * VEH_GRAVITY * (1.0f - sp->frontWeightFrac);
        float fz[VEH_WHL_COUNT];
        float ratio = vehGearRatio(sp, st->gear);
        float drivenOmega = 0.0f, drivenCount = 0.0f, rpmFromWheels;
        float effThrottle = st->sig.engineStalled ? 0.0f : vehMax(thr, st->revMatchBlip * 0.65f);
        float totalDriveTq = 0.0f;
        float wtAlpha = 1.0f - vehExp(-subDt / 0.07f);

        /* Dynamic vertical load transfer:
         * Braking (aLong < 0) => dFzLong < 0 => front gains load, rear loses load.
         * Left turn (aLat > 0) => dFzLat > 0 => right wheels gain load, left lose load. */
        fz[VEH_WHL_FL] = vehMax(0.0f, fzFrontNom + 0.20f * fDown - 0.5f * dFzLong - dFzLat * rollSplitF);
        fz[VEH_WHL_FR] = vehMax(0.0f, fzFrontNom + 0.20f * fDown - 0.5f * dFzLong + dFzLat * rollSplitF);
        fz[VEH_WHL_BL] = vehMax(0.0f, fzRearNom  + 0.30f * fDown + 0.5f * dFzLong - dFzLat * (1.0f - rollSplitF));
        fz[VEH_WHL_BR] = vehMax(0.0f, fzRearNom  + 0.30f * fDown + 0.5f * dFzLong + dFzLat * (1.0f - rollSplitF));

        /* Driven-axle angular speed feedback for RPM */
        for (i = 0; i < VEH_WHL_COUNT; i++) {
            int driven = (sp->drivetrain == VEH_DT_AWD) ||
                         (sp->drivetrain == VEH_DT_FWD && i < 2) ||
                         (sp->drivetrain == VEH_DT_RWD && i >= 2);
            if (driven) {
                drivenOmega += st->wheels[i].omega;
                drivenCount += 1.0f;
            }
        }
        if (drivenCount > 0.0f) drivenOmega /= drivenCount;
        rpmFromWheels = vehAbs(drivenOmega * ratio) * 60.0f / VEH_TWO_PI;

        if (st->sig.engineStalled) {
            st->rpm = vehMax(0.0f, st->rpm - subDt * 2400.0f);
            st->engineTorqueNm = 0.0f;
            st->sig.stallWarning = 1;
        } else {
            float targetFreeRpm = sp->idleRpm + effThrottle * (sp->maxRpm - sp->idleRpm);
            float coupled = (st->gear != 1 && vehAbs(ratio) > 0.01f) ? st->clutchEngaged : 0.0f;
            float tgtRpm = vehLerp(targetFreeRpm, vehMax(rpmFromWheels, 150.0f), coupled);
            if (!in->manualMode && tgtRpm < sp->idleRpm) {
                tgtRpm = sp->idleRpm;
            }
            st->rpm += (tgtRpm - st->rpm) * vehClamp(subDt * 18.0f, 0.0f, 1.0f);
            st->rpm = vehClamp(st->rpm, 0.0f, sp->maxRpm * 1.06f);

            /* Manual stall warning & stall condition */
            if (in->manualMode && st->gear != 1 && st->clutchEngaged > 0.65f &&
                st->rpm < sp->idleRpm * 0.72f) {
                st->sig.stallWarning = 1;
                if (!st->cfg.stallProtection && st->rpm < sp->idleRpm * 0.45f) {
                    st->lowRpmTimer += subDt;
                    if (st->lowRpmTimer > 0.35f) {
                        st->sig.engineStalled = 1;
                    }
                }
            } else {
                st->sig.stallWarning = 0;
                st->lowRpmTimer = 0.0f;
            }

            st->engineTorqueNm = vehEngineTorqueCurve(sp, st->rpm, effThrottle, st->dmg.enginePowerCeil);
            if (st->dmg.engine < 1.0f && st->rpm > sp->maxRpm * 1.03f) {
                st->dmg.engine = vehClamp(st->dmg.engine + subDt * 0.015f, 0.0f, 1.0f);
                vehRecomputeDamageEffects(st);
            }
            totalDriveTq = st->engineTorqueNm * ratio * st->clutchEngaged;
        }

        totalFx = 0.0f;
        totalFy = 0.0f;
        totalMz = 0.0f;

        for (i = 0; i < VEH_WHL_COUNT; i++) {
            VehWheelState *w = &st->wheels[i];
            int isFront = (i < 2);
            float halfTr = isFront ? 0.5f * sp->trackFront : 0.5f * sp->trackRear;
            float rx = isFront ? a : -b;
            float ry = (i == VEH_WHL_FL || i == VEH_WHL_BL) ? halfTr : -halfTr;
            /* Body-frame velocity at wheel contact patch (omega > 0 = CCW left) */
            float vxBody = st->vLong - st->yawRate * ry;
            float vyBody = st->vLat  + st->yawRate * rx;
            float vwx = isFront ? (vxBody * cosD + vyBody * sinD) : vxBody;
            float vwy = isFront ? (vyBody * cosD - vxBody * sinD) : vyBody;
            float vDenom = vehMax(vehAbs(vwx), 1.5f);
            float kappa = vehClamp((w->omega * R - vwx) / vDenom, -1.5f, 1.5f);
            float alpha = vehAtan2(vwy, vDenom);
            float muBase = (isFront ? sp->tireMuFront : sp->tireMuRear) * muEnv;
            float slideFrac = isFront ? sp->tireSlideFracFront : sp->tireSlideFracRear;
            float fzNom = isFront ? fzFrontNom : fzRearNom;
            float fxW, fyW, muEffW, cbSlope, combSlip;
            float driveShare = 0.0f, tDriveW, tBrakeBase, tBrakeEff, absScale = 1.0f;
            float kwDamp, omegaTmp, fxChassis, fyChassis;

            combSlip = vehTireCombinedForces(
                kappa, alpha, fz[i], fzNom, muBase, slideFrac,
                sp->tireOptSlip, sp->tireOptAlpha,
                &fxW, &fyW, &muEffW, &cbSlope);

            if (sp->drivetrain == VEH_DT_AWD) {
                driveShare = isFront ? (0.5f * sp->awdFrontSplit) : (0.5f * (1.0f - sp->awdFrontSplit));
            } else if (sp->drivetrain == VEH_DT_FWD && isFront) {
                driveShare = 0.5f;
            } else if (sp->drivetrain == VEH_DT_RWD && !isFront) {
                driveShare = 0.5f;
            }
            tDriveW = totalDriveTq * driveShare;

            /* Brake distribution (hydraulic + handbrake rear lockup) */
            tBrakeBase = brk * sp->brakeTorqueMax * st->dmg.brakeEfficiency *
                         (isFront ? (0.5f * biasF) : (0.5f * (1.0f - biasF)));

            /* 4-wheel independent ABS with slip hysteresis */
            if (st->cfg.absEnabled && brk > 0.05f && st->speed > 2.5f && w->onGround) {
                if (!w->absActive && kappa < -0.15f) {
                    w->absActive = 1;
                } else if (w->absActive && kappa > -0.09f && brk < 0.15f) {
                    w->absActive = 0;
                } else if (w->absActive && kappa > -0.07f) {
                    w->absActive = 0;
                }
                if (w->absActive) {
                    w->absPhase += subDt * (10.0f + 4.0f * brk);
                    if (w->absPhase >= 1.0f) w->absPhase -= 1.0f;
                    absScale = (w->absPhase < 0.45f) ? 0.25f : 0.92f;
                } else {
                    w->absPhase = 0.0f;
                }
            } else {
                w->absActive = 0;
                w->absPhase = 0.0f;
            }
            tBrakeEff = tBrakeBase * absScale;
            if (!isFront && hb > 0.01f) {
                tBrakeEff += hb * sp->brakeTorqueMax * 0.55f;
            }

            /* Semi-implicit wheel angular velocity update (stable across 0..120 m/s) */
            kwDamp = (muEffW * fz[i] / vehMax(sp->tireOptSlip * vDenom, 0.05f)) * R *
                     (combSlip < 1.0f ? (cbSlope * 0.85f) : 0.15f);
            omegaTmp = w->omega + subDt * (tDriveW - R * fxW) / (wheelI + subDt * R * kwDamp);
            if (tBrakeEff > 0.0f) {
                float dOmega = (tBrakeEff * subDt) / wheelI;
                if (vehAbs(omegaTmp) <= dOmega) {
                    omegaTmp = 0.0f;
                } else {
                    omegaTmp -= vehSign(omegaTmp) * dOmega;
                }
            }
            w->omega = omegaTmp;
            w->loadN = fz[i];
            w->slipRatio = kappa;
            w->slipAngle = alpha;
            w->combinedSlip = combSlip;
            w->fx = fxW;
            w->fy = fyW;
            w->muEff = muEffW;
            w->brakeTorque = tBrakeEff;

            /* Rotate wheel forces to chassis frame & sum yaw moment */
            if (isFront) {
                fxChassis = fxW * cosD - fyW * sinD;
                fyChassis = fxW * sinD + fyW * cosD;
            } else {
                fxChassis = fxW;
                fyChassis = fyW;
            }
            totalFx += fxChassis;
            totalFy += fyChassis;
            totalMz += rx * fyChassis - ry * fxChassis;
        }

        /* Aerodynamic drag + rolling resistance */
        {
            float fDrag = -sp->aeroDragCoeff * st->vLong * vehAbs(st->vLong);
            float fRoll = -0.015f * m * VEH_GRAVITY * vehClamp(st->vLong / 1.0f, -1.0f, 1.0f);
            float aLongNow = (totalFx + fDrag + fRoll) / m;
            float aLatNow  = totalFy / m;
            float omegaDot = totalMz / Iz;
            /* Integrate rigid-body velocities with centripetal Coriolis coupling */
            st->vLong += (aLongNow + st->vLat * st->yawRate) * subDt;
            st->vLat  += (aLatNow  - st->vLong * st->yawRate) * subDt;
            st->yawRate += omegaDot * subDt;
            /* Low-speed rest snap to prevent drift creep */
            if (vehAbs(st->vLong) < 0.03f && vehAbs(st->vLat) < 0.03f &&
                thr < 0.02f && brk > 0.05f) {
                st->vLong = 0.0f;
                st->vLat = 0.0f;
                st->yawRate = 0.0f;
            }
            st->aLongFilt += (aLongNow - st->aLongFilt) * wtAlpha;
            st->aLatFilt  += (aLatNow  - st->aLatFilt)  * wtAlpha;
            sumLong += aLongNow;
            sumLat  += aLatNow;
        }
    }

    st->aLong = sumLong / (float)substeps;
    st->aLat  = sumLat  / (float)substeps;
    st->speed = vehSqrt(st->vLong * st->vLong + st->vLat * st->vLat);

    vehUpdateSAT(st);
    vehStepSignals(st, in, dt);
    vehUpdateHaptics(st, in, dt);
}

/* -------------------------------------------------------------------------- */
/* Live mmCarSim sync & safe writeback adapter                                */
/* -------------------------------------------------------------------------- */

static float vehReadF(const Byte *p, int off) {
    return *(const float *)(p + off);
}
static int vehReadI(const Byte *p, int off) {
    return *(const int *)(p + off);
}
static const Byte *vehReadP(const Byte *p, int off) {
    return *(const Byte *const *)(p + off);
}
static void vehWriteF(Byte *p, int off, float v) {
    *(float *)(p + off) = v;
}
static void vehWriteI(Byte *p, int off, int v) {
    *(int *)(p + off) = v;
}

static int vehSimValid(const Byte *sim) {
    if (!sim) {
        return 0;
    }
    return (vehReadP(sim, VEH_OFF_TRANS_CARSIM) == sim &&
            vehReadP(sim, VEH_OFF_ENG_CARSIM) == sim);
}

/* Sync read-only telemetry from a live Open1560 mmCarSim into VehState,
 * auto-selecting the carpack profile, and run steering / SAT / damage /
 * turn-signal / haptics synthesis without overwriting world position.
 */
static void vehStepFromSim(VehState *st, const Byte *sim, const VehInput *in, float dt) {
    float forward[3], velWorld[3];
    float prevV[3];
    int i, curGear;
    float curDmg, maxDmg, maxDmgScaled, mass, maxRpm, maxHp, backBr, firstG;
    VehInput liveIn;

    if (!st || !vehSimValid(sim) || !in) {
        return;
    }
    dt = vehClamp(dt, 0.0f, 0.05f);
    liveIn = *in;

    if (sim != st->lastSimPtr) {
        const Byte *wBack = sim + VEH_OFF_WHEEL_BASE + VEH_OFF_WHEEL_STRIDE * VEH_WHL_BL;
        mass = vehReadF(sim, VEH_OFF_MASS);
        maxRpm = vehReadF(sim, VEH_OFF_ENG_MAXRPM);
        maxHp = vehReadF(sim, VEH_OFF_ENG_MAXHP);
        maxDmg = vehReadF(sim, VEH_OFF_MAX_DMG);
        backBr = vehReadF(wBack, VEH_OFF_WHL_BRAKE_RAT);
        firstG = vehReadF(sim, VEH_OFF_TRANS_GEARS + 8);
        vehInit(st, vehMatchCar(mass, maxRpm, vehReadI(sim, VEH_OFF_TRANS_MNUMG),
                                maxDmg, maxHp, backBr, firstG));
        st->lastSimPtr = sim;
        st->prevDamageRaw = vehReadF(sim, VEH_OFF_CUR_DMG);
        st->prevSimGear = vehReadI(sim, VEH_OFF_TRANS_CURGEAR);
    }

    for (i = 0; i < 3; i++) {
        forward[i] = -vehReadF(sim, VEH_OFF_ICS_M2 + 4 * i);
        velWorld[i] = vehReadF(sim, VEH_OFF_ICS_VEL + 4 * i);
    }
    prevV[0] = st->vLong;
    prevV[1] = st->vLat;
    prevV[2] = st->speed;
    vehFillBodyVel(forward, velWorld, vehReadF(sim, VEH_OFF_ICS_ANGVEL + 4),
                   &st->vLong, &st->vLat, &st->yawRate);
    st->speed = vehAbs(vehReadF(sim, VEH_OFF_SPEED));
    if (dt > 1.0e-4f) {
        st->aLong = (st->vLong - prevV[0]) / dt;
        st->aLat  = (st->vLat  - prevV[1]) / dt;
        st->aLongFilt += (st->aLong - st->aLongFilt) * vehClamp(dt / 0.08f, 0.0f, 1.0f);
        st->aLatFilt  += (st->aLat  - st->aLatFilt)  * vehClamp(dt / 0.08f, 0.0f, 1.0f);
    }

    liveIn.throttle = vehClamp(vehReadF(sim, VEH_OFF_ENG_THROTTLE), 0.0f, 1.0f);
    liveIn.brake = vehClamp(vehReadF(sim, VEH_OFF_BRAKES), 0.0f, 1.0f);
    liveIn.handbrake = vehClamp(vehReadF(sim, VEH_OFF_HANDBRAKE), 0.0f, 1.0f);
    st->rpm = vehReadF(sim, VEH_OFF_ENG_RPM);
    curGear = vehReadI(sim, VEH_OFF_TRANS_CURGEAR);
    if (curGear != st->prevSimGear) {
        vehTriggerShift(st, curGear, !vehReadI(sim, VEH_OFF_TRANS_AUTO));
        st->gear = curGear;
        st->pendingGear = -1;
        st->shiftTimer = 0.0f;
        st->prevSimGear = curGear;
    } else {
        st->gear = curGear;
    }

    /* Sample wheels */
    {
        float maxComp = liveIn.kerbCompressVel;
        float muEnv = vehEffectiveMu(&liveIn);
        for (i = 0; i < VEH_WHL_COUNT; i++) {
            const Byte *wh = sim + VEH_OFF_WHEEL_BASE + VEH_OFF_WHEEL_STRIDE * i;
            float tr = vehReadF(wh, VEH_OFF_WHL_TRAVEL);
            int og = vehReadI(wh, VEH_OFF_WHL_ONGROUND);
            float latS = vehReadF(wh, VEH_OFF_WHL_LAT_SLIP);
            float lngS = vehReadF(wh, VEH_OFF_WHL_LONG_SLIP);
            if (og && dt > 1.0e-4f) {
                float cv = vehAbs(tr - st->wheels[i].travel) / dt;
                if (cv > maxComp) maxComp = cv;
            }
            st->wheels[i].travel = tr;
            st->wheels[i].onGround = og;
            st->wheels[i].slipAngle = latS * st->spec->tireOptAlpha;
            st->wheels[i].slipRatio = lngS * st->spec->tireOptSlip;
            st->wheels[i].combinedSlip = vehSqrt(latS * latS + lngS * lngS);
            st->wheels[i].muEff = (i < 2 ? st->spec->tireMuFront : st->spec->tireMuRear) * muEnv;
            st->wheels[i].fy = -latS * st->wheels[i].muEff * st->wheels[i].loadN * 0.5f;
            st->wheels[i].absActive = (st->cfg.absEnabled && og && liveIn.brake > 0.05f &&
                                       st->speed > 2.5f && lngS < -1.1f) ? 1 : 0;
        }
        liveIn.kerbCompressVel = maxComp;
    }

    curDmg = vehReadF(sim, VEH_OFF_CUR_DMG);
    maxDmgScaled = vehReadF(sim, VEH_OFF_MAX_DMG_SCALED);
    if (curDmg > st->prevDamageRaw && maxDmgScaled > 0.0f && curDmg < maxDmgScaled) {
        float added = curDmg - st->prevDamageRaw;
        float dvEst = -(added / vehMax(st->spec->mass, 100.0f));
        vehRecordImpact(st, forward[0] * dvEst, 0.0f, forward[2] * dvEst, forward, added);
    }
    st->prevDamageRaw = curDmg;

    vehStepSteering(st, &liveIn, vehEffectiveMu(&liveIn), dt);
    vehUpdateSAT(st);
    vehStepSignals(st, &liveIn, dt);
    vehUpdateHaptics(st, &liveIn, dt);
}

/* Safe writeback adapter into Open1560 mmCarSim.
 * Only touches fields explicitly requested in `flags` after verifying
 * mmCarSim self-pointers. Safe to unit-test on a zeroed mock buffer.
 *
 * Documented safe offsets:
 *   VEH_APPLY_STEERING   -> mmCarSim+6156 (Steering, + = right, - = left)
 *   VEH_APPLY_BRAKES     -> mmCarSim+6148 (Brakes, 0..1)
 *   VEH_APPLY_DAMAGE     -> mmCarSim+6272 (CurrentDamage, guarded by EnableDamage +6238)
 *   VEH_APPLY_HORN       -> mmCarSim+7948 (HornPlaying; audio requires PlayHorn/StopHorn)
 *   VEH_APPLY_WHEEL_BIAS -> mmWheel+160   (BrakeRatio per wheel, scaled 0..1)
 *   VEH_APPLY_GRIP_FIX   -> mmCarSim+8060/+8064 (BrakeFront/BackFricMultiplier = 0.92/0.88)
 */
static int vehApplyToSim(Byte *sim, const VehState *st, int flags) {
    int wrote = 0;
    if (!st || !vehSimValid(sim)) {
        return 0;
    }
    if (flags & VEH_APPLY_STEERING) {
        vehWriteF(sim, VEH_OFF_STEERING, vehClamp(st->simSteerCmd, -1.0f, 1.0f));
        wrote |= VEH_APPLY_STEERING;
    }
    if (flags & VEH_APPLY_BRAKES) {
        float eff = 0.0f;
        if (st->wheels[VEH_WHL_FL].brakeTorque > 0.0f || st->wheels[VEH_WHL_FR].brakeTorque > 0.0f) {
            eff = (st->wheels[VEH_WHL_FL].brakeTorque + st->wheels[VEH_WHL_FR].brakeTorque) /
                  vehMax(st->spec->brakeTorqueMax * st->spec->brakeBiasFront, 1.0f);
        }
        vehWriteF(sim, VEH_OFF_BRAKES, vehClamp(eff, 0.0f, 1.0f));
        wrote |= VEH_APPLY_BRAKES;
    }
    if (flags & VEH_APPLY_DAMAGE) {
        short enabled = *(const short *)(sim + VEH_OFF_ENABLE_DMG);
        float maxScaled = vehReadF(sim, VEH_OFF_MAX_DMG_SCALED);
        if (enabled && maxScaled > 0.0f) {
            vehWriteF(sim, VEH_OFF_CUR_DMG, vehClamp(st->dmg.total * maxScaled, 0.0f, maxScaled));
            wrote |= VEH_APPLY_DAMAGE;
        }
    }
    if (flags & VEH_APPLY_HORN) {
        vehWriteI(sim, VEH_OFF_HORN_PLAYING, st->sig.hornActive ? 1 : 0);
        wrote |= VEH_APPLY_HORN;
    }
    if (flags & VEH_APPLY_WHEEL_BIAS) {
        float biasF = vehClamp(st->spec->brakeBiasFront + st->dmg.brakeBalanceShift, 0.45f, 0.80f);
        float eff = st->dmg.brakeEfficiency;
        int i;
        for (i = 0; i < VEH_WHL_COUNT; i++) {
            Byte *wh = sim + VEH_OFF_WHEEL_BASE + VEH_OFF_WHEEL_STRIDE * i;
            float r = (i < 2 ? biasF : (1.0f - biasF)) * 1.45f * eff;
            vehWriteF(wh, VEH_OFF_WHL_BRAKE_RAT, vehClamp(r, 0.1f, 1.0f));
        }
        wrote |= VEH_APPLY_WHEEL_BIAS;
    }
    if (flags & VEH_APPLY_GRIP_FIX) {
        /* Stock VPBUG drops BrakeFront/BackFricMultiplier to 0.2 under braking. */
        vehWriteF(sim, VEH_OFF_BRK_FRIC_F, 0.92f);
        vehWriteF(sim, VEH_OFF_BRK_FRIC_R, 0.88f);
        wrote |= VEH_APPLY_GRIP_FIX;
    }
    return wrote;
}

#endif /* VEHICLE_H */
