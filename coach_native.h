#ifndef COACH_NATIVE_H
#define COACH_NATIVE_H
/*
 * coach_native.h — Context-aware native Driving Instructor tip & lamp selector.
 *
 * Freestanding 32-bit-friendly C: no libc, no malloc, no math.h.
 * Uses driving.h typedefs/helpers when compiled into SDL3.dll; compiles
 * standalone with `gcc -O2 -Wall -Wextra -DCOACH_HOST_TEST` on Linux x86_64.
 *
 * Tip indices match build/native_tips.h (680x52 rows, 24 total):
 *   0..9   Menu guide (same IDs as legacy coach.h)
 *  10..23  Driving instructor prompts (no orb, native lamp bay)
 */

#define COACH_TIP_COUNT       24
#define COACH_LAMP_TURN_L     (1u << 0)
#define COACH_LAMP_LOW_BEAM   (1u << 1)
#define COACH_LAMP_HIGH_BEAM  (1u << 2)
#define COACH_LAMP_BRAKE      (1u << 3)
#define COACH_LAMP_ABS        (1u << 4)
#define COACH_LAMP_SHIFT_UP   (1u << 5)
#define COACH_LAMP_REVERSE    (1u << 6)
#define COACH_LAMP_NEUTRAL    (1u << 7)
#define COACH_LAMP_STALL      (1u << 8)
#define COACH_LAMP_TURN_R     (1u << 9)
#define COACH_LAMP_HANDBRAKE  (1u << 10)
#define COACH_LAMP_HAZARD     (1u << 11)

typedef struct {
    int   sidebar;        /* 1 while in frontend menu */
    int   menuId;         /* 0..9 frontend menu screen id */
    int   inCar;          /* 1 when player mmCarSim is valid */
    int   gear;           /* 0=R, 1=N, 2+=forward */
    int   isAuto;         /* 1 automatic gearbox, 0 manual */
    int   numManualGears; /* forward+R+N array count (mmTrans::ManualNumGears) */
    int   weather;        /* MMSTATE.Weather (2 = Rain) */
    int   timeOfDay;      /* MMSTATE.TimeOfDay (3 = Night) */
    int   lightsOn;       /* 1 if low or high beam active */
    int   highBeam;       /* 1 if high beam active */
    int   turnLeft;       /* 1 if left blinker commanded */
    int   turnRight;      /* 1 if right blinker commanded */
    int   hazard;         /* 1 if hazard flashers active */
    int   stalled;        /* 1 if engine stall detected (or auto-inferred) */
    float speedMps;       /* absolute longitudinal speed, m/s */
    float rpm;            /* mmEngine::RPM */
    float redline;        /* mmEngine::MaxRPM */
    float throttle;       /* 0..1 */
    float brake;          /* 0..1 */
    float handbrake;      /* 0..1 */
    float steerCmd;       /* normalized steering -1..+1 (+ = left) */
    float absLevel;       /* 0..1 active ABS modulation */
    float damageFrac;     /* 0..1 CurrentDamage / MaxDamageScaled */
    U     elapsedMs;      /* ms since entering race */
} CoachInput;

typedef struct {
    int   activeTip;
    int   activePrio;
    U     activeSince;
    U     activeHold;
    int   shiftLatch;
    int   dmgWarnStage;      /* 0=<.30, 1=>=.30, 2=>=.55, 3=>=.80 */
    U     lastShown[COACH_TIP_COUNT];
    Byte  seen[COACH_TIP_COUNT];
    float lastDamageFrac;
    int   initialized;
} CoachState;

static float coachAbsF(float v) { return v < 0.0f ? -v : v; }

static void coachReset(CoachState *st) {
    int i;
    if (!st) return;
    st->activeTip = -1;
    st->activePrio = 0;
    st->activeSince = 0;
    st->activeHold = 0;
    st->shiftLatch = 0;
    st->dmgWarnStage = 0;
    st->lastDamageFrac = 0.0f;
    st->initialized = 1;
    for (i = 0; i < COACH_TIP_COUNT; ++i) {
        st->lastShown[i] = 0;
        st->seen[i] = 0;
    }
}

static int coachCanShow(const CoachState *st, int tip, U nowMs, U cooldownMs) {
    if (tip < 0 || tip >= COACH_TIP_COUNT) return 0;
    if (!st->seen[tip]) return 1;
    return (U)(nowMs - st->lastShown[tip]) >= cooldownMs;
}

static int coachCommit(CoachState *st, int tip, int prio, U holdMs, U nowMs) {
    st->activeTip = tip;
    st->activePrio = prio;
    st->activeSince = nowMs;
    st->activeHold = holdMs;
    if (tip >= 0 && tip < COACH_TIP_COUNT) {
        st->lastShown[tip] = nowMs;
        st->seen[tip] = 1;
    }
    return tip;
}

static int coachIsStalled(const CoachInput *in) {
    if (in->stalled) return 1;
    if (!in->isAuto && in->gear >= 2 && in->rpm > 1.0f && in->rpm < 340.0f &&
        in->speedMps < 0.8f && in->throttle > 0.08f && in->elapsedMs > 2500u)
        return 1;
    return 0;
}

static int coachShiftUpActive(const CoachInput *in, CoachState *st) {
    if (in->isAuto || in->redline <= 100.0f || in->gear < 2) {
        st->shiftLatch = 0;
        return 0;
    }
    if (in->gear >= in->numManualGears - 1 && in->numManualGears >= 3) {
        st->shiftLatch = 0;
        return 0;
    }
    if (in->rpm >= 0.87f * in->redline && in->speedMps > 2.5f)
        st->shiftLatch = 1;
    else if (in->rpm <= 0.78f * in->redline)
        st->shiftLatch = 0;
    return st->shiftLatch;
}

/*
 * Context-aware selector. Returns tip index 0..23, or -1 to hide strip.
 * Guarantees no flicker/spam via priority tiers, min hold time, and per-tip
 * cooldowns.
 */
static int coachSelectNative(const CoachInput *in, CoachState *st, U nowMs) {
    int wet, dark, shiftNow, stalled, candTip, candPrio;
    U candHold, activeAge;
    float absSteer, dmgDelta;

    if (!in || !st) return -1;
    if (!st->initialized) coachReset(st);

    if (in->sidebar) {
        return (in->menuId >= 1 && in->menuId <= 9) ? in->menuId : 0;
    }
    if (!in->inCar) {
        st->activeTip = -1;
        st->activePrio = 0;
        return -1;
    }

    wet = (in->weather == 2);
    dark = (in->timeOfDay == 3);
    absSteer = coachAbsF(in->steerCmd);
    stalled = coachIsStalled(in);
    shiftNow = coachShiftUpActive(in, st);
    dmgDelta = in->damageFrac - st->lastDamageFrac;
    st->lastDamageFrac = in->damageFrac;

    /* Track discrete damage milestones so damage tip fires once per jump. */
    candTip = -1;
    candPrio = 0;
    candHold = 3600u;

    /* --- Tier 3: Immediate mechanical / safety alerts --- */
    if (stalled) {
        candTip = 17; candPrio = 3; candHold = 2600u;
    } else if (in->gear == 0) {
        candTip = 12; candPrio = 3; candHold = 2000u;
    } else if (in->gear == 1) {
        candTip = 13; candPrio = 3; candHold = 2000u;
    } else if (in->handbrake > 0.10f && in->throttle > 0.15f && in->speedMps < 1.5f) {
        candTip = 19; candPrio = 3; candHold = 2800u;
    } else if (in->absLevel > 0.25f && in->speedMps > 4.0f &&
               coachCanShow(st, 20, nowMs, 9000u)) {
        candTip = 20; candPrio = 3; candHold = 2800u;
    } else if (shiftNow && coachCanShow(st, 11, nowMs, 4500u)) {
        candTip = 11; candPrio = 3; candHold = 2400u;
    }

    /* --- Tier 2: Dynamic driving-school coaching --- */
    if (candTip < 0) {
        int stage = (in->damageFrac >= 0.80f) ? 3 :
                    (in->damageFrac >= 0.55f) ? 2 :
                    (in->damageFrac >= 0.30f) ? 1 : 0;
        if ((stage > st->dmgWarnStage || dmgDelta > 0.06f) &&
            coachCanShow(st, 23, nowMs, 14000u)) {
            st->dmgWarnStage = stage;
            candTip = 23; candPrio = 2; candHold = 4200u;
        } else if (stage < st->dmgWarnStage) {
            st->dmgWarnStage = stage;
        }
    }
    if (candTip < 0 && (dark || wet) && !in->lightsOn &&
        coachCanShow(st, 21, nowMs, 26000u)) {
        candTip = 21; candPrio = 2; candHold = 4200u;
    }
    if (candTip < 0 && absSteer > 0.72f && in->speedMps > 18.0f &&
        coachCanShow(st, 22, nowMs, 16000u)) {
        candTip = 22; candPrio = 2; candHold = 3600u;
    }
    if (candTip < 0 && absSteer > 0.35f && in->speedMps > 4.0f && in->speedMps < 26.0f &&
        !in->turnLeft && !in->turnRight && !in->hazard &&
        coachCanShow(st, 18, nowMs, 20000u)) {
        candTip = 18; candPrio = 2; candHold = 3800u;
    }
    if (candTip < 0 && in->brake > 0.28f && absSteer > 0.22f && in->speedMps > 8.5f &&
        coachCanShow(st, 14, nowMs, 18000u)) {
        candTip = 14; candPrio = 2; candHold = 4000u;
    }

    /* --- Tier 1: Launch / orientation sequence (once per race, non-spammy) --- */
    if (candTip < 0 && in->elapsedMs < 6500u && in->speedMps < 1.5f &&
        coachCanShow(st, 10, nowMs, 30000u)) {
        candTip = 10; candPrio = 1; candHold = 4200u;
    } else if (candTip < 0 && wet && in->elapsedMs >= 5000u && in->elapsedMs < 13000u &&
               coachCanShow(st, 15, nowMs, 35000u)) {
        candTip = 15; candPrio = 1; candHold = 4800u;
    } else if (candTip < 0 && !wet && in->elapsedMs >= 5000u && in->elapsedMs < 12000u &&
               in->speedMps >= 2.0f && coachCanShow(st, 16, nowMs, 40000u)) {
        candTip = 16; candPrio = 1; candHold = 4500u;
    } else if (candTip < 0 && in->elapsedMs >= 12500u && in->elapsedMs < 18500u &&
               coachCanShow(st, 14, nowMs, 45000u)) {
        candTip = 14; candPrio = 1; candHold = 4400u;
    }

    activeAge = (st->activeTip >= 0) ? (U)(nowMs - st->activeSince) : 0u;

    /* Hold active tip cleanly so it never flickers frame-to-frame. */
    if (st->activeTip >= 0) {
        int stillCondition = 0;
        if (st->activeTip == 12 && in->gear == 0) stillCondition = 1;
        else if (st->activeTip == 13 && in->gear == 1) stillCondition = 1;
        else if (st->activeTip == 17 && stalled) stillCondition = 1;
        else if (st->activeTip == 19 && in->handbrake > 0.10f && in->throttle > 0.15f)
            stillCondition = 1;

        if (candTip == st->activeTip) {
            if (stillCondition) st->activeSince = nowMs;
            return st->activeTip;
        }
        if (candTip >= 0 && candPrio > st->activePrio) {
            return coachCommit(st, candTip, candPrio, candHold, nowMs);
        }
        if (activeAge < st->activeHold || stillCondition) {
            return st->activeTip;
        }
    }

    if (candTip >= 0) {
        return coachCommit(st, candTip, candPrio, candHold, nowMs);
    }
    st->activeTip = -1;
    st->activePrio = 0;
    return -1;
}

/*
 * Computes the compact 12-bit lamp mask for native_tips bay & effect_next.glsl
 * (exact as IEEE-754 float32 integer inside uHudDrive.z).
 */
static U coachLampMask(const CoachInput *in, const CoachState *st, U nowMs) {
    U mask = 0u;
    int blink = ((nowMs / 360u) & 1u) != 0u;
    if (!in || !in->inCar) return 0u;
    if (in->hazard) {
        mask |= COACH_LAMP_HAZARD;
        if (blink) mask |= COACH_LAMP_TURN_L | COACH_LAMP_TURN_R;
    } else {
        if (in->turnLeft && blink)  mask |= COACH_LAMP_TURN_L;
        if (in->turnRight && blink) mask |= COACH_LAMP_TURN_R;
    }
    if (in->highBeam)      mask |= COACH_LAMP_HIGH_BEAM;
    else if (in->lightsOn) mask |= COACH_LAMP_LOW_BEAM;
    if (in->absLevel > 0.25f) mask |= COACH_LAMP_ABS;
    else if (in->brake > 0.12f) mask |= COACH_LAMP_BRAKE;
    if (in->handbrake > 0.10f) mask |= COACH_LAMP_HANDBRAKE;
    if (st && st->shiftLatch)  mask |= COACH_LAMP_SHIFT_UP;
    if (in->gear == 0)         mask |= COACH_LAMP_REVERSE;
    else if (in->gear == 1)    mask |= COACH_LAMP_NEUTRAL;
    if (coachIsStalled(in))    mask |= COACH_LAMP_STALL;
    return mask;
}

#ifndef COACH_HOST_TEST
/*
 * DLL drop-in state & wrapper (compatible with driving.h globals).
 * Optional external fields (turn signals, lights, ABS, stall) default cleanly
 * until the lead wires signals.h / suspension.h exports into coachExt.
 */
static CoachState coachState;
static Byte *coachLastSim;
static U coachLastLamps;
static struct {
    int   lightsOn;
    int   highBeam;
    int   turnLeft;
    int   turnRight;
    int   hazard;
    int   stalled;
    float absLevel;
} coachExt;

static int adviceNative(int sidebar) {
    CoachInput in;
    U now = (U)SDL_GetTicks();
    Byte *b;
    int i;
    for (i = 0; i < (int)sizeof(in); ++i) ((Byte *)&in)[i] = 0;
    in.sidebar = sidebar;
    if (sidebar) {
        b = GetModuleHandleA(0);
        if (!b || I(b, I(b, 60) + 8) != 0x69e5f91d) return 0;
        Byte *manager = PTR(b, 0x2d4388);
        in.menuId = manager ? I(manager, 296) : 0;
        coachLastLamps = 0u;
        coachLastSim = 0;
        return coachSelectNative(&in, &coachState, now);
    }
    if (!lastSim) {
        coachLastSim = 0;
        coachLastLamps = 0u;
        return -1;
    }
    if (lastSim != coachLastSim) {
        coachLastSim = lastSim;
        coachReset(&coachState);
    }
    in.inCar = 1;
    in.gear = gear;
    in.isAuto = I(lastSim, 5920);
    in.numManualGears = I(lastSim, 6068);
    in.weather = image ? I(image, 0x2d4858 + 100) : 0;
    in.timeOfDay = image ? I(image, 0x2d4858 + 104) : 0;
    in.lightsOn = coachExt.lightsOn;
    in.highBeam = coachExt.highBeam;
    in.turnLeft = coachExt.turnLeft;
    in.turnRight = coachExt.turnRight;
    in.hazard = coachExt.hazard;
    in.stalled = coachExt.stalled;
    in.speedMps = previousSpeed;
    in.rpm = F(lastSim, 5864);
    in.redline = F(lastSim, 5800);
    in.throttle = F(lastSim, 5852);
    in.brake = F(lastSim, 6148);
    in.handbrake = F(lastSim, 6152);
    in.steerCmd = F(lastSim, 6156);
    in.absLevel = coachExt.absLevel;
    {
        float lim = F(lastSim, 6292);
        in.damageFrac = (lim > 1.0f) ? (F(lastSim, 6272) / lim) : 0.0f;
    }
    in.elapsedMs = (U)(now - entered);
    int tip = coachSelectNative(&in, &coachState, now);
    coachLastLamps = coachLampMask(&in, &coachState, now);
    return tip;
}
#endif /* !COACH_HOST_TEST */

#endif /* COACH_NATIVE_H */
