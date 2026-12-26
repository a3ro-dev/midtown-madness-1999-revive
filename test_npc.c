/*
 * test_npc.c - Host verification for freestanding npc_bridge.h
 * Build: gcc -O2 -Wall -Wextra -Werror -DNPC_HOST_TEST test_npc.c -o build/test_npc
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "npc_bridge.h"

static Byte arena[0x400000]; /* 4 MiB synthetic flat 32-bit Open1560 memory */

static void wrF(unsigned off, float v) { memcpy(arena + off, &v, 4); }
static void wrI(unsigned off, int v) { memcpy(arena + off, &v, 4); }
static void wrU(unsigned off, unsigned v) { memcpy(arena + off, &v, 4); }
static void wrS16(unsigned off, short v) { memcpy(arena + off, &v, 2); }
static void wrVec3(unsigned off, float x, float y, float z) {
  wrF(off, x);
  wrF(off + 4, y);
  wrF(off + 8, z);
}

static int approx(float a, float b, float eps) {
  return fabsf(a - b) <= eps;
}

int main(void) {
  memset(arena, 0, sizeof(arena));
  npcSetTestArena(arena, sizeof(arena));

  /* Struct size invariants matching npc_director.py */
  assert(sizeof(NpcShm) == 2048u);
  assert(sizeof(NpcEntry) == 64u);
  assert(sizeof(NpcCmd) == 32u);

  /* Layout regions in synthetic Open1560 image (RVAs shifted so all fit in 4 MiB) */
  const unsigned baseOff = 0x1000u;
  Byte *image = arena + baseOff;
  const unsigned mmstate = baseOff + NPC_MMSTATE_RVA;
  const unsigned aimap = baseOff + NPC_AIMAP_RVA;

  /* Place entity arrays in low safe arena offsets below 0x100000 */
  const unsigned playerSimOff = 0x20000u;
  const unsigned ambArrOff = 0x30000u;
  const unsigned oppArrOff = 0x40000u;
  const unsigned polArrOff = 0x50000u;
  const unsigned pathOff = 0x60000u;
  const unsigned mat0Off = 0x61000u;
  const unsigned mat1Off = 0x61100u;
  const unsigned inst0Off = 0x62000u;
  const unsigned inst1Off = 0x62100u;

  /* MMSTATE: Running (-1), Rain (2), Night (3), DashView (1) */
  wrI(mmstate + NPC_MMSTATE_GAMESTATE, -1);
  wrU(mmstate + NPC_MMSTATE_WEATHER, 2u);
  wrU(mmstate + NPC_MMSTATE_TIMEOFDAY, 3u);
  arena[mmstate + NPC_MMSTATE_DASHVIEW] = 1;

  /* Player facing -Z (ICS.World.m2 = (0,0,1)) at origin, 20 m/s */
  wrVec3(playerSimOff + NPC_SIM_WORLD_M2, 0.0f, 0.0f, 1.0f);
  wrVec3(playerSimOff + NPC_SIM_WORLD_M3, 0.0f, 0.0f, 0.0f);
  wrVec3(playerSimOff + NPC_SIM_LINVEL, 0.0f, 0.0f, -20.0f);
  wrF(playerSimOff + NPC_SIM_SPEED, 20.0f);
  wrF(playerSimOff + NPC_SIM_BRAKES, 0.25f);
  wrF(playerSimOff + NPC_SIM_STEERING, 0.10f);
  wrF(playerSimOff + NPC_SIM_THROTTLE, 0.60f);
  wrI(playerSimOff + NPC_SIM_HORNPLAYING, 1);

  /* Shared aiPath: 2 lanes, SpeedLimit = 20 m/s */
  wrS16(pathOff + NPC_PATH_ID, 42);
  wrS16(pathOff + NPC_PATH_NUMLANES, 2);
  wrF(pathOff + NPC_PATH_SPEEDLIMIT, 20.0f);

  /* AIMAP counts & pointers */
  wrU(aimap + NPC_AIMAP_AMBIENTS, ambArrOff);
  wrS16(aimap + NPC_AIMAP_NUM_AMBIENTS, 2);
  wrU(aimap + NPC_AIMAP_OPPONENTS, oppArrOff);
  wrS16(aimap + NPC_AIMAP_NUM_OPPS, 1);
  wrU(aimap + NPC_AIMAP_POLICE, polArrOff);
  wrS16(aimap + NPC_AIMAP_NUM_POLICE, 1);

  /* Ambient 0: 15m ahead, CurSpeed 27.8 m/s (100 km/h), lane 0, braking */
  unsigned a0 = ambArrOff;
  wrU(a0 + NPC_SPLINE_MATRIX, mat0Off);
  wrU(a0 + NPC_SPLINE_INST, inst0Off);
  wrVec3(mat0Off + NPC_MAT_M2, 0.0f, 0.0f, 1.0f);
  wrVec3(mat0Off + NPC_MAT_M3, 0.0f, 0.0f, -15.0f);
  wrF(a0 + NPC_SPLINE_CURSPEED, 27.8f);
  wrS16(a0 + NPC_SPLINE_STATE, 1);
  wrU(a0 + NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK, pathOff);
  wrS16(a0 + NPC_SPLINE_RAILSET + NPC_RAIL_CURLANE, 0);
  wrS16(a0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGETLANE, 0);
  wrF(a0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL, 20.0f);
  wrF(a0 + NPC_SPLINE_RAILSET + NPC_RAIL_CUR_ACCEL, -1.5f);
  wrS16(inst0Off + NPC_INST_INDICATORS, 1);

  /* Ambient 1: 80m ahead with NaN speed (must be skipped safely!) */
  unsigned a1 = ambArrOff + NPC_AMBIENT_STRIDE;
  wrU(a1 + NPC_SPLINE_MATRIX, mat1Off);
  wrU(a1 + NPC_SPLINE_INST, inst1Off);
  wrVec3(mat1Off + NPC_MAT_M2, 0.0f, 0.0f, 1.0f);
  wrVec3(mat1Off + NPC_MAT_M3, 0.0f, 0.0f, -80.0f);
  wrF(a1 + NPC_SPLINE_CURSPEED, NAN);

  /* Opponent 0: 30m ahead, Semi, 30 m/s */
  unsigned o0 = oppArrOff;
  wrVec3(o0 + NPC_OPP_SIM + NPC_SIM_WORLD_M2, 0.0f, 0.0f, 1.0f);
  wrVec3(o0 + NPC_OPP_SIM + NPC_SIM_WORLD_M3, 3.0f, 0.0f, -30.0f);
  wrVec3(o0 + NPC_OPP_SIM + NPC_SIM_LINVEL, 0.0f, 0.0f, -30.0f);
  wrF(o0 + NPC_OPP_SIM + NPC_SIM_SPEED, 30.0f);
  wrF(o0 + NPC_OPP_SIM + NPC_SIM_BRAKES, 0.0f);
  wrS16(o0 + NPC_OPP_IS_SEMI, 1);
  wrF(o0 + NPC_OPP_RAILSET + NPC_RAIL_TARGET_VEL, 25.0f);
  wrU(o0 + NPC_OPP_RAILSET + NPC_RAIL_CUR_LINK, pathOff);

  /* Police 0: 25m behind, State=4 (InPersuit), siren ON */
  unsigned p0 = polArrOff;
  wrVec3(p0 + NPC_POL_SIM + NPC_SIM_WORLD_M2, 0.0f, 0.0f, 1.0f);
  wrVec3(p0 + NPC_POL_SIM + NPC_SIM_WORLD_M3, -2.0f, 0.0f, 25.0f);
  wrVec3(p0 + NPC_POL_SIM + NPC_SIM_LINVEL, 0.0f, 0.0f, -32.0f);
  wrF(p0 + NPC_POL_SIM + NPC_SIM_SPEED, 32.0f);
  wrF(p0 + NPC_POL_SIM + NPC_SIM_BRAKES, 0.25f);
  wrS16(p0 + NPC_SPLINE_STATE, 4);
  wrU(p0 + NPC_POL_CAR + NPC_CAR_MODEL_CARFLAGS, NPC_CAR_FLAG_SIREN_ON);
  wrF(p0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL, 24.0f);
  wrU(p0 + NPC_SPLINE_RAILSET + NPC_RAIL_CUR_LINK, pathOff);

  /* 1. Test read-only telemetry collection & nearest sorting */
  NpcShm shm;
  memset(&shm, 0, sizeof(shm));
  npcCollect(image, arena + playerSimOff, NPC_PFLAG_SIG_LEFT, 1000u, 0u, &shm);
  assert(shm.magic == NPC_MAGIC);
  assert((shm.seq & 1u) == 0u);
  assert((shm.flags & NPC_FLAG_TELEMETRY_VALID) != 0u);
  assert(shm.weather == 2u && shm.timeOfDay == 3u && shm.dashView == 1u);
  assert(shm.pFlags == (NPC_PFLAG_SIG_LEFT | NPC_PFLAG_HORN));
  assert(approx(shm.pForward[2], -1.0f, 1e-4f));
  assert(shm.totalAmbient == 2u && shm.totalOpponent == 1u && shm.totalPolice == 1u);
  assert(shm.numNpcs == 3u); /* NaN ambient skipped! */
  assert(shm.npcs[0].id == npcMakeId(NPC_KIND_AMBIENT, 0));
  assert(shm.npcs[0].flags & NPC_VFLAG_BRAKING);
  assert(shm.npcs[0].flags & NPC_VFLAG_IND_BIT0);
  assert(shm.npcs[1].id == npcMakeId(NPC_KIND_POLICE, 0));
  assert(shm.npcs[1].flags & NPC_VFLAG_IN_PURSUIT);
  assert(shm.npcs[1].flags & NPC_VFLAG_SIREN_ON);
  assert(shm.npcs[1].flags & NPC_VFLAG_BRAKING);
  assert(shm.npcs[2].id == npcMakeId(NPC_KIND_OPPONENT, 0));
  assert(shm.npcs[2].flags & NPC_VFLAG_IS_SEMI);

  /* 2. Test bounds clamping, NaN command rejection, non-compounding base speed */
  NpcState st;
  npcStateInit(&st);
  shm.flags |= NPC_FLAG_DIRECTOR_ACTIVE | NPC_FLAG_APPLY_ENABLED | NPC_FLAG_APPLY_SIM_BRAKE;
  shm.leaseMs = 1500u;
  /* cmd 0: extreme targetSpeedScale=99 -> clamped to 1.35; laneBias=1.0 -> lane 1 */
  shm.cmds[0].id = npcMakeId(NPC_KIND_AMBIENT, 0);
  shm.cmds[0].kind = NPC_KIND_AMBIENT;
  shm.cmds[0].targetSpeedScale = 99.0f;
  shm.cmds[0].brakeBias = 0.0f;
  shm.cmds[0].laneBias = 1.0f;
  shm.cmds[0].yieldFlag = 0u;
  shm.cmds[0].aggression = 4u;
  /* cmd 1: NaN -> rejected cleanly */
  shm.cmds[1].id = npcMakeId(NPC_KIND_OPPONENT, 0);
  shm.cmds[1].kind = NPC_KIND_OPPONENT;
  shm.cmds[1].targetSpeedScale = NAN;
  /* cmd 2: Police pursuit command */
  shm.cmds[2].id = npcMakeId(NPC_KIND_POLICE, 0);
  shm.cmds[2].kind = NPC_KIND_POLICE;
  shm.cmds[2].targetSpeedScale = 1.35f;
  shm.cmds[2].aggression = 4u;
  shm.cmdSeq = 1u;

  npcPollCmds(&st, &shm, 1000u);
  unsigned app = npcApply(image, &st, 1000u, 0.05f);
  assert(app == 2u);
  float tgt0 = 0.0f;
  memcpy(&tgt0, arena + a0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL, 4);
  assert(approx(tgt0, 20.0f * 1.35f, 1e-3f)); /* 27.0 m/s */
  /* Non-compounding check: calling again produces identical 27.0 m/s! */
  app = npcApply(image, &st, 1050u, 0.05f);
  assert(app == 2u);
  memcpy(&tgt0, arena + a0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGET_VEL, 4);
  assert(approx(tgt0, 27.0f, 1e-3f));
  short tlane = 0;
  memcpy(&tlane, arena + a0 + NPC_SPLINE_RAILSET + NPC_RAIL_TARGETLANE, 2);
  assert(tlane == 1);
  short indNow = 0;
  memcpy(&indNow, arena + inst0Off + NPC_INST_INDICATORS, 2);
  assert(indNow == 2); /* lane-change indicator engaged */

  /* 3. Emergency decel cap: command hard stop from 27.0 m/s (~97 km/h) */
  shm.cmds[0].targetSpeedScale = 0.35f;
  shm.cmds[0].brakeBias = 1.0f;
  shm.cmds[0].yieldFlag = 1u;
  shm.cmdSeq = 2u;
  npcPollCmds(&st, &shm, 1100u);
  npcApply(image, &st, 1100u, 0.05f);
  float spdAfter = 0.0f;
  memcpy(&spdAfter, arena + a0 + NPC_SPLINE_CURSPEED, 4);
  /* Must drop by exactly 12.0 * 0.05 = 0.6 m/s (27.0 -> 26.4, never teleport to 0!) */
  assert(approx(spdAfter, 26.4f, 0.01f));

  /* 4. Lease expiry (1500 ms later): stops applying & restores orig indicator */
  app = npcApply(image, &st, 2700u, 0.05f);
  assert(app == 0u);
  memcpy(&indNow, arena + inst0Off + NPC_INST_INDICATORS, 2);
  assert(indNow == 1); /* restored to original stock indicator */

  /* 5. Game state != -1 disables collection & application cleanly */
  wrI(mmstate + NPC_MMSTATE_GAMESTATE, 0);
  npcCollect(image, arena + playerSimOff, 0u, 2800u, 0u, &shm);
  assert((shm.flags & NPC_FLAG_TELEMETRY_VALID) == 0u);
  assert(npcApply(image, &st, 1150u, 0.05f) == 0u);

  printf("PASS test_npc.c: all layout, telemetry, clamp, non-compounding, decel-cap, lease-expiry checks passed.\n");
  return 0;
}
