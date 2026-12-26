/*
 * npc_bridge.h - Midtown Madness Remix (Open1560 build 104) NPC bridge
 *
 * Freestanding 32-bit-friendly C header (no libc, no malloc, no math.h).
 * Safe to include from driving.h inside SDL3.dll OR test standalone on Linux
 * x86_64 with: gcc -O2 -Wall -Wextra -Werror -DNPC_HOST_TEST ...
 *
 * All offsets are verified against Open1560.map, /tmp/opencode/pdb-types.txt,
 * source/code/midtown/ headers, and /tmp/opencode/text.bin disassembly.
 * See notes/re_findings.md for exact disassembly proofs and UNVERIFIED notes.
 */
#ifndef NPC_BRIDGE_H
#define NPC_BRIDGE_H

/* Supply basic typedefs only in standalone host test mode. */
#ifdef NPC_HOST_TEST
#ifndef NPC_HOST_TYPES_DEFINED
#define NPC_HOST_TYPES_DEFINED
typedef unsigned char Byte;
typedef unsigned U;
#endif
#endif

/* -------------------------------------------------------------------------
 * Shared-memory contract (npc.bin): 2048 bytes, 4-byte aligned, pointer-free
 * Identical layout on 32-bit Win32 and 64-bit Linux.
 * ------------------------------------------------------------------------- */
#define NPC_MAGIC              0x4E504331u /* "NPC1" */
#define NPC_SHM_SIZE           2048u
#define NPC_MAX                16
#define NPC_CACHE_MAX          64
#define NPC_DEFAULT_LEASE_MS   1500u
#define NPC_MIN_LEASE_MS       100u

/* Header flags */
#define NPC_FLAG_DIRECTOR_ACTIVE (1u << 0) /* director owns NPC hints */
#define NPC_FLAG_TELEMETRY_VALID (1u << 1) /* game populated snapshot */
#define NPC_FLAG_APPLY_ENABLED   (1u << 2) /* game-side write gate */
#define NPC_FLAG_APPLY_SIM_BRAKE (1u << 3) /* optional direct mmCarSim.Brakes bias */

/* NPC vehicle kinds */
#define NPC_KIND_NONE          0u
#define NPC_KIND_AMBIENT       1u
#define NPC_KIND_OPPONENT      2u
#define NPC_KIND_POLICE        3u

/* Player flags */
#define NPC_PFLAG_HORN         (1u << 0)
#define NPC_PFLAG_HANDBRAKE    (1u << 1)
#define NPC_PFLAG_REVERSE      (1u << 2)
#define NPC_PFLAG_SIG_LEFT     (1u << 3)
#define NPC_PFLAG_SIG_RIGHT    (1u << 4)
#define NPC_PFLAG_HAZARD       (1u << 5)

/* Per-NPC telemetry flags */
#define NPC_VFLAG_BRAKING      (1u << 0)
#define NPC_VFLAG_IND_BIT0     (1u << 1) /* aiVehicleInstance::Indicators & 1 */
#define NPC_VFLAG_IND_BIT1     (1u << 2) /* aiVehicleInstance::Indicators & 2 */
#define NPC_VFLAG_SIREN_ON     (1u << 3) /* CAR_FLAG_SIREN_ON (0x4) */
#define NPC_VFLAG_IN_PURSUIT   (1u << 4) /* aiVehiclePolice::State >= 3 */
#define NPC_VFLAG_HAS_CARSIM   (1u << 5)
#define NPC_VFLAG_IS_SEMI      (1u << 6)
#define NPC_VFLAG_IS_STOPPED   (1u << 7)

/* Physical safety bounds */
#define NPC_SPEED_SCALE_MIN    0.35f
#define NPC_SPEED_SCALE_MAX    1.35f
#define NPC_MAX_ABS_SPEED      65.0f   /* m/s (234 km/h) */
#define NPC_MAX_DECEL_MPS2     9.5f    /* soft emergency cap (~0.97 g) */
#define NPC_MAX_EMERG_DECEL    12.0f   /* only when brakeBias > 0.90 */
#define NPC_MAX_ACCEL_MPS2     6.0f    /* ~0.61 g */
#define NPC_MAX_SCAN_COUNT     256     /* guard corrupt counts */

/* -------------------------------------------------------------------------
 * Verified Open1560 build 104 RVAs and struct offsets (image base = 0x400000)
 * ------------------------------------------------------------------------- */
#define NPC_AIMAP_RVA          0x28e460u /* VA 0x68e460: AIMAP */
#define NPC_MMSTATE_RVA        0x2d4858u /* VA 0x6d4858: MMSTATE */
#define NPC_SIGCLOCK_RVA       0x4d8bdcu /* VA 0x8d8bdc: aiVehicleManager::SignalClock */

#define NPC_MMSTATE_WEATHER    0x64u     /* i32: 0=Sun,1=Fog/Cloudy,2=Rain,3=Snow */
#define NPC_MMSTATE_TIMEOFDAY  0x68u     /* i32: 0=Morning,1=Noon,2=Sunset,3=Night */
#define NPC_MMSTATE_GAMESTATE  0x114u    /* i32: -1=Running */
#define NPC_MMSTATE_DASHVIEW   0x2e3u    /* u8 bool */

#define NPC_AIMAP_AMBIENTS     0x38u     /* aiVehicleAmbient* */
#define NPC_AIMAP_NUM_AMBIENTS 0x3cu     /* i16 */
#define NPC_AIMAP_POLICE       0x48u     /* aiVehiclePolice* */
#define NPC_AIMAP_NUM_POLICE   0x4cu     /* i16 */
#define NPC_AIMAP_OPPONENTS    0x5cu     /* aiVehicleOpponent* */
#define NPC_AIMAP_NUM_OPPS     0x60u     /* i16 */
#define NPC_AIMAP_PLAYERCAR    0x80u     /* mmCar* */

#define NPC_AMBIENT_STRIDE     0x138u    /* 312 B */
#define NPC_OPPONENT_STRIDE    0x23bcu   /* 9148 B */
#define NPC_POLICE_STRIDE      0x241cu   /* 9244 B */

/* aiVehicleSpline (offset 0 in aiVehicleAmbient and aiVehiclePolice) */
#define NPC_SPLINE_OPPID       0x10u     /* i16 */
#define NPC_SPLINE_RAILSET     0x14u     /* aiRailSet (0x80 B) */
#define NPC_SPLINE_INST        0xb4u     /* aiVehicleInstance* */
#define NPC_SPLINE_MATRIX      0xb8u     /* Matrix34* (m2=+0x18, m3=+0x24) */
#define NPC_SPLINE_STATE       0xc2u     /* i16 (police >=3 => InPersuit) */
#define NPC_SPLINE_CURSPEED    0xccu     /* f32 m/s */

/* aiVehicleInstance */
#define NPC_INST_RANDOM        0x1cu     /* i16 */
#define NPC_INST_INDICATORS    0x1eu     /* i16: bit0/bit1 blink slots 4/5 */

/* aiRailSet */
#define NPC_RAIL_CURLANE       0x2cu     /* i16 */
#define NPC_RAIL_NEXTLANE      0x2eu     /* i16 */
#define NPC_RAIL_TARGETLANE    0x30u     /* i16 */
#define NPC_RAIL_CUR_LINK      0x3cu     /* aiPath* */
#define NPC_RAIL_CUR_ACCEL     0x44u     /* f32 m/s^2 (<0 => brake lights on) */
#define NPC_RAIL_EXHEED_LIMIT  0x48u     /* f32 */
#define NPC_RAIL_TARGET_VEL    0x4cu     /* f32 m/s */
#define NPC_RAIL_VEH_ACCEL     0x54u     /* f32 */

/* aiPath */
#define NPC_PATH_ID            0x0eu     /* i16 */
#define NPC_PATH_NUMLANES      0x10u     /* i16 */
#define NPC_PATH_SPEEDLIMIT    0x2cu     /* f32 m/s */

/* aiVehicleOpponent */
#define NPC_OPP_CAR            0x14u     /* mmCar (0x230C B) */
#define NPC_OPP_SIM            0x64u     /* 0x14 + 0x50 = mmCarSim */
#define NPC_OPP_RAILSET        0x2320u   /* aiRailSet */
#define NPC_OPP_IS_FINISHED    0x23acu   /* i16 */
#define NPC_OPP_IS_STOPPED     0x23aeu   /* i16 */
#define NPC_OPP_IS_BACKUP      0x23b0u   /* i16 */
#define NPC_OPP_IS_SEMI        0x23b2u   /* i16 */

/* aiVehiclePolice */
#define NPC_POL_CAR            0xd8u     /* mmCar (0x230C B) */
#define NPC_POL_SIM            0x128u    /* 0xd8 + 0x50 = mmCarSim */
#define NPC_POL_TARGETCAR      0x23e4u   /* mmCar* */

/* mmCar */
#define NPC_CAR_SIM            0x50u     /* mmCarSim */
#define NPC_CAR_MODEL_CARFLAGS 0x2018u   /* 0x1ffc + 0x1c: CAR_FLAG_* */
#define NPC_CAR_FLAG_SIREN_ON  0x4u

/* mmCarSim */
#define NPC_SIM_WORLD_M2       184u      /* 0xb8: Vector3 (-m2 = driving fwd) */
#define NPC_SIM_WORLD_M3       196u      /* 0xc4: Vector3 position */
#define NPC_SIM_LINVEL         284u      /* 0x11c: Vector3 m/s */
#define NPC_SIM_ANGVEL_Y       300u      /* 0x12c: f32 rad/s */
#define NPC_SIM_DRIVETRAIN     2152u     /* 0x868: 0=RWD, 1=FWD, 2=AWD */
#define NPC_SIM_THROTTLE       5852u     /* 5760 + 92 */
#define NPC_SIM_BRAKES         6148u     /* 0x1804 */
#define NPC_SIM_HANDBRAKE      6152u     /* 0x1808 */
#define NPC_SIM_STEERING       6156u     /* 0x180c */
#define NPC_SIM_SPEED          6192u     /* 0x1830 m/s */
#define NPC_SIM_HORNPLAYING    7948u     /* 0x1f0c */

/* Matrix34 (size 0x30) */
#define NPC_MAT_M2             0x18u
#define NPC_MAT_M3             0x24u

/* -------------------------------------------------------------------------
 * Shared-memory structs (exact 2048 B)
 * ------------------------------------------------------------------------- */
typedef struct {
  unsigned id;          /*  0: (kind << 16) | (index & 0xffff) */
  unsigned kind;        /*  4: NPC_KIND_* */
  float pos[3];         /*  8: world XYZ */
  float vel[3];         /* 20: world linear vel m/s */
  float heading[2];     /* 32: unit XZ forward (-m2.x, -m2.z) */
  float speed;          /* 40: speed m/s */
  float dist;           /* 44: distance to player (m) */
  int lane;             /* 48: CurLane or -1 */
  int numLanes;         /* 52: CurLink->NumLanes or 0 */
  int state;            /* 56: aiVehicleSpline::State or opp state */
  unsigned flags;       /* 60: NPC_VFLAG_* */
} NpcEntry;             /* 64 bytes */

typedef struct {
  unsigned id;            /*  0: target NpcEntry.id */
  unsigned kind;          /*  4: NPC_KIND_* */
  float targetSpeedScale; /*  8: 0.35 .. 1.35 */
  float brakeBias;        /* 12: 0.0 .. 1.0 */
  float laneBias;         /* 16: -1.0 .. 1.0 */
  unsigned yieldFlag;     /* 20: 0 or 1 */
  unsigned aggression;    /* 24: 0 .. 4 */
  unsigned ttlMs;         /* 28: 100 .. 1500 (0 => 1500) */
} NpcCmd;                 /* 32 bytes */

typedef struct {
  /* Header: 0..63 */
  volatile unsigned seq;       /*  0: telemetry seqlock (odd while writing) */
  unsigned magic;              /*  4: NPC_MAGIC */
  volatile unsigned cmdSeq;    /*  8: bumped by director per command commit */
  unsigned flags;              /* 12: NPC_FLAG_* */
  unsigned tick;               /* 16: SDL ticks ms */
  unsigned weather;            /* 20: MMSTATE.Weather */
  unsigned timeOfDay;          /* 24: MMSTATE.TimeOfDay */
  unsigned dashView;           /* 28: MMSTATE.DashView */
  unsigned numNpcs;            /* 32: populated entries in npcs[] (0..16) */
  unsigned totalAmbient;       /* 36 */
  unsigned totalOpponent;      /* 40 */
  unsigned totalPolice;        /* 44 */
  unsigned directorTick;       /* 48: echoed director ms */
  unsigned appliedCount;       /* 52: vehicles steered last frame */
  unsigned leaseMs;            /* 56: default NPC_DEFAULT_LEASE_MS */
  unsigned reserved0;          /* 60 */
  /* Player state: 64..127 */
  float pPos[3];               /* 64 */
  float pVel[3];               /* 76 */
  float pForward[3];           /* 88 */
  float pSpeed;                /* 100 */
  float pBraking;              /* 104 */
  float pSteering;             /* 108: mmCarSim::Steering (+ = RIGHT, live verified) */
  float pThrottle;             /* 112 */
  float pYawRate;              /* 116 */
  unsigned pFlags;             /* 120: NPC_PFLAG_* */
  float reserved1;             /* 124 */
  /* NPC telemetry: 128..1151 */
  NpcEntry npcs[NPC_MAX];      /* 128 */
  /* Async commands: 1152..1663 */
  NpcCmd cmds[NPC_MAX];        /* 1152 */
  /* Reserved tail: 1664..2047 */
  unsigned tail[96];           /* 1664 */
} NpcShm;                      /* 2048 bytes */

/* Compile-time layout assertions (C11/GCC-compatible negative-size check) */
typedef char npc_assert_shm_size[(sizeof(NpcShm) == NPC_SHM_SIZE) ? 1 : -1];
typedef char npc_assert_entry_size[(sizeof(NpcEntry) == 64u) ? 1 : -1];
typedef char npc_assert_cmd_size[(sizeof(NpcCmd) == 32u) ? 1 : -1];

/* -------------------------------------------------------------------------
 * Freestanding numeric & memory helpers (unique npc* prefix)
 * ------------------------------------------------------------------------- */
#define NPC_RD_F(p, off)   (*(const float *)((const Byte *)(p) + (off)))
#define NPC_WR_F(p, off)   (*(float *)((Byte *)(p) + (off)))
#define NPC_RD_I(p, off)   (*(const int *)((const Byte *)(p) + (off)))
#define NPC_RD_U(p, off)   (*(const unsigned *)((const Byte *)(p) + (off)))
#define NPC_WR_U(p, off)   (*(unsigned *)((Byte *)(p) + (off)))
#define NPC_RD_S16(p, off) (*(const short *)((const Byte *)(p) + (off)))
#define NPC_WR_S16(p, off) (*(short *)((Byte *)(p) + (off)))
#define NPC_RD_U8(p, off)  (*(const Byte *)((const Byte *)(p) + (off)))

static int npcFinite(float v) {
  union {
    float f;
    unsigned u;
  } b;
  b.f = v;
  return (b.u & 0x7f800000u) != 0x7f800000u;
}

static float npcAbs(float v) { return v < 0.0f ? -v : v; }

static float npcClamp(float v, float lo, float hi) {
  if (!npcFinite(v))
    return lo;
  return v < lo ? lo : (v > hi ? hi : v);
}

static unsigned npcClampU(unsigned v, unsigned lo, unsigned hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

static float npcSqrt(float x) {
  if (!npcFinite(x) || x <= 0.0f)
    return 0.0f;
  float g = x > 1.0f ? x : 1.0f;
  /* 8 Newton iterations give <1e-5 relative error for vehicle distances. */
  for (int i = 0; i < 10; i++) {
    float next = 0.5f * (g + x / g);
    if (npcAbs(next - g) <= 1e-5f * next)
      return next;
    g = next;
  }
  return g;
}

static float npcDistSq3(const float a[3], const float b[3]) {
  float dx = a[0] - b[0];
  float dy = a[1] - b[1];
  float dz = a[2] - b[2];
  return dx * dx + dy * dy + dz * dz;
}

static int npcPlausiblePtr(const void *p) {
  unsigned long addr = (unsigned long)p;
#ifdef NPC_HOST_TEST
  return addr >= 0x1000ul;
#else
  return addr >= 0x10000ul && addr < 0xffff0000ul;
#endif
}

/* Pointer reader: real 32-bit pointer in Open1560.exe; optional arena-offset
 * map in NPC_HOST_TEST so x86_64 host tests verify exact 32-bit byte layouts. */
#ifdef NPC_HOST_TEST
static Byte *npcTestArena;
static unsigned npcTestArenaSize;
static void npcSetTestArena(Byte *base, unsigned size) {
  npcTestArena = base;
  npcTestArenaSize = size;
}
static Byte *npcPtr(const Byte *base, unsigned off) {
  if (!base)
    return 0;
  if (npcTestArena && base >= npcTestArena &&
      base + off + 4 <= npcTestArena + npcTestArenaSize) {
    unsigned rel = *(const unsigned *)(base + off);
    if (rel == 0u || rel >= npcTestArenaSize)
      return 0;
    return npcTestArena + rel;
  }
  return *(Byte *const *)(base + off);
}
#else
static Byte *npcPtr(const Byte *base, unsigned off) {
  if (!npcPlausiblePtr(base))
    return 0;
  Byte *p = *(Byte *const *)(base + off);
  return npcPlausiblePtr(p) ? p : 0;
}
#endif

static unsigned npcMakeId(unsigned kind, int index) {
  return ((kind & 0xffu) << 16) | ((unsigned)index & 0xffffu);
}

static int npcReadVec3(const Byte *base, unsigned off, float out[3]) {
  float x = NPC_RD_F(base, off);
  float y = NPC_RD_F(base, off + 4u);
  float z = NPC_RD_F(base, off + 8u);
  if (!npcFinite(x) || !npcFinite(y) || !npcFinite(z))
    return 0;
  if (npcAbs(x) > 1e6f || npcAbs(y) > 1e6f || npcAbs(z) > 1e6f)
    return 0;
  out[0] = x;
  out[1] = y;
  out[2] = z;
  return 1;
}

static void npcNormXZ(float fx, float fz, float out[2]) {
  float len = npcSqrt(fx * fx + fz * fz);
  if (len > 1e-4f) {
    out[0] = fx / len;
    out[1] = fz / len;
  } else {
    out[0] = 0.0f;
    out[1] = 1.0f;
  }
}

/* -------------------------------------------------------------------------
 * Director command cache + non-compounding baseline speed cache
 * ------------------------------------------------------------------------- */
typedef struct {
  unsigned id;
  unsigned kind;
  float baseSpeed;     /* stock aiPath::SpeedLimit or initial TargetVelocity */
  unsigned touchedInd; /* 1 if we overrode Inst->Indicators */
  short origInd;       /* stock Indicators value before override */
  unsigned lastSeenTick;
} NpcBaseSlot;

typedef struct {
  unsigned cmdSeq;
  unsigned cmdAtTick;
  unsigned leaseMs;
  unsigned active;
  unsigned applyEnabled;
  unsigned applySimBrake;
  NpcCmd cmds[NPC_MAX];
  NpcBaseSlot base[NPC_CACHE_MAX];
} NpcState;

static void npcStateInit(NpcState *st) {
  Byte *b = (Byte *)st;
  for (unsigned i = 0; i < (unsigned)sizeof(NpcState); i++)
    b[i] = 0;
  st->leaseMs = NPC_DEFAULT_LEASE_MS;
}

static NpcBaseSlot *npcBaseFind(NpcState *st, unsigned id, unsigned kind,
                                float seedSpeed, unsigned nowTick) {
  int empty = -1;
  int oldest = 0;
  unsigned oldestAge = 0;
  for (int i = 0; i < NPC_CACHE_MAX; i++) {
    NpcBaseSlot *s = &st->base[i];
    if (s->id == id && s->kind == kind) {
      s->lastSeenTick = nowTick;
      return s;
    }
    if (s->id == 0u && empty < 0)
      empty = i;
    unsigned age = (unsigned)(nowTick - s->lastSeenTick);
    if (age >= oldestAge) {
      oldestAge = age;
      oldest = i;
    }
  }
  NpcBaseSlot *slot = &st->base[empty >= 0 ? empty : oldest];
  slot->id = id;
  slot->kind = kind;
  slot->baseSpeed = npcClamp(seedSpeed, 0.0f, NPC_MAX_ABS_SPEED);
  slot->touchedInd = 0u;
  slot->origInd = 0;
  slot->lastSeenTick = nowTick;
  return slot;
}

/* Insert candidate into nearest-first array of size NPC_MAX */
static void npcInsertNearest(NpcEntry list[NPC_MAX], unsigned *count,
                             const NpcEntry *cand) {
  unsigned n = *count;
  if (n >= NPC_MAX && cand->dist >= list[NPC_MAX - 1].dist)
    return;
  unsigned pos = n < NPC_MAX ? n : (NPC_MAX - 1);
  while (pos > 0 && cand->dist < list[pos - 1].dist) {
    list[pos] = list[pos - 1];
    pos--;
  }
  list[pos] = *cand;
  if (n < NPC_MAX)
    *count = n + 1u;
}

/* Validate and sanitize a single async command from shared memory. */
static int npcSanitizeCmd(const NpcCmd *src, NpcCmd *dst) {
  if (src->id == 0u)
    return 0;
  if (src->kind < NPC_KIND_AMBIENT || src->kind > NPC_KIND_POLICE)
    return 0;
  if (!npcFinite(src->targetSpeedScale) || !npcFinite(src->brakeBias) ||
      !npcFinite(src->laneBias))
    return 0;
  dst->id = src->id;
  dst->kind = src->kind;
  dst->targetSpeedScale =
      npcClamp(src->targetSpeedScale, NPC_SPEED_SCALE_MIN, NPC_SPEED_SCALE_MAX);
  dst->brakeBias = npcClamp(src->brakeBias, 0.0f, 1.0f);
  dst->laneBias = npcClamp(src->laneBias, -1.0f, 1.0f);
  dst->yieldFlag = src->yieldFlag ? 1u : 0u;
  dst->aggression = npcClampU(src->aggression, 0u, 4u);
  dst->ttlMs = src->ttlMs == 0u
                   ? NPC_DEFAULT_LEASE_MS
                   : npcClampU(src->ttlMs, NPC_MIN_LEASE_MS,
                               NPC_DEFAULT_LEASE_MS);
  return 1;
}

/* Poll async command slots from npc.bin; latches on cmdSeq change. */
static void npcPollCmds(NpcState *st, const NpcShm *shm, unsigned nowTick) {
  if (!st || !shm || shm->magic != NPC_MAGIC)
    return;
  unsigned seq = shm->cmdSeq;
  if (seq != st->cmdSeq) {
    st->cmdSeq = seq;
    st->cmdAtTick = nowTick;
    unsigned fl = shm->flags;
    st->active = (fl & NPC_FLAG_DIRECTOR_ACTIVE) ? 1u : 0u;
    st->applyEnabled = (fl & NPC_FLAG_APPLY_ENABLED) ? 1u : 0u;
    st->applySimBrake = (fl & NPC_FLAG_APPLY_SIM_BRAKE) ? 1u : 0u;
    st->leaseMs = shm->leaseMs == 0u
                      ? NPC_DEFAULT_LEASE_MS
                      : npcClampU(shm->leaseMs, NPC_MIN_LEASE_MS,
                                  NPC_DEFAULT_LEASE_MS);
    for (int i = 0; i < NPC_MAX; i++) {
      if (!npcSanitizeCmd(&shm->cmds[i], &st->cmds[i])) {
        st->cmds[i].id = 0u;
        st->cmds[i].kind = 0u;
      }
    }
  }
}

static int npcLeaseValid(const NpcState *st, unsigned nowTick) {
  if (!st || !st->active)
    return 0;
  unsigned age = (unsigned)(nowTick - st->cmdAtTick);
  return age < st->leaseMs;
}

/* -------------------------------------------------------------------------
 * Read-only telemetry collector from live Open1560 memory
 * ------------------------------------------------------------------------- */
static void npcCollect(const Byte *image, const Byte *playerSim,
                       unsigned playerFlags, unsigned nowTick,
                       unsigned appliedCount, NpcShm *shm) {
  if (!shm)
    return;
  unsigned seq = shm->seq;
  shm->seq = seq + 1u; /* odd => write in progress */

  shm->magic = NPC_MAGIC;
  shm->tick = nowTick;
  shm->appliedCount = appliedCount;
  shm->numNpcs = 0u;
  shm->totalAmbient = 0u;
  shm->totalOpponent = 0u;
  shm->totalPolice = 0u;

  if (!npcPlausiblePtr(image) || !npcPlausiblePtr(playerSim)) {
    shm->flags &= ~NPC_FLAG_TELEMETRY_VALID;
    shm->seq = seq + 2u;
    return;
  }

  const Byte *mmstate = image + NPC_MMSTATE_RVA;
  int gameState = NPC_RD_I(mmstate, NPC_MMSTATE_GAMESTATE);
  if (gameState != -1) {
    shm->flags &= ~NPC_FLAG_TELEMETRY_VALID;
    shm->seq = seq + 2u;
    return;
  }

  shm->weather = NPC_RD_U(mmstate, NPC_MMSTATE_WEATHER);
  shm->timeOfDay = NPC_RD_U(mmstate, NPC_MMSTATE_TIMEOFDAY);
  shm->dashView = (unsigned)NPC_RD_U8(mmstate, NPC_MMSTATE_DASHVIEW);

  float pPos[3] = {0.0f, 0.0f, 0.0f};
  float pVel[3] = {0.0f, 0.0f, 0.0f};
  float pM2[3] = {0.0f, 0.0f, -1.0f};
  if (!npcReadVec3(playerSim, NPC_SIM_WORLD_M3, pPos) ||
      !npcReadVec3(playerSim, NPC_SIM_LINVEL, pVel) ||
      !npcReadVec3(playerSim, NPC_SIM_WORLD_M2, pM2)) {
    shm->flags &= ~NPC_FLAG_TELEMETRY_VALID;
    shm->seq = seq + 2u;
    return;
  }
  float pSpeed = NPC_RD_F(playerSim, NPC_SIM_SPEED);
  float pBraking = NPC_RD_F(playerSim, NPC_SIM_BRAKES);
  float pSteer = NPC_RD_F(playerSim, NPC_SIM_STEERING);
  float pThrot = NPC_RD_F(playerSim, NPC_SIM_THROTTLE);
  float pYaw = NPC_RD_F(playerSim, NPC_SIM_ANGVEL_Y);
  if (!npcFinite(pSpeed))
    pSpeed = 0.0f;
  for (int i = 0; i < 3; i++) {
    shm->pPos[i] = pPos[i];
    shm->pVel[i] = pVel[i];
    shm->pForward[i] = -pM2[i]; /* driving direction is -ICS.World.m2 */
  }
  shm->pSpeed = npcAbs(pSpeed);
  shm->pBraking = npcClamp(pBraking, 0.0f, 1.0f);
  shm->pSteering = npcClamp(pSteer, -1.0f, 1.0f);
  shm->pThrottle = npcClamp(pThrot, 0.0f, 1.0f);
  shm->pYawRate = npcFinite(pYaw) ? pYaw : 0.0f;
  shm->pFlags = playerFlags |
                (NPC_RD_I(playerSim, NPC_SIM_HORNPLAYING) ? NPC_PFLAG_HORN : 0u) |
                (NPC_RD_F(playerSim, NPC_SIM_HANDBRAKE) > 0.05f ? NPC_PFLAG_HANDBRAKE : 0u);

  const Byte *aimap = image + NPC_AIMAP_RVA;
  NpcEntry nearest[NPC_MAX];
  unsigned count = 0u;

  /* 1. Ambient traffic (aiVehicleAmbient, stride 0x138) */
  int nAmb = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_AMBIENTS);
  Byte *ambBase = npcPtr(aimap, NPC_AIMAP_AMBIENTS);
  if (ambBase && nAmb > 0 && nAmb <= NPC_MAX_SCAN_COUNT) {
    shm->totalAmbient = (unsigned)nAmb;
    for (int i = 0; i < nAmb; i++) {
      const Byte *v = ambBase + (unsigned)i * NPC_AMBIENT_STRIDE;
      const Byte *mat = npcPtr(v, NPC_SPLINE_MATRIX);
      if (!mat)
        continue;
      float pos[3], m2[3];
      if (!npcReadVec3(mat, NPC_MAT_M3, pos) ||
          !npcReadVec3(mat, NPC_MAT_M2, m2))
        continue;
      float spd = NPC_RD_F(v, NPC_SPLINE_CURSPEED);
      if (!npcFinite(spd) || spd < 0.0f || spd > 120.0f)
        continue;
      float accel = NPC_RD_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_ACCEL);
      const Byte *curLink = npcPtr(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK);
      const Byte *inst = npcPtr(v, NPC_SPLINE_INST);

      NpcEntry e;
      e.id = npcMakeId(NPC_KIND_AMBIENT, i);
      e.kind = NPC_KIND_AMBIENT;
      e.pos[0] = pos[0];
      e.pos[1] = pos[1];
      e.pos[2] = pos[2];
      npcNormXZ(-m2[0], -m2[2], e.heading);
      e.vel[0] = e.heading[0] * spd;
      e.vel[1] = 0.0f;
      e.vel[2] = e.heading[1] * spd;
      e.speed = spd;
      e.dist = npcSqrt(npcDistSq3(pPos, pos));
      e.lane = (int)NPC_RD_S16(v, NPC_SPLINE_RAILSET + NPC_RAIL_CURLANE);
      e.numLanes = curLink ? (int)NPC_RD_S16(curLink, NPC_PATH_NUMLANES) : 0;
      e.state = (int)NPC_RD_S16(v, NPC_SPLINE_STATE);
      e.flags = 0u;
      if ((npcFinite(accel) && accel < 0.0f) || spd < 0.05f)
        e.flags |= NPC_VFLAG_BRAKING;
      if (inst) {
        short ind = NPC_RD_S16(inst, NPC_INST_INDICATORS);
        if (ind & 1)
          e.flags |= NPC_VFLAG_IND_BIT0;
        if (ind & 2)
          e.flags |= NPC_VFLAG_IND_BIT1;
      }
      npcInsertNearest(nearest, &count, &e);
    }
  }

  /* 2. Race opponents (aiVehicleOpponent, stride 0x23bc) */
  int nOpp = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_OPPS);
  Byte *oppBase = npcPtr(aimap, NPC_AIMAP_OPPONENTS);
  if (oppBase && nOpp > 0 && nOpp <= 64) {
    shm->totalOpponent = (unsigned)nOpp;
    for (int i = 0; i < nOpp; i++) {
      const Byte *v = oppBase + (unsigned)i * NPC_OPPONENT_STRIDE;
      const Byte *sim = v + NPC_OPP_SIM;
      float pos[3], vel[3], m2[3];
      if (!npcReadVec3(sim, NPC_SIM_WORLD_M3, pos) ||
          !npcReadVec3(sim, NPC_SIM_LINVEL, vel) ||
          !npcReadVec3(sim, NPC_SIM_WORLD_M2, m2))
        continue;
      float spd = NPC_RD_F(sim, NPC_SIM_SPEED);
      float brk = NPC_RD_F(sim, NPC_SIM_BRAKES);
      if (!npcFinite(spd))
        continue;
      spd = npcAbs(spd);
      if (spd > 180.0f)
        continue;
      const Byte *curLink = npcPtr(v, NPC_OPP_RAILSET + NPC_RAIL_CUR_LINK);

      NpcEntry e;
      e.id = npcMakeId(NPC_KIND_OPPONENT, i);
      e.kind = NPC_KIND_OPPONENT;
      e.pos[0] = pos[0];
      e.pos[1] = pos[1];
      e.pos[2] = pos[2];
      e.vel[0] = vel[0];
      e.vel[1] = vel[1];
      e.vel[2] = vel[2];
      npcNormXZ(-m2[0], -m2[2], e.heading);
      e.speed = spd;
      e.dist = npcSqrt(npcDistSq3(pPos, pos));
      e.lane = (int)NPC_RD_S16(v, NPC_OPP_RAILSET + NPC_RAIL_CURLANE);
      e.numLanes = curLink ? (int)NPC_RD_S16(curLink, NPC_PATH_NUMLANES) : 0;
      e.state = (int)NPC_RD_S16(v, NPC_OPP_IS_FINISHED) |
                ((int)NPC_RD_S16(v, NPC_OPP_IS_STOPPED) << 1) |
                ((int)NPC_RD_S16(v, NPC_OPP_IS_BACKUP) << 2);
      e.flags = NPC_VFLAG_HAS_CARSIM;
      if (npcFinite(brk) && brk > 0.1f)
        e.flags |= NPC_VFLAG_BRAKING;
      if (NPC_RD_S16(v, NPC_OPP_IS_SEMI))
        e.flags |= NPC_VFLAG_IS_SEMI;
      if (NPC_RD_S16(v, NPC_OPP_IS_STOPPED))
        e.flags |= NPC_VFLAG_IS_STOPPED;
      npcInsertNearest(nearest, &count, &e);
    }
  }

  /* 3. Police cruisers (aiVehiclePolice, stride 0x241c) */
  int nPol = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_POLICE);
  Byte *polBase = npcPtr(aimap, NPC_AIMAP_POLICE);
  if (polBase && nPol > 0 && nPol <= 64) {
    shm->totalPolice = (unsigned)nPol;
    for (int i = 0; i < nPol; i++) {
      const Byte *v = polBase + (unsigned)i * NPC_POLICE_STRIDE;
      const Byte *sim = v + NPC_POL_SIM;
      float pos[3], vel[3], m2[3];
      if (!npcReadVec3(sim, NPC_SIM_WORLD_M3, pos) ||
          !npcReadVec3(sim, NPC_SIM_LINVEL, vel) ||
          !npcReadVec3(sim, NPC_SIM_WORLD_M2, m2))
        continue;
      float spd = NPC_RD_F(sim, NPC_SIM_SPEED);
      float brk = NPC_RD_F(sim, NPC_SIM_BRAKES);
      if (!npcFinite(spd))
        continue;
      spd = npcAbs(spd);
      if (spd > 180.0f)
        continue;
      const Byte *curLink = npcPtr(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK);
      short pState = NPC_RD_S16(v, NPC_SPLINE_STATE);
      unsigned carFlags = NPC_RD_U(v, NPC_POL_CAR + NPC_CAR_MODEL_CARFLAGS);

      NpcEntry e;
      e.id = npcMakeId(NPC_KIND_POLICE, i);
      e.kind = NPC_KIND_POLICE;
      e.pos[0] = pos[0];
      e.pos[1] = pos[1];
      e.pos[2] = pos[2];
      e.vel[0] = vel[0];
      e.vel[1] = vel[1];
      e.vel[2] = vel[2];
      npcNormXZ(-m2[0], -m2[2], e.heading);
      e.speed = spd;
      e.dist = npcSqrt(npcDistSq3(pPos, pos));
      e.lane = (int)NPC_RD_S16(v, NPC_SPLINE_RAILSET + NPC_RAIL_CURLANE);
      e.numLanes = curLink ? (int)NPC_RD_S16(curLink, NPC_PATH_NUMLANES) : 0;
      e.state = (int)pState;
      e.flags = NPC_VFLAG_HAS_CARSIM;
      if (npcFinite(brk) && brk > 0.1f)
        e.flags |= NPC_VFLAG_BRAKING;
      if (carFlags & NPC_CAR_FLAG_SIREN_ON)
        e.flags |= NPC_VFLAG_SIREN_ON;
      if (pState != 0 && pState != 1 && pState != 2)
        e.flags |= NPC_VFLAG_IN_PURSUIT;
      npcInsertNearest(nearest, &count, &e);
    }
  }

  for (unsigned i = 0; i < count; i++)
    shm->npcs[i] = nearest[i];
  shm->numNpcs = count;
  shm->flags |= NPC_FLAG_TELEMETRY_VALID;
  shm->seq = seq + 2u; /* even => snapshot consistent */
}

/* -------------------------------------------------------------------------
 * Safe bounded command applicator (reverts cleanly to stock AI on timeout)
 * ------------------------------------------------------------------------- */
static float npcStepSpeed(float cur, float target, float brakeBias, float dtSec) {
  float dt = npcClamp(dtSec, 0.0f, 0.1f);
  float tgt = npcClamp(target, 0.0f, NPC_MAX_ABS_SPEED);
  if (!npcFinite(cur))
    return cur;
  if (tgt < cur) {
    float maxDec = brakeBias > 0.90f ? NPC_MAX_EMERG_DECEL : NPC_MAX_DECEL_MPS2;
    float drop = cur - tgt;
    float cap = maxDec * dt;
    return drop > cap ? (cur - cap) : tgt;
  }
  float gain = tgt - cur;
  float cap = NPC_MAX_ACCEL_MPS2 * dt;
  return gain > cap ? (cur + cap) : tgt;
}

static unsigned npcApply(Byte *image, NpcState *st, unsigned nowTick,
                         float dtSec) {
  if (!npcPlausiblePtr(image) || !st)
    return 0u;
  const Byte *mmstate = image + NPC_MMSTATE_RVA;
  if (NPC_RD_I(mmstate, NPC_MMSTATE_GAMESTATE) != -1)
    return 0u;

  Byte *aimap = image + NPC_AIMAP_RVA;
  int nAmb = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_AMBIENTS);
  Byte *ambBase = npcPtr(aimap, NPC_AIMAP_AMBIENTS);
  int nOpp = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_OPPS);
  Byte *oppBase = npcPtr(aimap, NPC_AIMAP_OPPONENTS);
  int nPol = (int)NPC_RD_S16(aimap, NPC_AIMAP_NUM_POLICE);
  Byte *polBase = npcPtr(aimap, NPC_AIMAP_POLICE);

  /* Lease expired or disabled: restore any indicator bits we touched, exit. */
  if (!npcLeaseValid(st, nowTick) || !st->applyEnabled) {
    if (ambBase && nAmb > 0 && nAmb <= NPC_MAX_SCAN_COUNT) {
      for (int i = 0; i < NPC_CACHE_MAX; i++) {
        NpcBaseSlot *slot = &st->base[i];
        if (slot->touchedInd && slot->kind == NPC_KIND_AMBIENT) {
          int idx = (int)(slot->id & 0xffffu);
          if (idx >= 0 && idx < nAmb) {
            Byte *v = ambBase + (unsigned)idx * NPC_AMBIENT_STRIDE;
            Byte *inst = npcPtr(v, NPC_SPLINE_INST);
            if (inst)
              NPC_WR_S16(inst, NPC_INST_INDICATORS) = slot->origInd;
          }
          slot->touchedInd = 0u;
        }
      }
    }
    return 0u;
  }

  unsigned applied = 0u;
  unsigned cmdAge = (unsigned)(nowTick - st->cmdAtTick);
  float dt = npcClamp(dtSec, 0.001f, 0.1f);

  for (int i = 0; i < NPC_MAX; i++) {
    const NpcCmd *cmd = &st->cmds[i];
    if (cmd->id == 0u || cmdAge >= cmd->ttlMs)
      continue;
    int idx = (int)(cmd->id & 0xffffu);

    if (cmd->kind == NPC_KIND_AMBIENT) {
      if (!ambBase || idx < 0 || idx >= nAmb || nAmb > NPC_MAX_SCAN_COUNT)
        continue;
      Byte *v = ambBase + (unsigned)idx * NPC_AMBIENT_STRIDE;
      float curSpd = NPC_RD_F(v, NPC_SPLINE_CURSPEED);
      float curTgt = NPC_RD_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL);
      if (!npcFinite(curSpd) || !npcFinite(curTgt))
        continue;
      if (curSpd < 0.0f || curSpd > 120.0f)
        continue;

      /* Seed non-compounding baseline speed from aiPath::SpeedLimit if valid */
      const Byte *curLink = npcPtr(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK);
      float seed = curTgt > 1.0f ? curTgt : (curSpd > 1.0f ? curSpd : 13.4f);
      if (curLink) {
        float lim = NPC_RD_F(curLink, NPC_PATH_SPEEDLIMIT);
        if (npcFinite(lim) && lim >= 1.0f && lim <= 80.0f)
          seed = lim;
      }
      NpcBaseSlot *slot = npcBaseFind(st, cmd->id, cmd->kind, seed, nowTick);
      if (curLink) {
        float lim = NPC_RD_F(curLink, NPC_PATH_SPEEDLIMIT);
        if (npcFinite(lim) && lim >= 1.0f && lim <= 80.0f)
          slot->baseSpeed = lim;
      }

      float desired = slot->baseSpeed * cmd->targetSpeedScale;
      if (cmd->yieldFlag)
        desired *= 0.65f;
      if (cmd->brakeBias > 0.0f)
        desired *= (1.0f - 0.55f * cmd->brakeBias);
      desired = npcClamp(desired, 0.0f, NPC_MAX_ABS_SPEED);

      float nextSpd = npcStepSpeed(curSpd, desired, cmd->brakeBias, dt);
      NPC_WR_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL) = desired;
      NPC_WR_F(v, NPC_SPLINE_CURSPEED) = nextSpd;
      /* CurAccelFactor < 0 triggers stock brake lights in aiVehicleInstance::Draw */
      float reqAccel = (desired - curSpd) / 0.5f;
      if (cmd->brakeBias > 0.25f && reqAccel > -1.0f)
        reqAccel = -2.0f * cmd->brakeBias;
      NPC_WR_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_ACCEL) =
          npcClamp(reqAccel, -12.0f, 8.0f);

      /* Optional bounded lane nudge when curLink exposes valid lane count */
      if (curLink) {
        int numLanes = (int)NPC_RD_S16(curLink, NPC_PATH_NUMLANES);
        int curLane = (int)NPC_RD_S16(v, NPC_SPLINE_RAILSET + NPC_RAIL_CURLANE);
        if (numLanes >= 2 && numLanes <= 4 && curLane >= 0 &&
            curLane < numLanes) {
          int tgtLane = curLane;
          if (cmd->laneBias < -0.55f && curLane > 0)
            tgtLane = curLane - 1;
          else if (cmd->laneBias > 0.55f && curLane + 1 < numLanes)
            tgtLane = curLane + 1;
          if (tgtLane != curLane)
            NPC_WR_S16(v, NPC_SPLINE_RAILSET + NPC_RAIL_TARGETLANE) =
                (short)tgtLane;

          Byte *inst = npcPtr(v, NPC_SPLINE_INST);
          if (inst && (tgtLane != curLane || cmd->yieldFlag)) {
            if (!slot->touchedInd) {
              slot->origInd = NPC_RD_S16(inst, NPC_INST_INDICATORS);
              slot->touchedInd = 1u;
            }
            /* Note: bit0/bit1 left-vs-right polarity verified UNVERIFIED live;
             * conservative signal toggle marks lane change intent. */
            short ind = tgtLane < curLane ? 1 : (tgtLane > curLane ? 2 : 3);
            NPC_WR_S16(inst, NPC_INST_INDICATORS) = ind;
          } else if (inst && slot->touchedInd) {
            NPC_WR_S16(inst, NPC_INST_INDICATORS) = slot->origInd;
            slot->touchedInd = 0u;
          }
        }
      }
      applied++;
    } else if (cmd->kind == NPC_KIND_OPPONENT) {
      if (!oppBase || idx < 0 || idx >= nOpp || nOpp > 64)
        continue;
      Byte *v = oppBase + (unsigned)idx * NPC_OPPONENT_STRIDE;
      float curTgt = NPC_RD_F(v, NPC_OPP_RAILSET + NPC_RAIL_TARGET_VEL);
      float curSpd = NPC_RD_F(v, NPC_OPP_SIM + NPC_SIM_SPEED);
      if (!npcFinite(curTgt) || !npcFinite(curSpd))
        continue;
      const Byte *curLink = npcPtr(v, NPC_OPP_RAILSET + NPC_RAIL_CUR_LINK);
      float seed = curTgt > 1.0f ? curTgt : (npcAbs(curSpd) > 1.0f ? npcAbs(curSpd) : 25.0f);
      if (curLink) {
        float lim = NPC_RD_F(curLink, NPC_PATH_SPEEDLIMIT);
        if (npcFinite(lim) && lim >= 1.0f && lim <= 80.0f)
          seed = lim;
      }
      NpcBaseSlot *slot = npcBaseFind(st, cmd->id, cmd->kind, seed, nowTick);
      float desired = slot->baseSpeed * cmd->targetSpeedScale;
      if (cmd->yieldFlag)
        desired *= 0.80f;
      NPC_WR_F(v, NPC_OPP_RAILSET + NPC_RAIL_TARGET_VEL) =
          npcClamp(desired, 0.0f, NPC_MAX_ABS_SPEED);
      if (st->applySimBrake && cmd->brakeBias > 0.05f) {
        float brk = NPC_RD_F(v, NPC_OPP_SIM + NPC_SIM_BRAKES);
        if (npcFinite(brk) && cmd->brakeBias > brk)
          NPC_WR_F(v, NPC_OPP_SIM + NPC_SIM_BRAKES) =
              npcClamp(cmd->brakeBias, 0.0f, 0.85f);
      }
      applied++;
    } else if (cmd->kind == NPC_KIND_POLICE) {
      if (!polBase || idx < 0 || idx >= nPol || nPol > 64)
        continue;
      Byte *v = polBase + (unsigned)idx * NPC_POLICE_STRIDE;
      float curTgt = NPC_RD_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL);
      float curSpd = NPC_RD_F(v, NPC_POL_SIM + NPC_SIM_SPEED);
      if (!npcFinite(curTgt) || !npcFinite(curSpd))
        continue;
      const Byte *curLink = npcPtr(v, NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK);
      float seed = curTgt > 1.0f ? curTgt : (npcAbs(curSpd) > 1.0f ? npcAbs(curSpd) : 22.0f);
      if (curLink) {
        float lim = NPC_RD_F(curLink, NPC_PATH_SPEEDLIMIT);
        if (npcFinite(lim) && lim >= 1.0f && lim <= 80.0f)
          seed = lim;
      }
      NpcBaseSlot *slot = npcBaseFind(st, cmd->id, cmd->kind, seed, nowTick);
      float aggrMult = 0.88f + 0.06f * (float)cmd->aggression; /* 0.88..1.12 */
      float desired = npcClamp(slot->baseSpeed * cmd->targetSpeedScale * aggrMult,
                               0.0f, NPC_MAX_ABS_SPEED);
      if (cmd->yieldFlag)
        desired *= 0.70f;
      NPC_WR_F(v, NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL) = desired;
      if (st->applySimBrake && cmd->brakeBias > 0.05f) {
        float brk = NPC_RD_F(v, NPC_POL_SIM + NPC_SIM_BRAKES);
        if (npcFinite(brk) && cmd->brakeBias > brk)
          NPC_WR_F(v, NPC_POL_SIM + NPC_SIM_BRAKES) =
              npcClamp(cmd->brakeBias, 0.0f, 0.85f);
      }
      applied++;
    }
  }
  return applied;
}

#endif /* NPC_BRIDGE_H */
