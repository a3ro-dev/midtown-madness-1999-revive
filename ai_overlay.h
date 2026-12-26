#ifndef AI_OVERLAY_H
#define AI_OVERLAY_H

// Freestanding 32-bit-friendly NPC driving overlay controller for
// Midtown Madness Remix (Open1560 build 104).
//
// Design:
//   - Hard real-time lateral (hybrid Stanley + pure pursuit + yaw damping) and
//     longitudinal (IDM car-following + kinematic light/stop-line/corner braking)
//     control lives here in C. External decision models (npc.py / D3) only
//     supply bounded soft tactical biases (AioTactics) and can NEVER override
//     red-light stops, occupied-lane checks, or collision avoidance.
//   - No libc includes, no malloc, no math.h when compiled for the game DLL.
//     All symbols use the `aio` prefix to avoid colliding with driving.h or
//     vehicle.h helpers.
//   - Coordinate & sign conventions (VERIFIED against Open1560 aiGoalFollowWayPts
//     0x55e820/source and /tmp/opencode/user-play-1.json, 11/11 turning samples):
//       * World up      = +Y = (0, 1, 0)
//       * Forward axis  = e_f = -ICS.World.m2  (XZ unit vector (fx, fz))
//       * Right axis    = e_r = cross(e_f, up) = (-fz, fx)   (matches m0)
//       * Left axis     = e_l = -e_r           = ( fz, -fx)
//       * mmCarSim::Steering > 0  => RIGHT turn (ICS.AngularVelocity.y < 0)
//       * mmCarSim::Steering < 0  => LEFT turn  (ICS.AngularVelocity.y > 0)
//       * aiVehicleInstance::Indicators: 0=off, 1=left, 2=right, 3=hazard
//         (verified from aiVehicleInstance::Draw 0x44bad0 & ChangeLanes 0x45877f)

#ifdef AI_OVERLAY_HOST_TEST
#ifndef AI_OVERLAY_TYPES_DEFINED
#define AI_OVERLAY_TYPES_DEFINED
typedef unsigned char Byte;
typedef unsigned int U;
#endif
#endif

// Operating mode for an NPC vehicle.
#define AIO_MODE_TRAFFIC 0
#define AIO_MODE_RACE 1
#define AIO_MODE_POLICE 2

// Signal / stop-line type ahead of the vehicle.
#define AIO_LIGHT_NONE 0
#define AIO_LIGHT_GREEN 1
#define AIO_LIGHT_YELLOW 2
#define AIO_LIGHT_RED 3
#define AIO_LIGHT_STOP_SIGN 4
#define AIO_LIGHT_CROSSWALK 5

// Indicator bits matching aiVehicleInstance::Indicators (+0x1E).
#define AIO_IND_OFF 0
#define AIO_IND_LEFT 1
#define AIO_IND_RIGHT 2
#define AIO_IND_HAZARD 3

// Output reason bitmask for logging/telemetry/debugging.
#define AIO_REASON_CRUISE (1u << 0)
#define AIO_REASON_FOLLOW (1u << 1)
#define AIO_REASON_STOP_LIGHT (1u << 2)
#define AIO_REASON_STOP_SIGN (1u << 3)
#define AIO_REASON_CROSSWALK (1u << 4)
#define AIO_REASON_CORNER_BRAKE (1u << 5)
#define AIO_REASON_OVERTAKE (1u << 6)
#define AIO_REASON_DEFEND (1u << 7)
#define AIO_REASON_YIELD_PLAYER (1u << 8)
#define AIO_REASON_EMERGENCY (1u << 9)
#define AIO_REASON_MISTAKE (1u << 10)
#define AIO_REASON_INCIDENT_HOLD (1u << 11)

// --- Freestanding math helpers (no libm / libc) ----------------------------

static float aioAbs(float x) { return x < 0.0f ? -x : x; }
static float aioMin(float a, float b) { return a < b ? a : b; }
static float aioMax(float a, float b) { return a > b ? a : b; }
static float aioClamp(float x, float lo, float hi) {
  return x < lo ? lo : (x > hi ? hi : x);
}

static float aioSqrt(float x) {
  if (x <= 0.0f)
    return 0.0f;
  // Seed using rough IEEE-754 float halving, then 4 Newton steps (full float accuracy).
  union {
    float f;
    unsigned int i;
  } u;
  u.f = x;
  u.i = (u.i >> 1) + 0x1fc00000u;
  float r = u.f;
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  r = 0.5f * (r + x / r);
  return r;
}

static float aioAtan(float z) {
  // Minimax rational approximation, max error < 1.5e-4 rad on [-1, 1].
  float az = aioAbs(z);
  int inv = az > 1.0f;
  if (inv)
    az = 1.0f / az;
  float z2 = az * az;
  float y = az * (0.9998660f + z2 * (-0.3302995f + z2 * (0.1801410f +
            z2 * (-0.0851330f + z2 * 0.0208351f))));
  if (inv)
    y = 1.5707963f - y;
  return z < 0.0f ? -y : y;
}

static float aioAtan2(float y, float x) {
  if (x > 0.0f)
    return aioAtan(y / x);
  if (x < 0.0f) {
    if (y >= 0.0f)
      return aioAtan(y / x) + 3.14159265f;
    return aioAtan(y / x) - 3.14159265f;
  }
  if (y > 0.0f)
    return 1.5707963f;
  if (y < 0.0f)
    return -1.5707963f;
  return 0.0f;
}

static float aioWrapPi(float a) {
  const float pi = 3.14159265f;
  const float twopi = 6.28318530f;
  while (a > pi)
    a -= twopi;
  while (a < -pi)
    a += twopi;
  return a;
}

static float aioRand01(unsigned int *state) {
  unsigned int x = *state;
  if (x == 0u)
    x = 0x6d2b79f5u;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return (float)(x & 0x00ffffffu) * (1.0f / 16777216.0f);
}

// --- Data structures -------------------------------------------------------

typedef struct {
  float x, z;
  float fx, fz;    // unit forward axis in XZ (-ICS.World.m2 normalized)
  float speed;     // longitudinal forward speed (m/s, >= 0 when driving forward)
  float yawRate;   // ICS.AngularVelocity.y (rad/s; < 0 = turning right)
  float halfLen;   // vehicle half-length (m), e.g. 2.2
  float halfWidth; // vehicle half-width (m), e.g. 0.95
} AioPose;

typedef struct {
  float x, z;
  float speedLimit; // target speed (m/s) along this segment (<=0 => use default)
  float curvature;  // signed curvature (1/m; + = bends right, - = bends left)
  float roadHalfW;  // drivable half-width on this side of centerline (m)
  float laneOffset; // nominal lane center offset (+ = right of centerline, m)
} AioPathPt;

typedef struct {
  float x, z;
  float vx, vz;
  float halfLen;
  float halfWidth;
  int isPlayer;
  int isAmbient;
  int isStopped;
} AioObstacle;

typedef struct {
  int state;           // AIO_LIGHT_*
  float distToStop;    // longitudinal distance to stop line / crosswalk (m)
  float crosswalkBusy; // 1.0 if pedestrian/car occupies crosswalk, else 0.0
} AioLightState;

typedef struct {
  float aggression;    // 0..1 (0=cautious, 0.5=normal, 1=assertive)
  float courtesy;      // 0..1 (0=stubborn, 1=polite/yields easily)
  float speedScale;    // multiplier on speed limit / base pace (0.6..1.2)
  float overtakeBias;  // -1..1 (prefer left <0, neutral 0, right >0)
  float defendBias;    // 0..1 (race: move inside when rival closes behind)
  float yellowCommit;  // 0..1 (higher = slightly more likely to clear tight yellow)
  float skill;         // 0..1 (race: corner precision & mistake suppression)
  float mistakeRate;   // expected mistakes per minute (0..6, scaled by 1-skill)
  int lanePref;        // -1=left, 0=auto, +1=right
  int yieldToPlayer;   // 1=softly yield/pull right if player approaches fast
  int emergencyStop;   // 1=hazard stop (incident ahead / blocked road)
  int noRubberBand;    // 1=strictly forbid artificial catch-up boost
} AioTactics;

typedef struct {
  unsigned int rng;
  int initialized;
  float laneOffsetNow;    // smoothed current lateral offset from polyline (+ = right)
  float targetLaneOffset; // current chosen lane offset (+ = right)
  float laneHoldTimer;    // seconds before another lane change is allowed
  float stopHoldTimer;    // seconds held at a stop sign
  float yieldTimer;       // seconds remaining to hold yield
  float overtakeTimer;    // seconds committed to an overtake lane
  float mistakeTimer;     // seconds remaining in active mistake
  float mistakeSteer;     // transient steering error (rad-normalized)
  float mistakeBrake;     // transient brake/lift error (0..1)
  float lastSteer;        // rate-limited previous steering output
  float lastTargetSpeed;  // smoothed target speed (m/s)
  int turnSignal;         // AIO_IND_*
  int turnCommitted;      // 1 once committed through a yellow/intersection
  // Snapshot for clean override/restore in DLL hooks.
  int overrideActive;
  float savedSteer;
  float savedThrottle;
  float savedBrakes;
  float savedCurSpeed;
  int savedIndicators;
} AioNpcState;

typedef struct {
  float steering;       // -1..1 (+ = right, matches mmCarSim::Steering)
  float throttle;       // 0..1
  float brakes;         // 0..1
  float targetSpeed;    // desired speed (m/s) for ambient spline vehicles
  float desiredAccel;   // IDM / kinematic longitudinal acceleration (m/s^2)
  float lateralError;   // signed cross-track error (+ = right of target lane)
  float headingError;   // signed heading error (+ = target is right of nose)
  float desiredLaneOff; // target lateral offset from polyline (+ = right)
  float leadGap;        // bumper-to-bumper gap to governing lead obstacle (m)
  int indicators;       // AIO_IND_* (compatible with aiVehicleInstance::Indicators)
  int segIndex;         // closest polyline segment index
  int overtaking;       // 1 if actively passing
  int defending;        // 1 if actively holding inside line
  int yielding;         // 1 if yielding to player
  unsigned int reason;  // AIO_REASON_* bitmask
} AioCmd;

typedef struct {
  int mode;             // AIO_MODE_*
  float wheelbase;      // effective wheelbase (m), e.g. 2.6
  float steerGain;      // scaling from wheel angle (rad) to [-1,1] Steering
  float maxSpeed;       // hard physical cap for this vehicle (m/s)
  float defaultLimit;   // fallback speed limit if path point has <=0 (m/s)
  float maxAccel;       // IDM a (m/s^2)
  float comfortDecel;   // IDM b (m/s^2)
  float maxDecel;       // emergency braking cap (m/s^2)
  float minGap;         // IDM s0 standstill bumper gap (m)
  float timeHeadway;    // IDM T (s)
  float laneWidth;      // standard lane width (m), e.g. 3.5
  float lookaheadBase;  // pure-pursuit base lookahead (m)
  float lookaheadGain;  // pure-pursuit speed gain (s)
  float stanleyGain;    // Stanley cross-track gain k
  float yawDampGain;    // yaw-rate damping gain
  float maxLatAccel;    // comfortable/tire cornering limit (m/s^2)
  float steerRateLimit; // max |dSteering/dt| (units/s)
} AioParams;

// --- Default presets -------------------------------------------------------

static void aioDefaultTactics(AioTactics *t, int mode) {
  t->aggression = (mode == AIO_MODE_RACE) ? 0.65f : 0.35f;
  t->courtesy = (mode == AIO_MODE_RACE) ? 0.15f : 0.70f;
  t->speedScale = 1.0f;
  t->overtakeBias = 0.0f;
  t->defendBias = (mode == AIO_MODE_RACE) ? 0.45f : 0.0f;
  t->yellowCommit = (mode == AIO_MODE_RACE) ? 0.80f : 0.30f;
  t->skill = 0.70f;
  t->mistakeRate = (mode == AIO_MODE_RACE) ? 1.0f : 0.2f;
  t->lanePref = (mode == AIO_MODE_TRAFFIC) ? 1 : 0;
  t->yieldToPlayer = (mode == AIO_MODE_TRAFFIC) ? 1 : 0;
  t->emergencyStop = 0;
  t->noRubberBand = 1;
}

static void aioDefaultParams(AioParams *p, int mode) {
  p->mode = mode;
  p->wheelbase = 2.65f;
  p->steerGain = 1.85f;
  p->laneWidth = 3.5f;
  p->steerRateLimit = (mode == AIO_MODE_RACE) ? 4.5f : 2.6f;
  if (mode == AIO_MODE_RACE) {
    p->maxSpeed = 62.0f;
    p->defaultLimit = 52.0f;
    p->maxAccel = 5.6f;
    p->comfortDecel = 6.0f;
    p->maxDecel = 10.5f;
    p->minGap = 3.2f;
    p->timeHeadway = 0.55f;
    p->lookaheadBase = 6.5f;
    p->lookaheadGain = 0.52f;
    p->stanleyGain = 0.90f;
    p->yawDampGain = 0.14f;
    p->maxLatAccel = 9.5f;
  } else {
    p->maxSpeed = 36.0f;
    p->defaultLimit = 13.9f; // ~50 km/h urban
    p->maxAccel = 2.3f;
    p->comfortDecel = 3.0f;
    p->maxDecel = 8.0f;
    p->minGap = 3.5f;
    p->timeHeadway = 1.45f;
    p->lookaheadBase = 5.0f;
    p->lookaheadGain = 0.45f;
    p->stanleyGain = 1.15f;
    p->yawDampGain = 0.18f;
    p->maxLatAccel = 4.2f;
  }
}

static void aioInitState(AioNpcState *st, unsigned int seed) {
  st->rng = seed ? seed : 0x12345679u;
  st->initialized = 1;
  st->laneOffsetNow = 0.0f;
  st->targetLaneOffset = 0.0f;
  st->laneHoldTimer = 0.0f;
  st->stopHoldTimer = 0.0f;
  st->yieldTimer = 0.0f;
  st->overtakeTimer = 0.0f;
  st->mistakeTimer = 0.0f;
  st->mistakeSteer = 0.0f;
  st->mistakeBrake = 0.0f;
  st->lastSteer = 0.0f;
  st->lastTargetSpeed = 0.0f;
  st->turnSignal = AIO_IND_OFF;
  st->turnCommitted = 0;
  st->overrideActive = 0;
  st->savedSteer = 0.0f;
  st->savedThrottle = 0.0f;
  st->savedBrakes = 0.0f;
  st->savedCurSpeed = 0.0f;
  st->savedIndicators = 0;
}

// --- Core geometry & IDM helpers -------------------------------------------

static void aioProjectToPath(float px, float pz, const AioPathPt *pts, int n,
                             int *outSeg, float *outT, float *outLat,
                             float *outTx, float *outTz, float *outArcS) {
  int bestSeg = 0;
  float bestT = 0.0f;
  float bestD2 = 1e30f;
  float bestTx = 0.0f, bestTz = -1.0f;
  float bestLat = 0.0f;
  float accum = 0.0f, bestArc = 0.0f;

  for (int i = 0; i < n - 1; i++) {
    float ax = pts[i].x, az = pts[i].z;
    float dx = pts[i + 1].x - ax;
    float dz = pts[i + 1].z - az;
    float segLen2 = dx * dx + dz * dz;
    float segLen = segLen2 > 1e-6f ? aioSqrt(segLen2) : 0.0f;
    float t = 0.0f;
    if (segLen2 > 1e-6f) {
      t = aioClamp(((px - ax) * dx + (pz - az) * dz) / segLen2, 0.0f, 1.0f);
    }
    float qx = ax + dx * t;
    float qz = az + dz * t;
    float ex = px - qx, ez = pz - qz;
    float d2 = ex * ex + ez * ez;
    if (d2 < bestD2) {
      bestD2 = d2;
      bestSeg = i;
      bestT = t;
      bestArc = accum + segLen * t;
      if (segLen > 1e-4f) {
        bestTx = dx / segLen;
        bestTz = dz / segLen;
      }
      // Right vector = cross(tangent, up) = (-tz, tx).
      bestLat = ex * (-bestTz) + ez * bestTx;
    }
    accum += segLen;
  }
  *outSeg = bestSeg;
  *outT = bestT;
  *outLat = bestLat;
  *outTx = bestTx;
  *outTz = bestTz;
  *outArcS = bestArc;
}

static void aioSampleAtArc(const AioPathPt *pts, int n, int startSeg,
                           float startT, float distAhead, float laneOff,
                           float *outX, float *outZ, float *outTx,
                           float *outTz, float *outCurv, float *outLim) {
  float rem = aioMax(0.0f, distAhead);
  int i = startSeg;
  float t = startT;
  while (i < n - 1) {
    float dx = pts[i + 1].x - pts[i].x;
    float dz = pts[i + 1].z - pts[i].z;
    float segLen = aioSqrt(dx * dx + dz * dz);
    float left = segLen * (1.0f - t);
    if (segLen > 1e-4f && rem <= left) {
      float frac = t + rem / segLen;
      float tx = dx / segLen, tz = dz / segLen;
      float rx = -tz, rz = tx;
      *outX = pts[i].x + dx * frac + rx * laneOff;
      *outZ = pts[i].z + dz * frac + rz * laneOff;
      *outTx = tx;
      *outTz = tz;
      *outCurv = pts[i].curvature + (pts[i + 1].curvature - pts[i].curvature) * frac;
      *outLim = pts[i].speedLimit + (pts[i + 1].speedLimit - pts[i].speedLimit) * frac;
      return;
    }
    rem -= left;
    t = 0.0f;
    i++;
  }
  // Past end of polyline: clamp to final point using final segment tangent.
  int last = n - 1;
  int prev = n > 1 ? n - 2 : 0;
  float dx = pts[last].x - pts[prev].x;
  float dz = pts[last].z - pts[prev].z;
  float len = aioSqrt(dx * dx + dz * dz);
  float tx = len > 1e-4f ? dx / len : 0.0f;
  float tz = len > 1e-4f ? dz / len : -1.0f;
  *outX = pts[last].x + (-tz) * laneOff;
  *outZ = pts[last].z + tx * laneOff;
  *outTx = tx;
  *outTz = tz;
  *outCurv = pts[last].curvature;
  *outLim = pts[last].speedLimit;
}

// Compute IDM longitudinal acceleration (m/s^2).
// leadGap < 0 means free road (no lead vehicle).
static float aioIdmAccel(float v, float v0, float leadGap, float leadSpeed,
                         float aMax, float bComf, float s0, float T) {
  v = aioMax(0.0f, v);
  v0 = aioMax(0.1f, v0);
  // (v / v0)^4 smooth free-road term (standard IDM delta = 4).
  float r = v / v0;
  if (r > 3.0f)
    r = 3.0f;
  float r2 = r * r;
  float freeTerm = 1.0f - r2 * r2;
  float intTerm = 0.0f;
  if (leadGap >= 0.0f) {
    float dv = v - leadSpeed; // positive when closing on slower lead
    float denom = 2.0f * aioSqrt(aioMax(0.01f, aMax * bComf));
    float sStar = s0 + aioMax(0.0f, v * T + (v * dv) / denom);
    float g = aioMax(0.25f, leadGap);
    float ratio = sStar / g;
    if (ratio > 6.0f)
      ratio = 6.0f;
    intTerm = ratio * ratio;
  }
  return aMax * (freeTerm - intTerm);
}

// Check if a target lane offset is clear of obstacles within longitudinal window.
static int aioLaneClear(float egoS, float egoSpeed, float candLat,
                        float laneHalfW, const AioPathPt *pts, int nPts,
                        const AioObstacle *obs, int nObs, float backMargin,
                        float frontMargin) {
  for (int i = 0; i < nObs; i++) {
    int oSeg = 0;
    float oT = 0.0f, oLat = 0.0f, oTx = 0.0f, oTz = 0.0f, oS = 0.0f;
    aioProjectToPath(obs[i].x, obs[i].z, pts, nPts, &oSeg, &oT, &oLat, &oTx,
                     &oTz, &oS);
    float oWidth = obs[i].halfWidth > 0.2f ? obs[i].halfWidth : 0.95f;
    if (aioAbs(oLat - candLat) > laneHalfW + oWidth + 0.25f)
      continue;
    float relS = oS - egoS;
    float oSpeed = obs[i].vx * oTx + obs[i].vz * oTz;
    float closing = aioMax(0.0f, egoSpeed - oSpeed);
    float dynamicFront = frontMargin + closing * 1.4f;
    if (relS > -backMargin && relS < dynamicFront)
      return 0;
    // Also guard against fast-approaching vehicle from behind in target lane.
    float rearClosing = aioMax(0.0f, oSpeed - egoSpeed);
    if (relS <= 0.0f && -relS < backMargin + rearClosing * 1.5f)
      return 0;
  }
  return 1;
}

// Estimate signed segment curvature from geometry when caller leaves it zero.
static float aioGeomCurvature(const AioPathPt *pts, int n, int seg) {
  if (aioAbs(pts[seg].curvature) > 1e-5f)
    return pts[seg].curvature;
  if (seg <= 0 || seg >= n - 1)
    return 0.0f;
  float ax = pts[seg].x - pts[seg - 1].x;
  float az = pts[seg].z - pts[seg - 1].z;
  float bx = pts[seg + 1].x - pts[seg].x;
  float bz = pts[seg + 1].z - pts[seg].z;
  float la = aioSqrt(ax * ax + az * az);
  float lb = aioSqrt(bx * bx + bz * bz);
  if (la < 0.2f || lb < 0.2f)
    return 0.0f;
  ax /= la;
  az /= la;
  bx /= lb;
  bz /= lb;
  // Right vector of incoming tangent a is (-az, ax).
  float crossR = bx * (-az) + bz * ax;
  float dot = ax * bx + az * bz;
  float dAng = aioAtan2(crossR, dot);
  return dAng / (0.5f * (la + lb));
}

// --- Main per-NPC step -----------------------------------------------------

static void aioStep(const AioPose *ego, const AioPathPt *pts, int nPts,
                    const AioObstacle *obs, int nObs,
                    const AioLightState *light, const AioParams *params,
                    const AioTactics *tacticsIn, AioNpcState *st, float dt,
                    AioCmd *out) {
  if (!st->initialized)
    aioInitState(st, 0x9e3779b9u);
  dt = aioClamp(dt, 0.001f, 0.1f);

  AioTactics tac = *tacticsIn;
  // Enforce hard sanity bounds on external tactics (safety-critical defense).
  tac.aggression = aioClamp(tac.aggression, 0.0f, 1.0f);
  tac.courtesy = aioClamp(tac.courtesy, 0.0f, 1.0f);
  tac.speedScale = aioClamp(tac.speedScale, 0.55f, 1.25f);
  tac.overtakeBias = aioClamp(tac.overtakeBias, -1.0f, 1.0f);
  tac.defendBias = aioClamp(tac.defendBias, 0.0f, 1.0f);
  tac.yellowCommit = aioClamp(tac.yellowCommit, 0.0f, 1.0f);
  tac.skill = aioClamp(tac.skill, 0.0f, 1.0f);
  tac.mistakeRate = aioClamp(tac.mistakeRate, 0.0f, 6.0f);

  // Zero output
  out->steering = 0.0f;
  out->throttle = 0.0f;
  out->brakes = 0.0f;
  out->targetSpeed = 0.0f;
  out->desiredAccel = 0.0f;
  out->lateralError = 0.0f;
  out->headingError = 0.0f;
  out->desiredLaneOff = 0.0f;
  out->leadGap = -1.0f;
  out->indicators = AIO_IND_OFF;
  out->segIndex = 0;
  out->overtaking = 0;
  out->defending = 0;
  out->yielding = 0;
  out->reason = 0u;

  if (!pts || nPts < 2) {
    out->brakes = 0.8f;
    out->indicators = AIO_IND_HAZARD;
    out->reason = AIO_REASON_INCIDENT_HOLD;
    return;
  }

  // Normalize forward unit vector.
  float fLen = aioSqrt(ego->fx * ego->fx + ego->fz * ego->fz);
  float fx = fLen > 1e-4f ? ego->fx / fLen : 0.0f;
  float fz = fLen > 1e-4f ? ego->fz / fLen : -1.0f;
  float rx = -fz, rz = fx; // RIGHT unit vector
  float v = aioMax(0.0f, ego->speed);
  float egoHalfLen = ego->halfLen > 0.5f ? ego->halfLen : 2.2f;
  float egoHalfW = ego->halfWidth > 0.3f ? ego->halfWidth : 0.95f;

  // Timers
  st->laneHoldTimer = aioMax(0.0f, st->laneHoldTimer - dt);
  st->yieldTimer = aioMax(0.0f, st->yieldTimer - dt);
  st->overtakeTimer = aioMax(0.0f, st->overtakeTimer - dt);
  st->mistakeTimer = aioMax(0.0f, st->mistakeTimer - dt);

  // Project ego onto path.
  int seg = 0;
  float segT = 0.0f, egoLat = 0.0f, tx = 0.0f, tz = -1.0f, egoS = 0.0f;
  aioProjectToPath(ego->x, ego->z, pts, nPts, &seg, &segT, &egoLat, &tx, &tz,
                   &egoS);
  out->segIndex = seg;

  float baseLaneOff = pts[seg].laneOffset;
  float roadHalfW = pts[seg].roadHalfW > 2.0f ? pts[seg].roadHalfW : 5.5f;
  float maxLat = aioMax(0.0f, roadHalfW - egoHalfW - 0.35f);
  float laneW = params->laneWidth > 2.0f ? params->laneWidth : 3.5f;

  // Determine free-road target speed (strictly no rubber-band cheating!).
  float lim = pts[seg].speedLimit > 0.1f ? pts[seg].speedLimit
                                         : params->defaultLimit;
  float skillPace =
      (params->mode == AIO_MODE_RACE) ? (0.86f + 0.14f * tac.skill) : 1.0f;
  float v0 = aioClamp(lim * tac.speedScale * skillPace, 2.0f, params->maxSpeed);
  out->reason |= AIO_REASON_CRUISE;

  // Upcoming corner speed cap (preview 8m..120m along polyline).
  float vCornerCap = v0;
  float latLim = params->maxLatAccel *
                 ((params->mode == AIO_MODE_RACE)
                      ? (0.82f + 0.22f * tac.skill + 0.08f * tac.aggression)
                      : (0.75f + 0.25f * tac.aggression));
  float brakePlan = params->comfortDecel *
                    ((params->mode == AIO_MODE_RACE) ? 1.25f : 0.90f);
  float peakCurv = 0.0f;
  float peakCurvSigned = 0.0f;
  for (float d = 8.0f; d <= 120.0f; d += 8.0f) {
    float sx, sz, stx, stz, k, sl;
    aioSampleAtArc(pts, nPts, seg, segT, d, 0.0f, &sx, &sz, &stx, &stz, &k,
                   &sl);
    if (aioAbs(k) < 1e-4f) {
      int kSeg = 0;
      float kT = 0.0f, kLat = 0.0f, kTx = 0.0f, kTz = 0.0f, kS = 0.0f;
      aioProjectToPath(sx, sz, pts, nPts, &kSeg, &kT, &kLat, &kTx, &kTz, &kS);
      k = aioGeomCurvature(pts, nPts, kSeg);
    }
    float ak = aioAbs(k);
    if (ak > peakCurv) {
      peakCurv = ak;
      peakCurvSigned = k;
    }
    if (ak > 0.0025f) {
      float vApex = aioSqrt(latLim / ak);
      // Braking envelope: v_entry^2 = v_apex^2 + 2 * a_brake * d
      float vEntry = aioSqrt(vApex * vApex + 2.0f * brakePlan * d);
      if (vEntry < vCornerCap)
        vCornerCap = vEntry;
    }
  }
  if (vCornerCap < v0 - 0.5f) {
    v0 = vCornerCap;
    out->reason |= AIO_REASON_CORNER_BRAKE;
  }

  // Scan obstacles relative to ego path arc.
  float leadGap = -1.0f;
  float leadSpeed = 0.0f;
  int leadIsPlayer = 0;
  int playerBehindFast = 0;
  float playerBehindLat = 0.0f;
  float playerBehindGap = 999.0f;
  float laneHalfCheck = egoHalfW + 0.55f;

  for (int i = 0; i < nObs; i++) {
    int oSeg = 0;
    float oT = 0.0f, oLat = 0.0f, oTx = 0.0f, oTz = 0.0f, oS = 0.0f;
    aioProjectToPath(obs[i].x, obs[i].z, pts, nPts, &oSeg, &oT, &oLat, &oTx,
                     &oTz, &oS);
    float oHalfLen = obs[i].halfLen > 0.5f ? obs[i].halfLen : 2.2f;
    float oHalfW = obs[i].halfWidth > 0.3f ? obs[i].halfWidth : 0.95f;
    float oSpeed = obs[i].vx * oTx + obs[i].vz * oTz;
    float relS = oS - egoS;
    float bumperGap = relS - (egoHalfLen + oHalfLen);

    // Same-corridor lead check (ahead of ego, overlapping current or target lane).
    float dLatCur = aioAbs(oLat - st->laneOffsetNow);
    float dLatEgo = aioAbs(oLat - egoLat);
    if (relS > 0.0f && (dLatCur < laneHalfCheck + oHalfW ||
                        dLatEgo < laneHalfCheck + oHalfW)) {
      float effGap = aioMax(0.0f, bumperGap);
      if (leadGap < 0.0f || effGap < leadGap) {
        leadGap = effGap;
        leadSpeed = aioMax(0.0f, oSpeed);
        leadIsPlayer = obs[i].isPlayer;
      }
    }

    // Fast-closing player or rival behind ego (for yield or defend logic).
    if (relS < -1.5f && relS > -45.0f && oSpeed > v + 3.0f) {
      float backGap = -relS - (egoHalfLen + oHalfLen);
      if (obs[i].isPlayer && backGap < 38.0f) {
        playerBehindFast = 1;
        playerBehindLat = oLat;
        playerBehindGap = backGap;
      } else if (params->mode == AIO_MODE_RACE && backGap < 24.0f &&
                 aioAbs(oLat - egoLat) < laneW * 1.4f) {
        playerBehindFast = 1;
        playerBehindLat = oLat;
        playerBehindGap = backGap;
      }
    }
  }

  // Decide desired lane offset (traffic lane-keeping / yield vs race line / overtake / defend).
  float desiredLane = baseLaneOff;
  if (params->mode == AIO_MODE_TRAFFIC) {
    if (tac.lanePref > 0 && baseLaneOff <= 0.1f)
      desiredLane = aioClamp(baseLaneOff + laneW * 0.5f, -maxLat, maxLat);
    else if (tac.lanePref < 0 && baseLaneOff >= -0.1f)
      desiredLane = aioClamp(baseLaneOff - laneW * 0.5f, -maxLat, maxLat);

    // Yield right if speeding player closes from behind and right lane is clear.
    if (tac.yieldToPlayer && playerBehindFast && playerBehindGap < 34.0f &&
        tac.courtesy > 0.35f) {
      float rightCand = aioClamp(baseLaneOff + laneW, -maxLat, maxLat);
      if (rightCand > baseLaneOff + 0.8f &&
          aioLaneClear(egoS, v, rightCand, egoHalfW, pts, nPts, obs, nObs,
                       6.0f, 10.0f)) {
        st->targetLaneOffset = rightCand;
        st->yieldTimer = 2.0f;
        st->laneHoldTimer = 1.5f;
      }
      v0 *= 0.80f;
      out->yielding = 1;
      out->reason |= AIO_REASON_YIELD_PLAYER;
    } else if (st->yieldTimer > 0.0f) {
      desiredLane = st->targetLaneOffset;
      out->yielding = 1;
      out->reason |= AIO_REASON_YIELD_PLAYER;
    }

    // Pass stopped obstacle ahead in traffic if left lane is strictly clear.
    if (leadGap >= 0.0f && leadGap < 18.0f && leadSpeed < 1.5f &&
        !leadIsPlayer && st->laneHoldTimer <= 0.0f && !out->yielding) {
      float leftCand = aioClamp(baseLaneOff - laneW, -maxLat, maxLat);
      if (leftCand < baseLaneOff - 1.2f &&
          aioLaneClear(egoS, v, leftCand, egoHalfW, pts, nPts, obs, nObs,
                       10.0f, 22.0f)) {
        st->targetLaneOffset = leftCand;
        st->overtakeTimer = 3.0f;
        st->laneHoldTimer = 2.0f;
      }
    }
    if (st->overtakeTimer > 0.0f) {
      desiredLane = st->targetLaneOffset;
      out->overtaking = 1;
      out->reason |= AIO_REASON_OVERTAKE;
    } else if (st->yieldTimer <= 0.0f) {
      st->targetLaneOffset = desiredLane;
    }
  } else if (params->mode == AIO_MODE_RACE) {
    // Apex-biased racing line offset (shift toward inside of upcoming corner).
    float apexBias = 0.0f;
    if (peakCurv > 0.004f) {
      float insideSign = peakCurvSigned > 0.0f ? 1.0f : -1.0f;
      apexBias = insideSign * aioMin(maxLat * 0.72f, laneW * 0.75f) *
                 (0.45f + 0.55f * tac.skill);
    }
    desiredLane = aioClamp(baseLaneOff + apexBias, -maxLat, maxLat);

    // Overtake slower car ahead into best strictly-clear side.
    if (leadGap >= 0.0f && leadGap < 26.0f && v > leadSpeed + 1.5f &&
        st->laneHoldTimer <= 0.0f) {
      float leftCand = aioClamp(st->laneOffsetNow - laneW, -maxLat, maxLat);
      float rightCand = aioClamp(st->laneOffsetNow + laneW, -maxLat, maxLat);
      int canL = (aioAbs(leftCand - st->laneOffsetNow) > 1.8f) &&
                 aioLaneClear(egoS, v, leftCand, egoHalfW, pts, nPts, obs, nObs,
                              7.0f, 16.0f);
      int canR = (aioAbs(rightCand - st->laneOffsetNow) > 1.8f) &&
                 aioLaneClear(egoS, v, rightCand, egoHalfW, pts, nPts, obs, nObs,
                              7.0f, 16.0f);
      if (canL || canR) {
        int pickLeft = canL;
        if (canL && canR) {
          // Prefer tactical bias, then smaller deviation from racing line.
          if (tac.overtakeBias > 0.2f)
            pickLeft = 0;
          else if (tac.overtakeBias < -0.2f)
            pickLeft = 1;
          else
            pickLeft = aioAbs(leftCand - desiredLane) <=
                       aioAbs(rightCand - desiredLane);
        }
        st->targetLaneOffset = pickLeft ? leftCand : rightCand;
        st->overtakeTimer = 2.6f;
        st->laneHoldTimer = 1.6f;
      }
    }

    if (st->overtakeTimer > 0.0f) {
      desiredLane = st->targetLaneOffset;
      out->overtaking = 1;
      out->reason |= AIO_REASON_OVERTAKE;
    } else if (playerBehindFast && tac.defendBias > 0.35f &&
               st->laneHoldTimer <= 0.0f && peakCurv > 0.002f) {
      // Defend the inside line fairly without chopping across a bumper.
      float insideCand = peakCurvSigned > 0.0f ? maxLat * 0.65f : -maxLat * 0.65f;
      if (aioLaneClear(egoS, v, insideCand, egoHalfW, pts, nPts, obs, nObs,
                       4.5f, 8.0f)) {
        st->targetLaneOffset = insideCand;
        st->laneHoldTimer = 1.5f;
        desiredLane = insideCand;
        out->defending = 1;
        out->reason |= AIO_REASON_DEFEND;
      }
    } else {
      st->targetLaneOffset = desiredLane;
    }
    (void)playerBehindLat;
  } else {
    st->targetLaneOffset = desiredLane;
  }

  // Smooth lateral lane transition & drive indicators (matching game +0x1E bits).
  float laneDelta = st->targetLaneOffset - st->laneOffsetNow;
  float maxShift = ((params->mode == AIO_MODE_RACE) ? 3.2f : 1.8f) * dt;
  st->laneOffsetNow += aioClamp(laneDelta, -maxShift, maxShift);
  out->desiredLaneOff = st->targetLaneOffset;

  if (tac.emergencyStop) {
    out->indicators = AIO_IND_HAZARD;
  } else if (laneDelta > 0.6f) {
    out->indicators = AIO_IND_RIGHT;
  } else if (laneDelta < -0.6f) {
    out->indicators = AIO_IND_LEFT;
  } else if (params->mode == AIO_MODE_TRAFFIC && peakCurv > 0.03f) {
    out->indicators = peakCurvSigned > 0.0f ? AIO_IND_RIGHT : AIO_IND_LEFT;
  }
  st->turnSignal = out->indicators;

  // Hard safety: virtual stop-line barrier for traffic lights, stop signs, crosswalks.
  // D3 yellowCommit can only slightly raise the yellow commit threshold; it can
  // NEVER permit running a red light or hitting a pedestrian in a crosswalk.
  float virtGap = -1.0f;
  float virtSpeed = 0.0f;
  if (tac.emergencyStop) {
    virtGap = 0.0f;
    virtSpeed = 0.0f;
    out->reason |= AIO_REASON_EMERGENCY;
  } else if (light && params->mode == AIO_MODE_TRAFFIC) {
    float stopDist = aioMax(0.0f, light->distToStop - egoHalfLen - 1.2f);
    float dStopComfort = (v * v) / (2.0f * aioMax(1.0f, params->comfortDecel));
    if (light->state == AIO_LIGHT_RED) {
      if (stopDist < 80.0f) {
        virtGap = stopDist;
        st->turnCommitted = 0;
        out->reason |= AIO_REASON_STOP_LIGHT;
      }
    } else if (light->state == AIO_LIGHT_YELLOW) {
      // Commit only if physically inside comfort braking distance * (0.95 - 0.25*yellowCommit).
      float commitMargin = 0.95f - 0.25f * tac.yellowCommit;
      if (stopDist > dStopComfort * commitMargin || st->turnCommitted == 0) {
        if (stopDist >= dStopComfort * commitMargin && stopDist < 70.0f) {
          virtGap = stopDist;
          out->reason |= AIO_REASON_STOP_LIGHT;
        } else if (stopDist < dStopComfort * commitMargin) {
          st->turnCommitted = 1;
        }
      }
    } else if (light->state == AIO_LIGHT_GREEN) {
      st->turnCommitted = 0;
    } else if (light->state == AIO_LIGHT_STOP_SIGN) {
      if (stopDist < 55.0f && st->stopHoldTimer < 1.2f) {
        virtGap = stopDist;
        out->reason |= AIO_REASON_STOP_SIGN;
        if (stopDist < 2.2f && v < 0.6f)
          st->stopHoldTimer += dt;
      } else if (stopDist > 12.0f) {
        st->stopHoldTimer = 0.0f;
      }
    } else if (light->state == AIO_LIGHT_CROSSWALK &&
               light->crosswalkBusy > 0.5f && stopDist < 50.0f) {
      virtGap = stopDist;
      out->reason |= AIO_REASON_CROSSWALK;
    }
  }

  // Pick governing obstacle gap between real lead vehicle and virtual stop line.
  float govGap = leadGap;
  float govSpeed = leadSpeed;
  if (virtGap >= 0.0f && (govGap < 0.0f || virtGap < govGap)) {
    govGap = virtGap;
    govSpeed = virtSpeed;
  } else if (leadGap >= 0.0f) {
    out->reason |= AIO_REASON_FOLLOW;
  }
  out->leadGap = govGap;

  // Longitudinal IDM acceleration.
  float effAccel = params->maxAccel * (0.78f + 0.35f * tac.aggression);
  float effHeadway = params->timeHeadway * (1.20f - 0.35f * tac.aggression);
  float effMinGap = (virtGap >= 0.0f && govGap == virtGap) ? 0.4f : params->minGap;
  float aCmd = aioIdmAccel(v, v0, govGap, govSpeed, effAccel,
                           params->comfortDecel, effMinGap, effHeadway);

  // Race mistake model (occasional human-like late lift / slight wide line).
  if (params->mode == AIO_MODE_RACE && tac.mistakeRate > 0.01f && v > 12.0f) {
    if (st->mistakeTimer <= 0.0f) {
      float prob = (tac.mistakeRate / 60.0f) * (1.0f - 0.85f * tac.skill) * dt;
      if (aioRand01(&st->rng) < prob) {
        st->mistakeTimer = 0.35f + 0.45f * aioRand01(&st->rng);
        st->mistakeSteer = (aioRand01(&st->rng) - 0.5f) * 0.24f * (1.0f - tac.skill);
        st->mistakeBrake = 0.20f + 0.35f * aioRand01(&st->rng) * (1.0f - tac.skill);
      }
    }
    if (st->mistakeTimer > 0.0f) {
      aCmd -= st->mistakeBrake * 3.2f;
      out->reason |= AIO_REASON_MISTAKE;
    }
  }

  // Clamp deceleration to physical braking envelope.
  if (tac.emergencyStop)
    aCmd = -params->maxDecel;
  aCmd = aioClamp(aCmd, -params->maxDecel, effAccel);
  out->desiredAccel = aCmd;

  // Split acceleration into throttle [0..1] and brakes [0..1] with smooth hold.
  float vTgt = aioClamp(v + aCmd * aioMax(dt, 0.25f), 0.0f, params->maxSpeed);
  st->lastTargetSpeed = vTgt;
  out->targetSpeed = vTgt;
  if (tac.emergencyStop || (govGap >= 0.0f && govGap < 0.8f && govSpeed < 0.3f && v < 1.2f)) {
    out->throttle = 0.0f;
    out->brakes = 0.85f;
  } else if (aCmd >= 0.15f) {
    out->throttle = aioClamp(aCmd / aioMax(0.5f, effAccel), 0.0f, 1.0f);
    out->brakes = 0.0f;
  } else if (aCmd <= -0.35f) {
    out->throttle = 0.0f;
    out->brakes = aioClamp((-aCmd) / aioMax(1.0f, params->maxDecel), 0.0f, 1.0f);
  } else {
    // Gentle coasting deadband avoids pedal chatter.
    out->throttle = v0 > v + 0.5f ? 0.10f : 0.0f;
    out->brakes = 0.0f;
  }

  // Lateral hybrid controller: Stanley cross-track + Pure Pursuit lookahead - yaw damping.
  float lookDist = aioClamp(params->lookaheadBase + params->lookaheadGain * v,
                            4.5f, 32.0f);
  float lx, lz, ltx, ltz, lCurv, lLim;
  aioSampleAtArc(pts, nPts, seg, segT, lookDist, st->laneOffsetNow, &lx, &lz,
                 &ltx, &ltz, &lCurv, &lLim);

  // Target direction in vehicle body frame: right = rx,rz; fwd = fx,fz.
  float dx = lx - ego->x, dz = lz - ego->z;
  float tgtRight = dx * rx + dz * rz;
  float tgtFwd = dx * fx + dz * fz;
  float alpha = aioAtan2(tgtRight, tgtFwd); // + = target is right of nose
  float distPP = aioMax(3.0f, aioSqrt(dx * dx + dz * dz));
  float ppAngle = aioAtan2(2.0f * params->wheelbase * (tgtRight / distPP), 1.0f);

  // Stanley term using path tangent & cross-track error relative to target lane.
  float pathRight = tx * rx + tz * rz;
  float pathFwd = tx * fx + tz * fz;
  float hdgErr = aioAtan2(pathRight, pathFwd); // + = path bends right of nose
  float latErr = egoLat - st->laneOffsetNow;   // + = car is right of target lane
  float stanleyAngle = aioWrapPi(hdgErr) - aioAtan2(params->stanleyGain * latErr, v + 3.0f);

  // Blend smoothly with speed: Stanley leads at low speed, PP leads at speed.
  float wPP = aioClamp((v - 6.0f) / 22.0f, 0.25f, 0.78f);
  float steerAngle = wPP * (0.65f * ppAngle + 0.35f * alpha) + (1.0f - wPP) * stanleyAngle;

  // Yaw-rate damping: turning right gives yawRate < 0, so +yawDampGain * yawRate
  // counters excessive right yaw by steering left (negative).
  float rawSteer = steerAngle * params->steerGain + params->yawDampGain * ego->yawRate;
  if (st->mistakeTimer > 0.0f)
    rawSteer += st->mistakeSteer;
  rawSteer = aioClamp(rawSteer, -1.0f, 1.0f);

  // Rate limit steering command for natural, non-twitchy wheel motion.
  float maxStep = params->steerRateLimit * dt;
  float steerOut = st->lastSteer + aioClamp(rawSteer - st->lastSteer, -maxStep, maxStep);
  st->lastSteer = steerOut;

  out->steering = steerOut;
  out->lateralError = latErr;
  out->headingError = hdgErr;
}

// --- Optional game-memory override & clean restore helpers -----------------
// Verified Open1560 build 104 offsets (see notes/npc.md):
//   mmCarSim*: Steering=6156, Brakes=6148, Engine.Throttle=5852 (5760+92)
//   aiVehicleAmbient*: CurSpeed=204 (0xCC), RailSet.TargetVelocity=96 (20+76),
//                      Inst=180 (0xB4) -> Indicators=Inst+30 (0x1E)
#ifndef AIO_SIM_BRAKES
#define AIO_SIM_BRAKES 6148
#define AIO_SIM_STEERING 6156
#define AIO_SIM_THROTTLE 5852
#define AIO_AMB_RAIL_TARGET_VEL 96
#define AIO_AMB_INST 180
#define AIO_AMB_CUR_SPEED 204
#define AIO_INST_INDICATORS 30
#endif

static void aioApplyToCarSim(Byte *sim, AioNpcState *st, const AioCmd *cmd) {
  if (!sim || !st || !cmd)
    return;
  if (!st->overrideActive) {
    st->savedSteer = *(float *)(sim + AIO_SIM_STEERING);
    st->savedBrakes = *(float *)(sim + AIO_SIM_BRAKES);
    st->savedThrottle = *(float *)(sim + AIO_SIM_THROTTLE);
    st->overrideActive = 1;
  }
  *(float *)(sim + AIO_SIM_STEERING) = cmd->steering;
  *(float *)(sim + AIO_SIM_BRAKES) = cmd->brakes;
  *(float *)(sim + AIO_SIM_THROTTLE) = cmd->throttle;
}

static void aioRestoreCarSim(Byte *sim, AioNpcState *st) {
  if (!sim || !st || !st->overrideActive)
    return;
  *(float *)(sim + AIO_SIM_STEERING) = st->savedSteer;
  *(float *)(sim + AIO_SIM_BRAKES) = st->savedBrakes;
  *(float *)(sim + AIO_SIM_THROTTLE) = st->savedThrottle;
  st->overrideActive = 0;
}

static void aioApplyToAmbient(Byte *amb, AioNpcState *st, const AioCmd *cmd) {
  if (!amb || !st || !cmd)
    return;
  Byte *inst = *(Byte **)(amb + AIO_AMB_INST);
  if (!st->overrideActive) {
    st->savedCurSpeed = *(float *)(amb + AIO_AMB_CUR_SPEED);
    st->savedIndicators = inst ? (int)(*(short *)(inst + AIO_INST_INDICATORS)) : 0;
    st->overrideActive = 1;
  }
  *(float *)(amb + AIO_AMB_RAIL_TARGET_VEL) = cmd->targetSpeed;
  *(float *)(amb + AIO_AMB_CUR_SPEED) = cmd->targetSpeed;
  if (inst)
    *(short *)(inst + AIO_INST_INDICATORS) = (short)cmd->indicators;
}

static void aioRestoreAmbient(Byte *amb, AioNpcState *st) {
  if (!amb || !st || !st->overrideActive)
    return;
  *(float *)(amb + AIO_AMB_CUR_SPEED) = st->savedCurSpeed;
  Byte *inst = *(Byte **)(amb + AIO_AMB_INST);
  if (inst)
    *(short *)(inst + AIO_INST_INDICATORS) = (short)st->savedIndicators;
  st->overrideActive = 0;
}

#endif // AI_OVERLAY_H
