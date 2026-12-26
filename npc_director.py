#!/usr/bin/env python3
"""Async 2-5 Hz D3 Decision-Model NPC Director for Midtown Madness Remix.

Reads/writes remix/npc.bin (2048 B shared memory, magic "NPC1") completely
outside the game's render loop:
  - Fast loop (20 Hz): seqlock read, relative TTC/lane geometry, physical
    safety rails, exponential smoothing, lease heartbeat.
  - Slow async worker (2-5 Hz, single in-flight request): queries the local CUDA D3 server over a private socket with a compact scene
    (<160 tokens typical) and falls back cleanly to deterministic traffic
    heuristics whenever D3 times out or is offline.

Usage:
  npc_director.py run [--shm remix/npc.bin] [--hz 3.0] [--no-d3]
  npc_director.py bench [--samples 6]
  npc_director.py status [--shm remix/npc.bin]

Pure Python stdlib only.
"""
import argparse
from contextlib import ExitStack, contextmanager
import http.client
import json
import math
import mmap
import os
import re
import signal
import socket
import statistics
import subprocess
import struct
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent
NPC_BIN = Path(os.environ.get("MMR_NPC_BIN", str(ROOT / "remix" / "npc.bin")))
D3_HOME = Path(os.environ.get("MMR_D3_HOME", Path.home() / "Games/MidtownMadness/inference"))

NPC_MAGIC = 0x4E504331  # "NPC1"
NPC_SHM_SIZE = 2048
NPC_MAX = 16
DEFAULT_LEASE_MS = 1500

FLAG_DIRECTOR_ACTIVE = 1 << 0
FLAG_TELEMETRY_VALID = 1 << 1
FLAG_APPLY_ENABLED = 1 << 2
FLAG_APPLY_SIM_BRAKE = 1 << 3

KIND_NONE = 0
KIND_AMBIENT = 1
KIND_OPPONENT = 2
KIND_POLICE = 3
KIND_NAMES = {KIND_AMBIENT: "ambient", KIND_OPPONENT: "opponent", KIND_POLICE: "police"}

PFLAG_HORN = 1 << 0
PFLAG_HANDBRAKE = 1 << 1
PFLAG_REVERSE = 1 << 2
PFLAG_SIG_LEFT = 1 << 3
PFLAG_SIG_RIGHT = 1 << 4
PFLAG_HAZARD = 1 << 5

VFLAG_BRAKING = 1 << 0
VFLAG_IND_BIT0 = 1 << 1
VFLAG_IND_BIT1 = 1 << 2
VFLAG_SIREN_ON = 1 << 3
VFLAG_IN_PURSUIT = 1 << 4
VFLAG_HAS_CARSIM = 1 << 5
VFLAG_IS_SEMI = 1 << 6
VFLAG_IS_STOPPED = 1 << 7

WEATHER_NAMES = {0: "sun", 1: "cloudy", 2: "rain", 3: "snow"}
TOD_NAMES = {0: "morning", 1: "noon", 2: "sunset", 3: "night"}

SPEED_SCALE_MIN = 0.35
SPEED_SCALE_MAX = 1.35

# Binary layout matching npc_bridge.h exactly:
# Header (64 B): 16u
HDR_FMT = struct.Struct("<16I")
# Player (64 B): pos3, vel3, fwd3, speed, braking, steering, throttle, yawRate, pFlags, reserved1
PLAYER_FMT = struct.Struct("<14fIf")
# NpcEntry (64 B): id, kind, pos3, vel3, heading2, speed, dist, lane, numLanes, state, flags
ENTRY_FMT = struct.Struct("<2I10f3iI")
# NpcCmd (32 B): id, kind, targetSpeedScale, brakeBias, laneBias, yieldFlag, aggression, ttlMs
CMD_FMT = struct.Struct("<2I3f3I")

assert HDR_FMT.size == 64
assert PLAYER_FMT.size == 64
assert ENTRY_FMT.size == 64
assert CMD_FMT.size == 32
assert 64 + 64 + NPC_MAX * 64 + NPC_MAX * 32 + 384 == NPC_SHM_SIZE

CMD_OFFSET = 64 + 64 + NPC_MAX * 64  # 1152


def clamp(v, lo, hi):
    if not math.isfinite(v):
        return lo
    return lo if v < lo else hi if v > hi else v


def compute_relative_metrics(player, npc):
    """Compute player-frame forward/lateral offset, closing speed, and TTC."""
    fx, _fy, fz = player["forward"]
    flen = math.hypot(fx, fz) or 1.0
    nfx, nfz = fx / flen, fz / flen
    # Left unit vector in XZ plane: up=(0,1,0), cross(up, fwd) = (nfz, -nfx)
    # Wait: match BRIEF.md sign convention cross(e_f, up) = (-nfz, nfx) = right!
    # Check: if e_f=(0,0,-1), cross(e_f, up)=(1,0,0)=+X (right). So left=(-rx, -rz).
    rx, rz = -nfz, nfx
    dx = npc["pos"][0] - player["pos"][0]
    dz = npc["pos"][2] - player["pos"][2]
    rel_fwd = dx * nfx + dz * nfz   # >0 ahead of player
    rel_right = dx * rx + dz * rz   # >0 right of player
    dist = math.hypot(dx, dz)

    # Closing velocity along line-of-sight vector (player -> npc)
    if dist > 1e-3:
        ux, uz = dx / dist, dz / dist
        rvx = player["vel"][0] - npc["vel"][0]
        rvz = player["vel"][2] - npc["vel"][2]
        closing = rvx * ux + rvz * uz  # >0 approaching
    else:
        closing = 0.0
    ttc = dist / closing if closing > 0.5 else 99.9

    # Heading alignment: +1 same dir, 0 perpendicular crossing, -1 oncoming
    nhx, nhz = npc["heading"]
    align = nfx * nhx + nfz * nhz
    return {
        "rel_fwd": round(rel_fwd, 1),
        "rel_right": round(rel_right, 1),
        "dist": round(dist, 1),
        "closing_mps": round(closing, 1),
        "ttc_s": round(clamp(ttc, 0.0, 99.9), 2),
        "align": round(align, 2),
    }


def weather_caution_factor(weather, tod):
    """Return multiplier for speed flow / gap expansion in adverse conditions."""
    w = 1.0
    if weather == 1:    # cloudy/fog
        w = 0.90
    elif weather == 2:  # rain
        w = 0.82
    elif weather == 3:  # snow
        w = 0.72
    if tod == 3:        # night
        w *= 0.92
    elif tod == 2:      # sunset
        w *= 0.97
    return round(w, 3)


def build_d3_state(snapshot, max_npcs=5):
    """Compact structured state kept under ~160 tokens for low-latency inference."""
    p = snapshot["player"]
    npcs = []
    for n in snapshot["npcs"][:max_npcs]:
        rel = n["rel"]
        tag = KIND_NAMES.get(n["kind"], "veh")[0]  # a/o/p
        if n["flags"] & VFLAG_IS_SEMI:
            tag += "_semi"
        if n["flags"] & VFLAG_IN_PURSUIT:
            tag += "_pursuit"
        npcs.append({
            "id": n["id"],
            "k": tag,
            "d": rel["dist"],
            "fwd": rel["rel_fwd"],
            "lat": rel["rel_right"],
            "ttc": rel["ttc_s"],
            "v": round(n["speed"] * 3.6, 0),
            "al": rel["align"],
            "ln": n["lane"],
            "brk": 1 if (n["flags"] & VFLAG_BRAKING) else 0,
        })
    pflags = p["flags"]
    sig = "hz" if (pflags & PFLAG_HAZARD) else (
        "L" if (pflags & PFLAG_SIG_LEFT) else ("R" if (pflags & PFLAG_SIG_RIGHT) else "0")
    )
    return {
        "env": f"{WEATHER_NAMES.get(snapshot['weather'], 'sun')}/{TOD_NAMES.get(snapshot['tod'], 'noon')}",
        "p_kmh": round(p["speed"] * 3.6, 0),
        "p_brk": round(p["braking"], 2),
        "p_str": round(p["steering"], 2),
        "p_horn": 1 if (pflags & PFLAG_HORN) else 0,
        "p_sig": sig,
        "npcs": npcs,
    }


D3_QUESTIONS = {
    "traffic_flow": {
        "type": "choice",
        "instructions": "Set natural ambient traffic behavior near the player.",
        "criteria": {
            "cruise": "normal steady traffic flow",
            "yield": "slow and yield right-of-way to player",
            "cautious": "widen gap and reduce speed carefully",
            "clear_lane": "merge away from player lane",
            "hold_brake": "brake smoothly for imminent hazard",
        },
    },
    "police_posture": {
        "type": "choice",
        "instructions": "Set police posture for this traffic scene.",
        "criteria": {
            "patrol": "calm patrol obeying traffic",
            "shadow": "follow closely and monitor player",
            "intercept": "aggressive pursuit and intercept",
            "standoff": "hold distance for safety",
        },
    },
    "aggression": {
        "type": "score",
        "instructions": "Traffic pace aggressiveness 0-4.",
        "criteria": ["very cautious", "cautious", "normal", "brisk", "aggressive"],
    },
}


class D3Connection(http.client.HTTPConnection):
    def __init__(self, path, timeout):
        super().__init__("localhost", timeout=timeout)
        self.path = path

    def connect(self):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(self.timeout)
        self.sock.connect(self.path)


@contextmanager
def gpu_server():
    """Run a private D3 server and require CUDA placement before sending scenes."""
    lib = D3_HOME / "usr/lib"
    backend = lib / "ggml/libggml-cuda.so"
    model = D3_HOME / "vllm-d3-edge-Q8_0.gguf"
    if not backend.is_file() or not model.is_file():
        raise RuntimeError(f"CUDA backend or D3 model missing in {D3_HOME}")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("LLAMA_", "GGML_"))}
    cuda_libs = sorted({str(p.parent) for p in (D3_HOME / "cuda-deps").rglob("*.so*")})
    env["LD_LIBRARY_PATH"] = ":".join([str(lib), *cuda_libs])
    env["GGML_BACKEND_PATH"] = str(backend)
    with tempfile.TemporaryDirectory(prefix="mmr-d3-", dir="/tmp") as tmp:
        sock = str(Path(tmp) / "d3.sock")
        log_path = Path(tmp) / "server.log"
        with log_path.open("w") as log:
            proc = subprocess.Popen([
                str(D3_HOME / "usr/bin/llama-server"),
                "-m", str(model), "--host", sock, "--device", "CUDA0",
                "-ngl", "all", "--fit", "off", "--no-host",
                "-ot", ".*=CUDA0", "-c", "1024", "-b", "1024", "-ub", "1024",
                "--parallel", "1", "--no-webui", "-lv", "4",
            ], env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 20
            while time.monotonic() < deadline and proc.poll() is None:
                conn = D3Connection(sock, 0.25)
                try:
                    conn.request("GET", "/health")
                    if conn.getresponse().status == 200:
                        startup = log_path.read_text(errors="replace")
                        offloaded = re.search(r"offloaded (\d+)/(\d+) layers to GPU", startup)
                        if (not offloaded or offloaded[1] != offloaded[2]
                                or not re.search(r"CUDA0.*model buffer size", startup)
                                or re.search(r"CPU.*model buffer size", startup)):
                            raise RuntimeError(f"D3 model placement check failed:\n{startup[-4000:]}")
                        print(f"D3 CUDA0 ready, {offloaded[1]}/{offloaded[2]} layers offloaded",
                              file=sys.stderr)
                        break
                except OSError:
                    pass
                finally:
                    conn.close()
                time.sleep(0.1)
            else:
                startup = log_path.read_text(errors="replace")
                raise RuntimeError(f"CUDA D3 failed to start:\n{startup[-4000:]}")
            yield sock
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


class D3DirectorClient:
    def __init__(self, path, timeout=0.9):
        self.path = path
        self.timeout = float(timeout)

    def decide(self, compact_state):
        body = json.dumps({"state": compact_state, "questions": D3_QUESTIONS}).encode()
        t0 = time.monotonic()
        conn = D3Connection(self.path, self.timeout)
        try:
            conn.request("POST", "/v1/systemone", body, {"Content-Type": "application/json"})
            resp = conn.getresponse()
            if resp.status != 200:
                raise RuntimeError(f"D3 returned HTTP {resp.status}")
            data = json.loads(resp.read())
        finally:
            conn.close()
        latency_ms = (time.monotonic() - t0) * 1000.0
        ans = data.get("answers", {})
        flow = ans.get("traffic_flow", {})
        pol = ans.get("police_posture", {})
        aggr = ans.get("aggression", {})
        raw_score = aggr.get("score", 2.0)
        try:
            aggr_val = int(round(clamp(float(raw_score), 0.0, 4.0)))
        except (TypeError, ValueError):
            aggr_val = 2
        return {
            "source": "d3",
            "latency_ms": round(latency_ms, 1),
            "flow": flow.get("choice", "cruise"),
            "flow_conf": float(flow.get("confidence", 0.0)),
            "police": pol.get("choice", "patrol"),
            "police_conf": float(pol.get("confidence", 0.0)),
            "aggression": aggr_val,
        }


def heuristic_decision(snapshot):
    """Deterministic fallback matching realistic driving etiquette."""
    p = snapshot["player"]
    w_fac = weather_caution_factor(snapshot["weather"], snapshot["tod"])
    p_kmh = p["speed"] * 3.6
    horn = bool(p["flags"] & PFLAG_HORN)
    hazard = bool(p["flags"] & PFLAG_HAZARD)
    nearest_ttc = 99.9
    crossing_close = False
    pursuit = False
    for n in snapshot["npcs"][:6]:
        rel = n["rel"]
        if rel["ttc_s"] < nearest_ttc:
            nearest_ttc = rel["ttc_s"]
        if abs(rel["align"]) < 0.45 and rel["dist"] < 28.0 and p_kmh > 30.0:
            crossing_close = True
        if n["kind"] == KIND_POLICE and (n["flags"] & VFLAG_IN_PURSUIT):
            pursuit = True

    if nearest_ttc < 1.6 or (crossing_close and p_kmh > 55.0):
        flow = "hold_brake"
    elif hazard or (horn and any(n["rel"]["dist"] < 35.0 for n in snapshot["npcs"][:4])):
        flow = "yield"
    elif w_fac < 0.85 or nearest_ttc < 3.5:
        flow = "cautious"
    elif p_kmh > 95.0 and any(abs(n["rel"]["rel_right"]) < 2.8 and -35.0 < n["rel"]["rel_fwd"] < 0 for n in snapshot["npcs"][:4]):
        flow = "clear_lane"
    else:
        flow = "cruise"

    if pursuit or p_kmh > 130.0:
        police = "intercept"
    elif p_kmh > 95.0 or (p["flags"] & PFLAG_HANDBRAKE):
        police = "shadow"
    elif w_fac < 0.78:
        police = "standoff"
    else:
        police = "patrol"

    aggr = 1 if w_fac < 0.82 else (3 if p_kmh > 110.0 else 2)
    return {
        "source": "heuristic",
        "latency_ms": 0.0,
        "flow": flow,
        "flow_conf": 0.75,
        "police": police,
        "police_conf": 0.70,
        "aggression": aggr,
    }


def compute_npc_commands(snapshot, decision, prev_cmds, alpha=0.35, ttl_ms=DEFAULT_LEASE_MS):
    """Translate high-level D3/heuristic decision into bounded per-NPC commands.

    Physical safety rails:
      - Never slam brakes on a fast NPC (>= 22 m/s / ~79 km/h) unless collision
        is imminent (ttc < 1.3s and dist < 22m).
      - Exponentially smooth speedScale, brakeBias, and laneBias.
      - Clamp speedScale to [0.35, 1.35], brakeBias [0, 1], laneBias [-1, 1].
    """
    p = snapshot["player"]
    w_fac = weather_caution_factor(snapshot["weather"], snapshot["tod"])
    flow = decision.get("flow", "cruise")
    pol_mode = decision.get("police", "patrol")
    aggr = int(clamp(decision.get("aggression", 2), 0, 4))
    p_sig_left = bool(p["flags"] & PFLAG_SIG_LEFT)
    p_sig_right = bool(p["flags"] & PFLAG_SIG_RIGHT)
    p_horn = bool(p["flags"] & PFLAG_HORN)

    out = []
    next_prev = {}
    for n in snapshot["npcs"][:NPC_MAX]:
        nid = n["id"]
        kind = n["kind"]
        rel = n["rel"]
        npc_speed = n["speed"]

        scale = 1.0 * w_fac
        brake_bias = 0.0
        lane_bias = 0.0
        yield_flag = 0
        npc_aggr = aggr

        if kind == KIND_AMBIENT:
            if flow == "yield":
                if rel["dist"] < 42.0:
                    scale = 0.62 * w_fac
                    brake_bias = 0.30 if rel["dist"] < 24.0 else 0.12
                    yield_flag = 1
            elif flow == "cautious":
                scale = 0.78 * w_fac
                if rel["ttc_s"] < 3.2 and rel["dist"] < 35.0:
                    brake_bias = 0.25
            elif flow == "clear_lane":
                if abs(rel["rel_right"]) < 3.2 and rel["rel_fwd"] > -10.0 and rel["rel_fwd"] < 48.0:
                    # Bias away from player's side/signal
                    if p_sig_left:
                        lane_bias = 0.85
                    elif p_sig_right:
                        lane_bias = -0.85
                    else:
                        lane_bias = 0.80 if rel["rel_right"] >= 0.0 else -0.80
                    scale = 0.90 * w_fac
            elif flow == "hold_brake":
                if rel["dist"] < 40.0 and rel["ttc_s"] < 2.8:
                    scale = 0.40
                    brake_bias = 0.70 if rel["ttc_s"] < 1.3 else 0.35
                    yield_flag = 1
            else:  # cruise
                scale = (0.95 + 0.05 * (aggr - 2)) * w_fac

            # Respect player horn when close ahead
            if p_horn and 0.0 < rel["rel_fwd"] < 32.0 and abs(rel["rel_right"]) < 4.5:
                yield_flag = 1
                scale = min(scale, 0.75)

            # Avoid bunching / emergency guard for perpendicular crossings
            if abs(rel["align"]) < 0.45 and rel["dist"] < 20.0 and rel["ttc_s"] < 1.5:
                yield_flag = 1
                brake_bias = max(brake_bias, 0.65)
                scale = min(scale, 0.45)

        elif kind == KIND_OPPONENT:
            # Racers stay competitive; still honor weather and imminent hazards
            base = 0.96 + 0.08 * (aggr - 2)
            scale = base * (0.90 if snapshot["weather"] >= 2 else 1.0)
            if flow == "hold_brake" and rel["ttc_s"] < 1.2 and rel["dist"] < 18.0:
                brake_bias = 0.45
                scale = min(scale, 0.70)
            # Clean overtake bias if directly ahead and slow
            if 0.0 < -rel["rel_fwd"] < 22.0 and abs(rel["rel_right"]) < 2.6:
                lane_bias = -0.75 if rel["rel_right"] >= 0.0 else 0.75

        elif kind == KIND_POLICE:
            if pol_mode == "intercept" or (n["flags"] & VFLAG_IN_PURSUIT):
                scale = 1.28 if snapshot["weather"] < 2 else 1.12
                npc_aggr = max(aggr, 3)
            elif pol_mode == "shadow":
                scale = 1.08 * (0.95 if snapshot["weather"] >= 2 else 1.0)
                npc_aggr = max(aggr, 2)
            elif pol_mode == "standoff":
                scale = 0.78 * w_fac
                brake_bias = 0.20 if rel["dist"] < 20.0 else 0.0
                npc_aggr = min(aggr, 1)
            else:  # patrol
                scale = 0.92 * w_fac
                npc_aggr = min(aggr, 2)

        # Physical safety rail: never slam brakes from high speed (~100 km/h)
        # unless collision is genuinely imminent (TTC < 1.3s and dist < 22m).
        imminent = rel["ttc_s"] < 1.3 and rel["dist"] < 22.0
        if npc_speed >= 22.0 and not imminent:
            brake_bias = min(brake_bias, 0.35)
            scale = max(scale, 0.55)

        scale = clamp(scale, SPEED_SCALE_MIN, SPEED_SCALE_MAX)
        brake_bias = clamp(brake_bias, 0.0, 1.0)
        lane_bias = clamp(lane_bias, -1.0, 1.0)

        prev = prev_cmds.get(nid)
        if prev is not None:
            # Blend exponentially for smooth, non-jerky traffic motion
            a = 0.65 if imminent else alpha
            scale = clamp(prev["targetSpeedScale"] * (1.0 - a) + scale * a,
                          SPEED_SCALE_MIN, SPEED_SCALE_MAX)
            brake_bias = clamp(prev["brakeBias"] * (1.0 - a) + brake_bias * a, 0.0, 1.0)
            lane_bias = clamp(prev["laneBias"] * (1.0 - a) + lane_bias * a, -1.0, 1.0)

        cmd = {
            "id": nid,
            "kind": kind,
            "targetSpeedScale": round(scale, 4),
            "brakeBias": round(brake_bias, 4),
            "laneBias": round(lane_bias, 4),
            "yieldFlag": int(yield_flag),
            "aggression": int(clamp(npc_aggr, 0, 4)),
            "ttlMs": int(clamp(ttl_ms, 100, DEFAULT_LEASE_MS)),
        }
        out.append(cmd)
        next_prev[nid] = cmd

    return out, next_prev


class NpcShmClient:
    """Seqlock reader + command writer for remix/npc.bin."""

    def __init__(self, path=NPC_BIN):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        if not self.path.exists() or self.path.stat().st_size < NPC_SHM_SIZE:
            with open(self.path, "wb") as f:
                f.write(b"\0" * NPC_SHM_SIZE)
        self.fd = os.open(str(self.path), os.O_RDWR)
        self.mm = mmap.mmap(self.fd, NPC_SHM_SIZE)
        self.cmd_seq = struct.unpack_from("<I", self.mm, 8)[0]

    def read_snapshot(self):
        hdr = None
        raw_p = None
        raw_n = None
        for _ in range(32):
            s1 = struct.unpack_from("<I", self.mm, 0)[0]
            if s1 & 1:
                time.sleep(0.0002)
                continue
            hdr = HDR_FMT.unpack_from(self.mm, 0)
            raw_p = PLAYER_FMT.unpack_from(self.mm, 64)
            n_count = min(hdr[8], NPC_MAX)
            raw_n = [ENTRY_FMT.unpack_from(self.mm, 128 + i * 64) for i in range(n_count)]
            s2 = struct.unpack_from("<I", self.mm, 0)[0]
            if s1 == s2:
                break
        else:
            return None
        if hdr[1] != NPC_MAGIC or not (hdr[3] & FLAG_TELEMETRY_VALID):
            return None
        player = {
            "pos": list(raw_p[0:3]),
            "vel": list(raw_p[3:6]),
            "forward": list(raw_p[6:9]),
            "speed": raw_p[9],
            "braking": raw_p[10],
            "steering": raw_p[11],
            "throttle": raw_p[12],
            "yaw_rate": raw_p[13],
            "flags": raw_p[14],
        }
        npcs = []
        for row in raw_n:
            item = {
                "id": row[0],
                "kind": row[1],
                "pos": list(row[2:5]),
                "vel": list(row[5:8]),
                "heading": list(row[8:10]),
                "speed": row[10],
                "dist": row[11],
                "lane": row[12],
                "num_lanes": row[13],
                "state": row[14],
                "flags": row[15],
            }
            item["rel"] = compute_relative_metrics(player, item)
            npcs.append(item)
        return {
            "seq": hdr[0],
            "tick": hdr[4],
            "weather": hdr[5],
            "tod": hdr[6],
            "dash_view": bool(hdr[7]),
            "totals": {"ambient": hdr[9], "opponent": hdr[10], "police": hdr[11]},
            "player": player,
            "npcs": npcs,
        }

    def write_commands(self, cmds, active=True, apply_enabled=True,
                       apply_sim_brake=False, lease_ms=DEFAULT_LEASE_MS):
        flags = 0
        if active:
            flags |= FLAG_DIRECTOR_ACTIVE
        if apply_enabled:
            flags |= FLAG_APPLY_ENABLED
        if apply_sim_brake:
            flags |= FLAG_APPLY_SIM_BRAKE
        # Preserve telemetry-valid bit set by game
        cur_flags = struct.unpack_from("<I", self.mm, 12)[0]
        flags |= (cur_flags & FLAG_TELEMETRY_VALID)

        for i in range(NPC_MAX):
            off = CMD_OFFSET + i * 32
            if i < len(cmds):
                c = cmds[i]
                CMD_FMT.pack_into(
                    self.mm, off,
                    c["id"] & 0xFFFFFFFF,
                    c["kind"] & 0xFFFFFFFF,
                    float(clamp(c["targetSpeedScale"], SPEED_SCALE_MIN, SPEED_SCALE_MAX)),
                    float(clamp(c["brakeBias"], 0.0, 1.0)),
                    float(clamp(c["laneBias"], -1.0, 1.0)),
                    int(bool(c["yieldFlag"])),
                    int(clamp(c["aggression"], 0, 4)),
                    int(clamp(c["ttlMs"], 100, DEFAULT_LEASE_MS)),
                )
            else:
                CMD_FMT.pack_into(self.mm, off, 0, 0, 1.0, 0.0, 0.0, 0, 2, 0)

        struct.pack_into("<I", self.mm, 4, NPC_MAGIC)
        struct.pack_into("<I", self.mm, 12, flags)
        struct.pack_into("<I", self.mm, 48, int(time.monotonic() * 1000.0) & 0xFFFFFFFF)
        struct.pack_into("<I", self.mm, 56, int(clamp(lease_ms, 100, DEFAULT_LEASE_MS)))
        self.cmd_seq = (self.cmd_seq + 1) & 0xFFFFFFFF
        struct.pack_into("<I", self.mm, 8, self.cmd_seq)

    def deactivate(self):
        self.write_commands([], active=False, apply_enabled=False)

    def close(self):
        try:
            self.deactivate()
        except Exception:
            pass
        try:
            self.mm.close()
            os.close(self.fd)
        except Exception:
            pass


def synthetic_scenes():
    """Realistic Chicago traffic scenarios for --bench and unit tests."""
    def mk_npc(nid, kind, fwd, lat, spd_kmh, align=1.0, flags=0, lane=0):
        v = spd_kmh / 3.6
        hx, hz = (0.0, -align) if abs(align) > 0.5 else (1.0, 0.0)
        return {
            "id": nid,
            "kind": kind,
            "pos": [lat, 0.0, -fwd],
            "vel": [hx * v, 0.0, hz * v],
            "heading": [hx, hz],
            "speed": v,
            "dist": math.hypot(fwd, lat),
            "lane": lane,
            "num_lanes": 2,
            "state": 4 if (flags & VFLAG_IN_PURSUIT) else 1,
            "flags": flags,
        }

    def mk_scene(name, weather, tod, p_kmh, p_brk, p_str, p_flags, npcs):
        p = {
            "pos": [0.0, 0.0, 0.0],
            "vel": [0.0, 0.0, -p_kmh / 3.6],
            "forward": [0.0, 0.0, -1.0],
            "speed": p_kmh / 3.6,
            "braking": p_brk,
            "steering": p_str,
            "throttle": 0.0 if p_brk > 0.1 else 0.55,
            "yaw_rate": 0.0,
            "flags": p_flags,
        }
        for n in npcs:
            n["rel"] = compute_relative_metrics(p, n)
        return {"name": name, "weather": weather, "tod": tod, "player": p, "npcs": npcs}

    return [
        mk_scene("highway_cruise", 0, 1, 95, 0.0, 0.0, 0, [
            mk_npc(0x10001, KIND_AMBIENT, 38, 0.2, 70),
            mk_npc(0x10002, KIND_AMBIENT, 55, 3.6, 85, lane=1),
            mk_npc(0x20000, KIND_OPPONENT, 18, -3.5, 102, flags=VFLAG_HAS_CARSIM),
        ]),
        mk_scene("rain_tailgate", 2, 2, 72, 0.35, -0.05, 0, [
            mk_npc(0x10003, KIND_AMBIENT, 12, 0.1, 45, flags=VFLAG_BRAKING),
            mk_npc(0x10004, KIND_AMBIENT, 26, 3.5, 50),
        ]),
        mk_scene("intersection_cross", 0, 1, 68, 0.65, 0.1, PFLAG_HORN, [
            mk_npc(0x10005, KIND_AMBIENT, 14, -9.0, 38, align=0.0),
            mk_npc(0x10006, KIND_AMBIENT, 40, 0.0, 50),
        ]),
        mk_scene("slow_bus_overtake", 0, 0, 88, 0.0, 0.25, PFLAG_SIG_LEFT, [
            mk_npc(0x10007, KIND_AMBIENT, 22, 0.0, 32, flags=VFLAG_IS_SEMI),
            mk_npc(0x10008, KIND_AMBIENT, 48, 3.8, 60, lane=1),
        ]),
        mk_scene("police_pursuit", 0, 3, 142, 0.0, -0.15, 0, [
            mk_npc(0x30000, KIND_POLICE, -16, 1.2, 148,
                   flags=VFLAG_HAS_CARSIM | VFLAG_SIREN_ON | VFLAG_IN_PURSUIT),
            mk_npc(0x10009, KIND_AMBIENT, 30, 0.2, 55),
        ]),
        mk_scene("snow_night_sparse", 3, 3, 45, 0.1, 0.0, PFLAG_HAZARD, [
            mk_npc(0x1000a, KIND_AMBIENT, 28, 3.4, 30),
        ]),
    ]


class AsyncNpcDirector:
    """20 Hz blending/safety loop paired with a single-slot 2-5 Hz D3 thread."""

    def __init__(self, shm, d3_socket=None, hz=3.0, timeout=0.9,
                 apply_enabled=True, apply_sim_brake=False, min_confidence=0.25):
        self.shm = shm
        self.hz = clamp(hz, 0.5, 5.0)
        self.period = 1.0 / self.hz
        self.min_confidence = float(min_confidence)
        self.client = D3DirectorClient(d3_socket, timeout=timeout) if d3_socket else None
        self.apply_enabled = apply_enabled
        self.apply_sim_brake = apply_sim_brake
        self._lock = threading.Lock()
        self._latest_decision = None
        self._last_d3_at = 0.0
        self._decision_at = 0.0
        self._d3_busy = False
        self._prev_cmds = {}
        self.stats = {"d3_ok": 0, "d3_err": 0, "d3_low_conf": 0, "fallbacks": 0, "commits": 0}

    def _d3_worker(self, compact):
        try:
            dec = self.client.decide(compact)
            with self._lock:
                self._latest_decision = dec
                self._decision_at = self._last_d3_at
                self.stats["d3_ok"] += 1
        except Exception:
            with self._lock:
                self._latest_decision = None
                self.stats["d3_err"] += 1
        finally:
            with self._lock:
                self._d3_busy = False

    def step(self, snapshot):
        now = time.monotonic()
        if self.client is not None:
            launch = False
            with self._lock:
                if not self._d3_busy and now - self._last_d3_at >= self.period:
                    self._d3_busy = True
                    self._last_d3_at = now
                    launch = True
            if launch:
                compact = build_d3_state(snapshot)
                threading.Thread(target=self._d3_worker, args=(compact,), daemon=True).start()

        with self._lock:
            dec = self._latest_decision
            fresh = dec is not None and (now - self._decision_at) < (DEFAULT_LEASE_MS / 1000.0)
        if not fresh or dec.get("flow_conf", 0.0) < self.min_confidence:
            if fresh:
                self.stats["d3_low_conf"] += 1
            dec = heuristic_decision(snapshot)
            self.stats["fallbacks"] += 1
        elif dec.get("police_conf", 0.0) < self.min_confidence:
            fb = heuristic_decision(snapshot)
            dec = dict(dec)
            dec["police"] = fb["police"]
            self.stats["d3_low_conf"] += 1

        cmds, self._prev_cmds = compute_npc_commands(snapshot, dec, self._prev_cmds)
        self.shm.write_commands(
            cmds,
            active=True,
            apply_enabled=self.apply_enabled,
            apply_sim_brake=self.apply_sim_brake,
            lease_ms=DEFAULT_LEASE_MS,
        )
        self.stats["commits"] += 1
        return dec, cmds

    def run(self, seconds=0.0):
        t0 = time.monotonic()
        try:
            while seconds <= 0.0 or (time.monotonic() - t0) < seconds:
                snap = self.shm.read_snapshot()
                if snap is not None and snap["npcs"]:
                    self.step(snap)
                time.sleep(0.05)  # 20 Hz blending/lease heartbeat
        except KeyboardInterrupt:
            pass
        finally:
            self.shm.deactivate()


def run_bench(path, samples=6, timeout=2.0):
    scenes = synthetic_scenes()
    client = D3DirectorClient(path, timeout=timeout)
    latencies = []
    results = []
    errors = []
    for i in range(max(1, samples)):
        sc = scenes[i % len(scenes)]
        compact = build_d3_state(sc)
        try:
            dec = client.decide(compact)
            latencies.append(dec["latency_ms"])
            results.append({"scene": sc["name"], "decision": dec})
        except Exception as exc:
            errors.append({"scene": sc["name"], "error": str(exc)})
            fb = heuristic_decision(sc)
            results.append({"scene": sc["name"], "decision": fb})

    summary = {
        "backend": "CUDA0",
        "requested": max(1, samples),
        "ok": len(latencies),
        "errors": len(errors),
        "results": results,
    }
    if latencies:
        s = sorted(latencies)
        p95_idx = min(len(s) - 1, int(math.ceil(0.95 * len(s))) - 1)
        summary["min_ms"] = round(s[0], 1)
        summary["median_ms"] = round(statistics.median(s), 1)
        summary["p95_ms"] = round(s[p95_idx], 1)
        summary["max_ms"] = round(s[-1], 1)
        summary["approx_hz"] = round(1000.0 / statistics.median(s), 2)
    else:
        summary["error_detail"] = errors[0]["error"] if errors else "no samples"
    return summary


def main():
    ap = argparse.ArgumentParser(description="Async D3 NPC Director for Midtown Madness Remix")
    sub = ap.add_subparsers(dest="cmd")

    p_run = sub.add_parser("run", help="Run director loop against npc.bin")
    p_run.add_argument("--shm", default=str(NPC_BIN))
    p_run.add_argument("--hz", type=float, default=3.0)
    p_run.add_argument("--seconds", type=float, default=0.0)
    p_run.add_argument("--no-d3", action="store_true")
    p_run.add_argument("--apply-sim-brake", action="store_true")

    p_bench = sub.add_parser("bench", help="Benchmark live D3 endpoint with synthetic scenes")
    p_bench.add_argument("--samples", type=int, default=6)
    p_bench.add_argument("--timeout", type=float, default=2.0)

    p_stat = sub.add_parser("status", help="Print one npc.bin snapshot as JSON")
    p_stat.add_argument("--shm", default=str(NPC_BIN))

    argv = sys.argv[1:]
    if argv[:1] == ["--bench"]:
        argv[0] = "bench"
    args = ap.parse_args(argv)
    if args.cmd is None:
        ap.error("choose run, bench, or status")

    if args.cmd == "bench":
        try:
            with gpu_server() as path:
                res = run_bench(path, samples=args.samples, timeout=args.timeout)
        except (OSError, RuntimeError) as exc:
            ap.exit(1, f"{exc}\n")
        print(json.dumps(res, indent=2))
        sys.exit(0 if res["errors"] == 0 else 1)

    if args.cmd == "status":
        shm = NpcShmClient(args.shm)
        try:
            snap = shm.read_snapshot()
            print(json.dumps(snap, indent=2))
        finally:
            try:
                shm.mm.close()
                os.close(shm.fd)
            except Exception:
                pass
        return

    if args.cmd == "run":
        def stop(_signum, _frame):
            raise KeyboardInterrupt

        signal.signal(signal.SIGTERM, stop)
        try:
            with ExitStack() as stack:
                shm = NpcShmClient(args.shm)
                stack.callback(shm.close)
                path = None
                if not args.no_d3:
                    try:
                        path = stack.enter_context(gpu_server())
                    except (OSError, RuntimeError) as exc:
                        print(f"{exc}; using deterministic traffic rules", file=sys.stderr)
                director = AsyncNpcDirector(shm, d3_socket=path, hz=args.hz,
                                            apply_sim_brake=args.apply_sim_brake)
                director.run(seconds=args.seconds)
                print(json.dumps(director.stats))
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
