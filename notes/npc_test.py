#!/usr/bin/env python3
"""Host test suite for ai_overlay.h and npc.py.

Run:
    python3 notes/npc_test.py
"""
from __future__ import annotations

import json
import math
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

import npc  # noqa: E402

C_HARNESS = r"""
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define AI_OVERLAY_HOST_TEST
#include "ai_overlay.h"

static void make_straight(AioPathPt *pts, int n, float step, float speed_lim) {
  for (int i = 0; i < n; i++) {
    pts[i].x = 0.0f;
    pts[i].z = -(float)i * step; /* driving north (-Z) */
    pts[i].speedLimit = speed_lim;
    pts[i].curvature = 0.0f;
    pts[i].roadHalfW = 7.0f;
    pts[i].laneOffset = 1.75f; /* right lane (+X when facing -Z) */
  }
}

static void make_right_curve(AioPathPt *pts, int n, float radius, float speed_lim) {
  /* Quarter-circle bending RIGHT (+X) from heading -Z toward +X. */
  float dth = (1.5707963f) / (float)(n - 1);
  for (int i = 0; i < n; i++) {
    float th = dth * (float)i;
    pts[i].x = radius * (1.0f - cosf(th));
    pts[i].z = -radius * sinf(th);
    pts[i].speedLimit = speed_lim;
    pts[i].curvature = 1.0f / radius; /* + = bends right */
    pts[i].roadHalfW = 7.0f;
    pts[i].laneOffset = 0.0f;
  }
}

/* Simple kinematic bicycle simulator to verify closed-loop stability. */
static void step_bicycle(AioPose *ego, const AioCmd *cmd, float wb, float dt) {
  float a = cmd->throttle * 5.0f - cmd->brakes * 9.0f;
  ego->speed += a * dt;
  if (ego->speed < 0.0f) ego->speed = 0.0f;
  /* Positive steering => right turn => yawRate < 0 (Open1560 sign convention). */
  float delta_right = cmd->steering * 0.55f;
  float yaw_rate = -(ego->speed / wb) * tanf(delta_right);
  ego->yawRate = yaw_rate;
  /* Rotate forward (fx, fz) around +Y by +yaw_rate*dt (CCW = left).
     With +Y up, x' = x*c + z*s, z' = -x*s + z*c (check: fwd=(0,-1), th=+pi/2 => (-1,0) = -X left!). */
  float c = cosf(yaw_rate * dt), s = sinf(yaw_rate * dt);
  float nfx = ego->fx * c + ego->fz * s;
  float nfz = -ego->fx * s + ego->fz * c;
  float nl = sqrtf(nfx * nfx + nfz * nfz);
  ego->fx = nfx / nl;
  ego->fz = nfz / nl;
  ego->x += ego->fx * ego->speed * dt;
  ego->z += ego->fz * ego->speed * dt;
}

static void test_math_helpers(void) {
  assert(fabsf(aioSqrt(0.0f) - 0.0f) < 1e-5f);
  assert(fabsf(aioSqrt(2.0f) - sqrtf(2.0f)) < 1e-5f);
  assert(fabsf(aioSqrt(144.0f) - 12.0f) < 1e-4f);
  assert(fabsf(aioAtan2(1.0f, 0.0f) - 1.5707963f) < 1e-3f);
  assert(fabsf(aioAtan2(-1.0f, 1.0f) - atan2f(-1.0f, 1.0f)) < 1e-3f);
  assert(fabsf(aioAtan2(1.0f, -1.0f) - atan2f(1.0f, -1.0f)) < 1e-3f);
  assert(fabsf(aioWrapPi(3.5f) - (3.5f - 6.2831853f)) < 1e-4f);
}

static void test_steering_sign_and_lane_keep(void) {
  AioPathPt pts[20];
  make_straight(pts, 20, 10.0f, 14.0f);
  AioParams par;
  aioDefaultParams(&par, AIO_MODE_TRAFFIC);
  AioTactics tac;
  aioDefaultTactics(&tac, AIO_MODE_TRAFFIC);
  AioNpcState st;
  aioInitState(&st, 42);
  st.laneOffsetNow = 1.75f;
  st.targetLaneOffset = 1.75f;
  AioLightState light = {AIO_LIGHT_GREEN, 100.0f, 0.0f};
  AioCmd cmd;

  /* Vehicle is 1.2m LEFT of target lane (x=0.55 vs lane x=1.75) => must steer RIGHT (+). */
  AioPose ego = {0.55f, -20.0f, 0.0f, -1.0f, 10.0f, 0.0f, 2.2f, 0.95f};
  aioStep(&ego, pts, 20, NULL, 0, &light, &par, &tac, &st, 0.02f, &cmd);
  assert(cmd.steering > 0.01f);
  assert(cmd.lateralError < -1.0f);

  /* Closed-loop settle to lane center. */
  for (int i = 0; i < 400; i++) {
    aioStep(&ego, pts, 20, NULL, 0, &light, &par, &tac, &st, 0.02f, &cmd);
    step_bicycle(&ego, &cmd, par.wheelbase, 0.02f);
  }
  assert(fabsf(ego.x - 1.75f) < 0.15f);
  assert(fabsf(ego.speed - 14.0f) < 1.5f);
}

static void test_red_light_hard_stop_even_with_max_aggression(void) {
  AioPathPt pts[20];
  make_straight(pts, 20, 10.0f, 14.0f);
  AioParams par;
  aioDefaultParams(&par, AIO_MODE_TRAFFIC);
  AioTactics tac;
  aioDefaultTactics(&tac, AIO_MODE_TRAFFIC);
  /* Adversarial D3 biases: max aggression, yellowCommit=1, speedScale=1.25. */
  tac.aggression = 1.0f;
  tac.yellowCommit = 1.0f;
  tac.speedScale = 1.25f;
  AioNpcState st;
  aioInitState(&st, 7);
  st.laneOffsetNow = 1.75f;
  AioPose ego = {1.75f, 0.0f, 0.0f, -1.0f, 12.0f, 0.0f, 2.2f, 0.95f};
  float stopLineZ = -42.0f;
  AioCmd cmd;
  for (int i = 0; i < 500; i++) {
    AioLightState light = {AIO_LIGHT_RED, ego.z - stopLineZ, 0.0f};
    aioStep(&ego, pts, 20, NULL, 0, &light, &par, &tac, &st, 0.02f, &cmd);
    step_bicycle(&ego, &cmd, par.wheelbase, 0.02f);
  }
  /* Front bumper must not cross the stop line. */
  assert(ego.z - ego.halfLen >= stopLineZ - 0.5f);
  assert(ego.speed < 0.5f);
  assert(cmd.reason & AIO_REASON_STOP_LIGHT);
}

static void test_crosswalk_and_idm_following(void) {
  AioPathPt pts[20];
  make_straight(pts, 20, 10.0f, 15.0f);
  AioParams par;
  aioDefaultParams(&par, AIO_MODE_TRAFFIC);
  AioTactics tac;
  aioDefaultTactics(&tac, AIO_MODE_TRAFFIC);
  AioNpcState st;
  aioInitState(&st, 11);
  st.laneOffsetNow = 1.75f;
  AioPose ego = {1.75f, 0.0f, 0.0f, -1.0f, 14.0f, 0.0f, 2.2f, 0.95f};
  AioObstacle lead = {1.75f, -20.0f, 0.0f, -5.0f, 2.2f, 0.95f, 0, 1, 0};
  AioLightState green = {AIO_LIGHT_GREEN, 120.0f, 0.0f};
  AioCmd cmd;
  float minGap = 999.0f;
  for (int i = 0; i < 400; i++) {
    aioStep(&ego, pts, 20, &lead, 1, &green, &par, &tac, &st, 0.02f, &cmd);
    step_bicycle(&ego, &cmd, par.wheelbase, 0.02f);
    lead.z += lead.vz * 0.02f;
    float gap = (ego.z - lead.z) - (ego.halfLen + lead.halfLen);
    if (gap < minGap) minGap = gap;
  }
  assert(minGap > 1.5f); /* never rear-ends lead car */
  assert(fabsf(ego.speed - 5.0f) < 1.5f);

  /* Busy crosswalk ahead at urban cruise speed triggers braking and full stop before line. */
  ego.z = 0.0f;
  ego.speed = 13.0f;
  float cwLineZ = -24.0f;
  AioLightState cw = {AIO_LIGHT_CROSSWALK, 24.0f, 1.0f};
  aioStep(&ego, pts, 20, NULL, 0, &cw, &par, &tac, &st, 0.02f, &cmd);
  assert(cmd.reason & AIO_REASON_CROSSWALK);
  assert(cmd.brakes > 0.0f && cmd.desiredAccel < 0.0f);
  for (int i = 0; i < 400; i++) {
    cw.distToStop = ego.z - cwLineZ;
    aioStep(&ego, pts, 20, NULL, 0, &cw, &par, &tac, &st, 0.02f, &cmd);
    step_bicycle(&ego, &cmd, par.wheelbase, 0.02f);
  }
  assert(ego.z - ego.halfLen >= cwLineZ - 0.5f);
  assert(ego.speed < 0.5f);
}

static void test_race_curve_overtake_and_no_rubber_band(void) {
  AioPathPt curve[40];
  make_right_curve(curve, 40, 45.0f, 52.0f);
  AioParams par;
  aioDefaultParams(&par, AIO_MODE_RACE);
  AioTactics pro, rookie;
  aioDefaultTactics(&pro, AIO_MODE_RACE);
  aioDefaultTactics(&rookie, AIO_MODE_RACE);
  pro.skill = 0.95f;
  pro.mistakeRate = 0.0f;
  rookie.skill = 0.25f;
  rookie.mistakeRate = 4.0f;
  AioNpcState stPro, stRook;
  aioInitState(&stPro, 1);
  aioInitState(&stRook, 2);
  AioPose p1 = {0.0f, 0.0f, 0.0f, -1.0f, 45.0f, 0.0f, 2.2f, 0.95f};
  AioCmd cPro, cRook;
  aioStep(&p1, curve, 40, NULL, 0, NULL, &par, &pro, &stPro, 0.02f, &cPro);
  aioStep(&p1, curve, 40, NULL, 0, NULL, &par, &rookie, &stRook, 0.02f, &cRook);
  assert(cPro.reason & AIO_REASON_CORNER_BRAKE);
  assert(cPro.steering > 0.0f); /* curve bends right => +steer */
  assert(cPro.targetSpeed >= cRook.targetSpeed - 0.1f); /* skill spread, no boost */
  assert(cPro.brakes > 0.2f);

  /* Overtake on straight: left lane clear, right lane blocked => must pick left (+ind=1). */
  AioPathPt str[25];
  make_straight(str, 25, 10.0f, 50.0f);
  for (int i = 0; i < 25; i++) str[i].laneOffset = 0.0f;
  AioNpcState stOv;
  aioInitState(&stOv, 99);
  AioPose ego = {0.0f, -10.0f, 0.0f, -1.0f, 38.0f, 0.0f, 2.2f, 0.95f};
  AioObstacle obs[2] = {
      {0.0f, -28.0f, 0.0f, -24.0f, 2.2f, 0.95f, 0, 0, 0},   /* slower car ahead */
      {3.5f, -20.0f, 0.0f, -30.0f, 2.2f, 0.95f, 1, 0, 0},   /* player blocking right lane */
  };
  AioCmd cOv;
  aioStep(&ego, str, 25, obs, 2, NULL, &par, &pro, &stOv, 0.02f, &cOv);
  assert(cOv.overtaking == 1);
  assert(cOv.desiredLaneOff < -2.0f);
  assert(cOv.indicators == AIO_IND_LEFT);
}

static void test_traffic_yield_and_restore(void) {
  AioPathPt pts[20];
  make_straight(pts, 20, 10.0f, 15.0f);
  for (int i = 0; i < 20; i++) pts[i].laneOffset = 0.0f;
  AioParams par;
  aioDefaultParams(&par, AIO_MODE_TRAFFIC);
  AioTactics tac;
  aioDefaultTactics(&tac, AIO_MODE_TRAFFIC);
  tac.yieldToPlayer = 1;
  tac.courtesy = 0.9f;
  AioNpcState st;
  aioInitState(&st, 33);
  AioPose ego = {0.0f, -50.0f, 0.0f, -1.0f, 13.0f, 0.0f, 2.2f, 0.95f};
  AioObstacle player = {0.0f, -28.0f, 0.0f, -32.0f, 2.2f, 0.95f, 1, 0, 0};
  AioCmd cmd;
  aioStep(&ego, pts, 20, &player, 1, NULL, &par, &tac, &st, 0.02f, &cmd);
  assert(cmd.yielding == 1);
  assert(cmd.desiredLaneOff > 1.0f);
  assert(cmd.indicators == AIO_IND_RIGHT);

  /* Override & clean restore check on fake mmCarSim buffer. */
  static Byte sim[8192];
  memset(sim, 0, sizeof(sim));
  *(float *)(sim + AIO_SIM_STEERING) = 0.33f;
  *(float *)(sim + AIO_SIM_BRAKES) = 0.12f;
  *(float *)(sim + AIO_SIM_THROTTLE) = 0.77f;
  aioApplyToCarSim(sim, &st, &cmd);
  assert(fabsf(*(float *)(sim + AIO_SIM_STEERING) - cmd.steering) < 1e-6f);
  assert(fabsf(*(float *)(sim + AIO_SIM_BRAKES) - cmd.brakes) < 1e-6f);
  assert(fabsf(*(float *)(sim + AIO_SIM_THROTTLE) - cmd.throttle) < 1e-6f);
  aioRestoreCarSim(sim, &st);
  assert(fabsf(*(float *)(sim + AIO_SIM_STEERING) - 0.33f) < 1e-6f);
  assert(fabsf(*(float *)(sim + AIO_SIM_BRAKES) - 0.12f) < 1e-6f);
  assert(fabsf(*(float *)(sim + AIO_SIM_THROTTLE) - 0.77f) < 1e-6f);

  /* Override & clean restore check on fake aiVehicleAmbient + aiVehicleInstance. */
  static Byte amb[320];
  static Byte inst[64];
  memset(amb, 0, sizeof(amb));
  memset(inst, 0, sizeof(inst));
  *(Byte **)(amb + AIO_AMB_INST) = inst;
  *(float *)(amb + AIO_AMB_CUR_SPEED) = 11.5f;
  *(short *)(inst + AIO_INST_INDICATORS) = 0;
  aioApplyToAmbient(amb, &st, &cmd);
  assert(fabsf(*(float *)(amb + AIO_AMB_CUR_SPEED) - cmd.targetSpeed) < 1e-6f);
  assert(fabsf(*(float *)(amb + AIO_AMB_RAIL_TARGET_VEL) - cmd.targetSpeed) < 1e-6f);
  assert(*(short *)(inst + AIO_INST_INDICATORS) == (short)cmd.indicators);
  aioRestoreAmbient(amb, &st);
  assert(fabsf(*(float *)(amb + AIO_AMB_CUR_SPEED) - 11.5f) < 1e-6f);
  assert(*(short *)(inst + AIO_INST_INDICATORS) == 0);
}

int main(void) {
  test_math_helpers();
  test_steering_sign_and_lane_keep();
  test_red_light_hard_stop_even_with_max_aggression();
  test_crosswalk_and_idm_following();
  test_race_curve_overtake_and_no_rubber_band();
  test_traffic_yield_and_restore();
  printf("ai_overlay.h: ALL 6 TEST SUITES PASSED\n");
  return 0;
}
"""


def test_c_overlay() -> None:
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "test_aio.c"
        exe = Path(td) / "test_aio"
        src.write_text(C_HARNESS)
        subprocess.run(
            ["gcc", "-O2", "-Wall", "-Wextra", "-Werror", f"-I{ROOT}", str(src), "-lm", "-o", str(exe)],
            check=True,
        )
        out = subprocess.check_output([str(exe)], text=True).strip()
        print(out)

        # Optional freestanding 32-bit Windows DLL compile check if clang is installed.
        if shutil.which("clang"):
            stub = Path(td) / "freestand_check.c"
            obj = Path(td) / "freestand_check.obj"
            stub.write_text(
                'typedef unsigned char Byte; typedef unsigned U;\n'
                '#include "ai_overlay.h"\n'
                'void aio_check_dummy(AioPose *e, AioPathPt *p, int n, AioParams *pa, AioTactics *t, AioNpcState *s, AioCmd *c) {\n'
                '  aioStep(e, p, n, 0, 0, 0, pa, t, s, 0.016f, c);\n'
                '  aioApplyToCarSim(0, s, c); aioRestoreCarSim(0, s);\n'
                '  aioApplyToAmbient(0, s, c); aioRestoreAmbient(0, s);\n'
                '}\n'
            )
            r = subprocess.run(
                [
                    "clang", "--target=i686-windows-msvc", "-Os", "-ffreestanding",
                    "-fno-stack-protector", "-Wall", "-Wextra", f"-I{ROOT}",
                    "-c", str(stub), "-o", str(obj),
                ],
                capture_output=True, text=True,
            )
            if r.returncode == 0:
                print("ai_overlay.h: i686-windows-msvc freestanding check PASSED")
            else:
                print("ai_overlay.h: clang freestanding check FAILED:\n" + r.stderr)
                raise AssertionError("freestanding compile failed")


def test_npc_safety_and_gating() -> None:
    # Adversarial D3 output: tries to push assertive pace at a red light.
    obs_red = {
        "npc_id": "t1", "role": "traffic", "district": "downtown",
        "speed_kmh": 40, "speed_limit_kmh": 50, "light": "red",
        "dist_to_stop_m": 15, "left_lane_clear": True, "right_lane_clear": True,
    }
    base = npc.deterministic_fallback(obs_red)
    ans_bad = {"answers": {"a": {"choice": "assertive", "confidence": 0.92}}}
    res = npc.apply_d3_answer(base, "traffic", ans_bad, obs_red, min_conf=0.25)
    assert res.tactic == "stop_compliance"
    assert res.yellow_commit == 0.0
    assert res.safety_clamped is True

    # Adversarial D3 output: race overtake into occupied left lane => clamped!
    obs_race = {
        "npc_id": "r1", "role": "race", "speed_kmh": 150, "gap_ahead_m": 10,
        "left_lane_clear": False, "right_lane_clear": True, "dist_to_corner_m": 150,
    }
    base_r = npc.deterministic_fallback(obs_race)
    ans_inv = {"answers": {"t": {"choice": "pass_l", "confidence": 0.85}}}
    res_r = npc.apply_d3_answer(base_r, "race", ans_inv, obs_race, min_conf=0.25)
    assert res_r.tactic == "overtake_right"
    assert res_r.overtake_bias > 0.0
    assert res_r.safety_clamped is True

    # Low-confidence D3 answer => gated back to deterministic fallback.
    ans_low = {"answers": {"t": {"choice": "pass_r", "confidence": 0.08}}}
    res_g = npc.apply_d3_answer(npc.deterministic_fallback(obs_race), "race", ans_low, obs_race, min_conf=0.25)
    assert res_g.source == "d3_gated_fallback"
    assert res_g.no_rubber_band == 1

    # Blocked incident with zero clear lanes => forced hazard_stop.
    obs_inc = {"npc_id": "i1", "role": "traffic", "incident_ahead": True,
               "left_lane_clear": False, "right_lane_clear": False}
    ans_inc = {"answers": {"i": {"choice": "detour_l", "confidence": 0.99}}}
    res_i = npc.apply_d3_answer(npc.deterministic_fallback(obs_inc), "incident", ans_inc, obs_inc, min_conf=0.25)
    assert res_i.emergency_stop == 1
    assert res_i.speed_scale == 0.0
    assert res_i.tactic == "hazard_stop"
    print("npc.py: safety clamps & confidence gating PASSED")


def test_async_nonblocking_and_circuit_breaker() -> None:
    # Start a slow stub HTTP server (~200ms) to prove request_and_get never stalls.
    class SlowHandler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_POST(self):
            n = int(self.headers.get("Content-Length") or 0)
            _ = self.rfile.read(n)
            time.sleep(0.18)
            body = json.dumps({"answers": {"a": {"choice": "yield", "confidence": 0.72}}}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    srv = HTTPServer(("127.0.0.1", 0), SlowHandler)
    port = srv.server_address[1]
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    eng = npc.NpcTacticsEngine(url=f"http://127.0.0.1:{port}/v1/systemone", timeout=0.6, npc_ttl_s=2.0)
    try:
        obs = {"npc_id": "a1", "role": "traffic", "district": "downtown",
               "speed_kmh": 40, "speed_limit_kmh": 50, "player_closing": True, "right_lane_clear": True}
        t0 = time.perf_counter()
        first = eng.request_and_get(obs)
        dt_ms = (time.perf_counter() - t0) * 1000.0
        assert dt_ms < 20.0, f"request_and_get blocked for {dt_ms:.1f}ms"
        assert first.source == "fallback"
        time.sleep(0.32)
        cached = eng.request_and_get(obs)
        assert cached.source == "d3"
        assert cached.tactic == "yield_right"
        assert eng.stats["d3_ok"] >= 1
        # Even cached D3 decision must obey a NEW red light in live obs!
        obs_now_red = dict(obs, light="red", dist_to_stop_m=12.0)
        red_res = eng.request_and_get(obs_now_red)
        assert red_res.tactic == "stop_compliance"
        assert red_res.safety_clamped is True
    finally:
        eng.close()
        srv.shutdown()

    # Circuit breaker opens cleanly on unreachable port.
    eng_dead = npc.NpcTacticsEngine(url="http://127.0.0.1:1/v1/systemone", timeout=0.1)
    try:
        for i in range(6):
            r = eng_dead.request_and_get({"npc_id": f"d{i}", "role": "traffic"})
            assert r.source == "fallback"
            time.sleep(0.05)
        assert eng_dead.stats["d3_err"] >= 3
        assert eng_dead.client is not None and eng_dead.client.is_circuit_open()
    finally:
        eng_dead.close()
    print("npc.py: async non-blocking cache & circuit breaker PASSED")


def test_offline_scenarios() -> None:
    rows = npc.run_scenarios(npc.DEFAULT_URL, live=False, timeout=0.8, min_conf=0.25, out_path=None)
    assert len(rows) == len(npc.SCENARIOS)
    by_id = {r["id"]: r for r in rows}
    assert by_id["traf_red"]["tactic"] == "stop_compliance"
    assert by_id["traf_incident_blocked"]["emergency_stop"] == 1
    assert by_id["traf_incident_detour"]["tactic"] == "detour_left"
    assert by_id["race_overtake_left"]["tactic"] == "overtake_left"
    assert by_id["race_defend"]["tactic"] == "defend_inside"
    assert all(r["no_rubber_band"] == 1 for r in rows)
    print(f"npc.py: offline scenarios ({len(rows)} cases) PASSED")


def main() -> int:
    test_c_overlay()
    test_npc_safety_and_gating()
    test_async_nonblocking_and_circuit_breaker()
    test_offline_scenarios()
    print("ALL TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
