#!/usr/bin/env python3
"""NPC tactical decision layer for Midtown Madness Remix.

Uses the local llama.cpp /v1/systemone decision model (vllm-d3-edge-Q8_0.gguf
at http://127.0.0.1:9931) strictly as an ASYNCHRONOUS, CACHED, LOW-FREQUENCY
tactical advisor — never in the frame loop and never controlling safety-critical
actions (red lights, crosswalks, lane clearance, emergency braking).

Hard empirical findings baked in (see notes/npc.md):
  - llama-server runs CPU-only with `-t 8 --parallel 1` (~2.0 ms/input token:
    ~240-300 ms for a 1-question ~125-token prompt, ~575 ms for ~274 tokens).
  - Model confidence on safety prompts is low (e.g., red light check returned
    "go" at conf 0.04; inverted lane clearance on a race overtake prompt).
  - Therefore: single background worker, bounded priority queue (newest-wins),
    HTTP keep-alive, strict timeout, circuit breaker, TTL cache, confidence
    gating, and hard deterministic safety clamps + fallback.

Pure Python stdlib only.
"""
from __future__ import annotations

import argparse
import dataclasses
import http.client
import json
import os
import queue
import threading
import time
import urllib.parse
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

DEFAULT_URL = os.environ.get("MMR_D3_URL", "http://127.0.0.1:9931/v1/systemone")


def clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else hi if v > hi else v


# ---------------------------------------------------------------------------
# District baseline profiles (deterministic fallback + priors)
# ---------------------------------------------------------------------------
DISTRICT_DEFAULTS: Dict[str, Dict[str, float]] = {
    "downtown": {"speed_scale": 0.90, "courtesy": 0.78, "aggression": 0.30, "yellow_commit": 0.22},
    "chinatown": {"speed_scale": 0.85, "courtesy": 0.82, "aggression": 0.25, "yellow_commit": 0.18},
    "park": {"speed_scale": 0.88, "courtesy": 0.85, "aggression": 0.20, "yellow_commit": 0.15},
    "industrial": {"speed_scale": 1.00, "courtesy": 0.58, "aggression": 0.45, "yellow_commit": 0.38},
    "expressway": {"speed_scale": 1.08, "courtesy": 0.52, "aggression": 0.55, "yellow_commit": 0.42},
    "default": {"speed_scale": 0.95, "courtesy": 0.70, "aggression": 0.35, "yellow_commit": 0.28},
}


@dataclass
class Tactics:
    """Bounded soft tactical bias consumed by ai_overlay.h / mcb.py."""
    npc_id: str
    role: str  # "traffic" | "race" | "police" | "district"
    tactic: str  # human-readable tactical intent
    aggression: float = 0.35  # 0..1
    courtesy: float = 0.70  # 0..1
    speed_scale: float = 1.00  # 0.55..1.25
    overtake_bias: float = 0.0  # -1 left .. +1 right
    defend_bias: float = 0.0  # 0..1
    yellow_commit: float = 0.25  # 0..1 (safety-clamped in C too)
    lane_pref: int = 1  # -1 left, 0 auto, +1 right
    yield_to_player: int = 1  # 0/1
    emergency_stop: int = 0  # 0/1
    skill: float = 0.70  # 0..1
    mistake_rate: float = 0.25  # mistakes/min
    no_rubber_band: int = 1  # always 1 (strict fair racing)
    source: str = "fallback"  # "d3" | "fallback" | "d3_gated_fallback"
    confidence: float = 0.0
    latency_ms: float = 0.0
    safety_clamped: bool = False
    ts: float = 0.0

    def to_c_dict(self) -> Dict[str, Any]:
        """Compact JSON shape matching AioTactics in ai_overlay.h."""
        return {
            "id": self.npc_id,
            "role": self.role,
            "tactic": self.tactic,
            "aggression": round(self.aggression, 3),
            "courtesy": round(self.courtesy, 3),
            "speed_scale": round(self.speed_scale, 3),
            "overtake_bias": round(self.overtake_bias, 3),
            "defend_bias": round(self.defend_bias, 3),
            "yellow_commit": round(self.yellow_commit, 3),
            "lane_pref": int(self.lane_pref),
            "yield_to_player": int(self.yield_to_player),
            "emergency_stop": int(self.emergency_stop),
            "skill": round(self.skill, 3),
            "mistake_rate": round(self.mistake_rate, 3),
            "no_rubber_band": int(self.no_rubber_band),
            "src": self.source,
            "conf": round(self.confidence, 3),
            "ms": round(self.latency_ms, 1),
            "clamped": int(self.safety_clamped),
        }


# ---------------------------------------------------------------------------
# Deterministic tactical fallback & hard safety guardrails
# ---------------------------------------------------------------------------
def deterministic_fallback(obs: Dict[str, Any]) -> Tactics:
    """Fast, safe, deterministic tactical decision used when D3 is unavailable,
    times out, or falls below confidence threshold."""
    npc_id = str(obs.get("npc_id", "npc0"))
    role = str(obs.get("role", "traffic"))
    district = str(obs.get("district", "default")).lower()
    base = DISTRICT_DEFAULTS.get(district, DISTRICT_DEFAULTS["default"])
    speed_kmh = float(obs.get("speed_kmh", 0.0))
    limit_kmh = float(obs.get("speed_limit_kmh", 50.0))
    light = str(obs.get("light", "none")).lower()
    dist_stop = float(obs.get("dist_to_stop_m", 999.0))
    incident = bool(obs.get("incident_ahead", False))
    player_closing = bool(obs.get("player_closing", False))
    weather = str(obs.get("weather", "clear")).lower()
    time_of_day = str(obs.get("time", "day")).lower()
    skill = clamp(float(obs.get("skill", 0.70)), 0.0, 1.0)

    weather_scale = 0.86 if weather in ("rain", "snow", "fog") else 1.0
    night_scale = 0.94 if time_of_day == "night" else 1.0

    if role == "district":
        return Tactics(
            npc_id=npc_id,
            role="district",
            tactic="district_profile",
            aggression=clamp(base["aggression"] * weather_scale, 0.1, 0.9),
            courtesy=clamp(base["courtesy"] + (0.08 if weather != "clear" else 0.0), 0.1, 1.0),
            speed_scale=clamp(base["speed_scale"] * weather_scale * night_scale, 0.65, 1.15),
            yellow_commit=clamp(base["yellow_commit"] * weather_scale, 0.1, 0.6),
            source="fallback",
            ts=time.monotonic(),
        )

    if incident:
        clear_l = bool(obs.get("left_lane_clear", False))
        clear_r = bool(obs.get("right_lane_clear", False))
        if clear_l:
            return Tactics(npc_id=npc_id, role=role, tactic="detour_left",
                           aggression=0.25, courtesy=0.90, speed_scale=0.65,
                           overtake_bias=-1.0, lane_pref=-1, emergency_stop=0,
                           skill=skill, source="fallback", ts=time.monotonic())
        if clear_r:
            return Tactics(npc_id=npc_id, role=role, tactic="detour_right",
                           aggression=0.25, courtesy=0.90, speed_scale=0.65,
                           overtake_bias=1.0, lane_pref=1, emergency_stop=0,
                           skill=skill, source="fallback", ts=time.monotonic())
        return Tactics(npc_id=npc_id, role=role, tactic="hazard_stop",
                       aggression=0.10, courtesy=1.0, speed_scale=0.0,
                       emergency_stop=1, skill=skill, source="fallback", ts=time.monotonic())

    if role == "race":
        gap_ahead = float(obs.get("gap_ahead_m", 999.0))
        ahead_v = float(obs.get("ahead_speed_kmh", speed_kmh))
        clear_l = bool(obs.get("left_lane_clear", False))
        clear_r = bool(obs.get("right_lane_clear", False))
        behind_close = bool(obs.get("rival_behind_close", False))
        damage_pct = float(obs.get("damage_pct", 0.0))
        corner_m = float(obs.get("dist_to_corner_m", 200.0))
        dmg_scale = 0.88 if damage_pct > 60 else 0.95 if damage_pct > 30 else 1.0
        agg = clamp(0.45 + 0.40 * skill - (0.18 if damage_pct > 50 else 0.0), 0.2, 0.92)
        if gap_ahead < 22.0 and speed_kmh > ahead_v + 4.0 and corner_m > 35.0:
            if clear_l:
                tactic, obias = "overtake_left", -1.0
            elif clear_r:
                tactic, obias = "overtake_right", 1.0
            else:
                tactic, obias = "follow_draft", 0.0
        elif behind_close and corner_m < 110.0:
            tactic, obias = "defend_inside", 0.0
        elif corner_m < 45.0:
            tactic, obias = "brake_apex", 0.0
        else:
            tactic, obias = "push_pace", 0.0
        return Tactics(
            npc_id=npc_id,
            role="race",
            tactic=tactic,
            aggression=agg,
            courtesy=0.15,
            speed_scale=clamp(1.0 * weather_scale * dmg_scale, 0.72, 1.12),
            overtake_bias=obias,
            defend_bias=0.65 if behind_close else 0.30,
            yellow_commit=0.80,
            lane_pref=0,
            yield_to_player=0,
            skill=skill,
            mistake_rate=clamp((1.0 - skill) * 2.5, 0.1, 2.5),
            no_rubber_band=1,
            source="fallback",
            ts=time.monotonic(),
        )

    # Traffic role
    if light in ("red", "stop_sign", "crosswalk") and dist_stop < 55.0:
        tactic = "stop_compliance"
        ss = clamp(base["speed_scale"] * weather_scale * night_scale, 0.65, 1.0)
        yc = 0.0
    elif light == "yellow" and dist_stop < 45.0:
        v_ms = speed_kmh / 3.6
        d_stop = (v_ms * v_ms) / (2.0 * 3.0)
        tactic = "stop_compliance" if dist_stop >= d_stop * 0.85 else "clear_yellow"
        ss = clamp(base["speed_scale"] * weather_scale * night_scale, 0.65, 1.0)
        yc = 0.25 if tactic == "clear_yellow" else 0.0
    elif player_closing and bool(obs.get("right_lane_clear", True)):
        tactic = "yield_right"
        ss = clamp(base["speed_scale"] * 0.85, 0.60, 0.95)
        yc = base["yellow_commit"]
    elif speed_kmh > limit_kmh * 1.08:
        tactic = "ease_to_limit"
        ss = clamp(base["speed_scale"] * weather_scale, 0.70, 1.0)
        yc = base["yellow_commit"]
    else:
        tactic = "cruise_lane"
        ss = clamp(base["speed_scale"] * weather_scale * night_scale, 0.68, 1.05)
        yc = base["yellow_commit"]

    return Tactics(
        npc_id=npc_id,
        role="traffic",
        tactic=tactic,
        aggression=clamp(base["aggression"] * weather_scale, 0.1, 0.75),
        courtesy=clamp(base["courtesy"] + (0.12 if player_closing else 0.0), 0.2, 1.0),
        speed_scale=ss,
        overtake_bias=0.0,
        defend_bias=0.0,
        yellow_commit=yc,
        lane_pref=1,
        yield_to_player=1,
        skill=skill,
        mistake_rate=0.15,
        no_rubber_band=1,
        source="fallback",
        ts=time.monotonic(),
    )


def enforce_safety(tac: Tactics, obs: Dict[str, Any]) -> Tactics:
    """Hard safety clamp: D3 can never override lights, clearance, or no-cheat."""
    clamped = False
    role = tac.role
    light = str(obs.get("light", "none")).lower()
    dist_stop = float(obs.get("dist_to_stop_m", 999.0))
    clear_l = bool(obs.get("left_lane_clear", True))
    clear_r = bool(obs.get("right_lane_clear", True))
    incident = bool(obs.get("incident_ahead", False))

    # Red / stop sign / crosswalk: strictly forbid rush tactics or high yellow_commit.
    if role == "traffic" and light in ("red", "stop_sign", "crosswalk") and dist_stop < 55.0:
        if tac.tactic not in ("stop_compliance", "hazard_stop"):
            tac.tactic = "stop_compliance"
            clamped = True
        if tac.yellow_commit > 0.0:
            tac.yellow_commit = 0.0
            clamped = True

    # Lane clearance gate: prevent D3 from steering into an occupied lane.
    if tac.tactic in ("overtake_left", "detour_left") and not clear_l:
        tac.tactic = "overtake_right" if (role == "race" and clear_r) else "follow_draft" if role == "race" else "cruise_lane"
        tac.overtake_bias = 1.0 if tac.tactic == "overtake_right" else 0.0
        clamped = True
    elif tac.tactic in ("overtake_right", "detour_right", "yield_right") and not clear_r:
        tac.tactic = "overtake_left" if (role == "race" and clear_l) else "follow_draft" if role == "race" else "cruise_lane"
        tac.overtake_bias = -1.0 if tac.tactic == "overtake_left" else 0.0
        clamped = True

    # Incident with zero clear lanes => hazard stop.
    if incident and not clear_l and not clear_r:
        if tac.emergency_stop != 1 or tac.tactic != "hazard_stop":
            tac.emergency_stop = 1
            tac.tactic = "hazard_stop"
            tac.speed_scale = 0.0
            clamped = True

    # Bound numeric knobs & forbid rubber-banding.
    tac.aggression = clamp(tac.aggression, 0.05, 0.95)
    tac.courtesy = clamp(tac.courtesy, 0.05, 1.0)
    if tac.emergency_stop:
        tac.speed_scale = 0.0
    elif role == "traffic":
        tac.speed_scale = clamp(tac.speed_scale, 0.60, 1.10)
    else:
        tac.speed_scale = clamp(tac.speed_scale, 0.70, 1.12)
    tac.yellow_commit = clamp(tac.yellow_commit, 0.0, 0.85 if role == "race" else 0.50)
    tac.overtake_bias = clamp(tac.overtake_bias, -1.0, 1.0)
    tac.defend_bias = clamp(tac.defend_bias, 0.0, 0.90)
    tac.no_rubber_band = 1
    tac.safety_clamped = clamped
    return tac


# ---------------------------------------------------------------------------
# Compact prompt builder (1 question per request -> ~120-160 tokens -> ~250-320 ms)
# ---------------------------------------------------------------------------
def build_d3_request(obs: Dict[str, Any]) -> Tuple[str, Dict[str, Any]]:
    """Build a minimal /v1/systemone payload tuned for CPU --parallel 1 speed."""
    role = str(obs.get("role", "traffic"))
    if role == "district":
        state = {
            "d": obs.get("district", "downtown"),
            "w": obs.get("weather", "clear"),
            "t": obs.get("time", "day"),
            "traf": obs.get("density", "medium"),
        }
        return "district", {
            "state": state,
            "questions": {
                "style": {
                    "type": "choice",
                    "instructions": "City traffic pace and courtesy?",
                    "criteria": {
                        "calm": "slow and polite",
                        "normal": "steady legal pace",
                        "brisk": "confident brisk flow",
                    },
                }
            },
        }
    if role == "race":
        state = {
            "v": round(float(obs.get("speed_kmh", 0))),
            "gap": round(float(obs.get("gap_ahead_m", 99)), 1),
            "cl": int(bool(obs.get("left_lane_clear", False))),
            "cr": int(bool(obs.get("right_lane_clear", False))),
            "crn": round(float(obs.get("dist_to_corner_m", 200))),
            "bh": int(bool(obs.get("rival_behind_close", False))),
            "dmg": round(float(obs.get("damage_pct", 0))),
        }
        return "race", {
            "state": state,
            "questions": {
                "t": {
                    "type": "choice",
                    "instructions": "Race tactic next 2s?",
                    "criteria": {
                        "draft": "follow behind",
                        "pass_l": "pass left",
                        "pass_r": "pass right",
                        "defend": "hold inside",
                        "push": "fast pace",
                    },
                }
            },
        }
    if obs.get("incident_ahead"):
        state = {
            "v": round(float(obs.get("speed_kmh", 0))),
            "cl": int(bool(obs.get("left_lane_clear", False))),
            "cr": int(bool(obs.get("right_lane_clear", False))),
        }
        return "incident", {
            "state": state,
            "questions": {
                "i": {
                    "type": "choice",
                    "instructions": "Blocked road ahead:",
                    "criteria": {
                        "detour_l": "pass left",
                        "detour_r": "pass right",
                        "stop": "stop hazards",
                    },
                }
            },
        }
    state = {
        "d": obs.get("district", "downtown"),
        "v": round(float(obs.get("speed_kmh", 0))),
        "lim": round(float(obs.get("speed_limit_kmh", 50))),
        "p_fast": int(bool(obs.get("player_closing", False))),
        "gap": round(float(obs.get("lead_gap_m", 30)), 1),
    }
    return "traffic", {
        "state": state,
        "questions": {
            "a": {
                "type": "choice",
                "instructions": "Urban traffic style?",
                "criteria": {
                    "cruise": "hold lane",
                    "yield": "yield right",
                    "cautious": "ease back",
                    "assertive": "keep pace",
                },
            }
        },
    }


def apply_d3_answer(base: Tactics, kind: str, ans: Dict[str, Any],
                    obs: Dict[str, Any], min_conf: float) -> Tactics:
    """Merge a D3 choice into a fallback Tactics object, gated by confidence."""
    qkey = {"district": "style", "race": "t", "incident": "i", "traffic": "a"}[kind]
    entry = ans.get("answers", {}).get(qkey, {})
    choice = str(entry.get("choice", ""))
    conf = float(entry.get("confidence", 0.0))
    base.confidence = conf
    if conf < min_conf or not choice:
        base.source = "d3_gated_fallback"
        return enforce_safety(base, obs)

    base.source = "d3"
    # Blend weight grows gently with confidence so noisy low-conf outputs stay soft.
    w = clamp(0.35 + 0.65 * conf, 0.35, 1.0)
    if kind == "district":
        if choice == "calm":
            base.speed_scale *= 1.0 - 0.10 * w
            base.courtesy = clamp(base.courtesy + 0.15 * w, 0.0, 1.0)
            base.aggression = clamp(base.aggression - 0.12 * w, 0.0, 1.0)
            base.tactic = "district_calm"
        elif choice == "brisk":
            base.speed_scale *= 1.0 + 0.07 * w
            base.aggression = clamp(base.aggression + 0.12 * w, 0.0, 1.0)
            base.tactic = "district_brisk"
        else:
            base.tactic = "district_normal"
    elif kind == "race":
        if choice == "pass_l":
            base.tactic, base.overtake_bias = "overtake_left", -1.0 * w
        elif choice == "pass_r":
            base.tactic, base.overtake_bias = "overtake_right", 1.0 * w
        elif choice == "defend":
            base.tactic, base.defend_bias = "defend_inside", clamp(0.5 + 0.4 * w, 0.0, 0.9)
        elif choice == "push":
            base.tactic = "push_pace"
            base.aggression = clamp(base.aggression + 0.15 * w, 0.0, 0.95)
        else:
            base.tactic = "follow_draft"
    elif kind == "incident":
        if choice == "detour_l":
            base.tactic, base.overtake_bias, base.lane_pref, base.emergency_stop = "detour_left", -1.0, -1, 0
        elif choice == "detour_r":
            base.tactic, base.overtake_bias, base.lane_pref, base.emergency_stop = "detour_right", 1.0, 1, 0
        else:
            base.tactic, base.emergency_stop = "hazard_stop", 1
    else:
        if choice == "yield":
            base.tactic = "yield_right"
            base.courtesy = clamp(base.courtesy + 0.15 * w, 0.0, 1.0)
            base.speed_scale *= 0.92
        elif choice == "cautious":
            base.tactic = "ease_to_limit"
            base.speed_scale *= 1.0 - 0.10 * w
            base.yellow_commit = max(0.0, base.yellow_commit - 0.15 * w)
        elif choice == "assertive":
            base.tactic = "cruise_lane"
            base.speed_scale *= 1.0 + 0.05 * w
            base.aggression = clamp(base.aggression + 0.12 * w, 0.0, 0.75)
        else:
            base.tactic = "cruise_lane"
    return enforce_safety(base, obs)


# ---------------------------------------------------------------------------
# Keep-alive HTTP client with strict timeout + circuit breaker
# ---------------------------------------------------------------------------
class D3KeepAliveClient:
    def __init__(self, url: str = DEFAULT_URL, timeout: float = 0.8,
                 fail_limit: int = 3, cooldown_s: float = 5.0):
        p = urllib.parse.urlparse(url)
        self.host = p.hostname or "127.0.0.1"
        self.port = p.port or (443 if p.scheme == "https" else 80)
        self.path = p.path or "/v1/systemone"
        self.timeout = float(timeout)
        self.fail_limit = int(fail_limit)
        self.cooldown_s = float(cooldown_s)
        self._conn: Optional[http.client.HTTPConnection] = None
        self._fails = 0
        self._open_until = 0.0
        self._lock = threading.Lock()

    def is_circuit_open(self) -> bool:
        return time.monotonic() < self._open_until

    def close(self) -> None:
        with self._lock:
            if self._conn is not None:
                try:
                    self._conn.close()
                except Exception:
                    pass
                self._conn = None

    def post(self, payload: Dict[str, Any]) -> Tuple[Dict[str, Any], float]:
        if self.is_circuit_open():
            raise RuntimeError("d3_circuit_open")
        body = json.dumps(payload, separators=(",", ":")).encode()
        t0 = time.perf_counter()
        with self._lock:
            for attempt in range(2):
                try:
                    if self._conn is None:
                        self._conn = http.client.HTTPConnection(
                            self.host, self.port, timeout=self.timeout
                        )
                    self._conn.request(
                        "POST",
                        self.path,
                        body=body,
                        headers={
                            "Content-Type": "application/json",
                            "Connection": "keep-alive",
                        },
                    )
                    resp = self._conn.getresponse()
                    raw = resp.read()
                    if resp.status != 200:
                        raise RuntimeError(f"http_{resp.status}")
                    data = json.loads(raw.decode())
                    self._fails = 0
                    return data, (time.perf_counter() - t0) * 1000.0
                except (http.client.HTTPException, OSError):
                    if self._conn is not None:
                        try:
                            self._conn.close()
                        except Exception:
                            pass
                        self._conn = None
                    if attempt == 1:
                        self._fails += 1
                        if self._fails >= self.fail_limit:
                            self._open_until = time.monotonic() + self.cooldown_s
                        raise
        raise RuntimeError("d3_unreachable")


# ---------------------------------------------------------------------------
# Async cached tactical engine (never blocks caller / gameplay)
# ---------------------------------------------------------------------------
class NpcTacticsEngine:
    """Non-blocking tactical advisor backed by a single D3 worker thread.

    `request_and_get(obs)` ALWAYS returns immediately (<0.1 ms) with either a
    fresh cached D3 decision or the deterministic safe fallback, while queuing
    a newest-wins refresh for the background worker when TTL expires.
    """

    def __init__(self, url: str = DEFAULT_URL, timeout: float = 0.8,
                 npc_ttl_s: float = 4.0, district_ttl_s: float = 25.0,
                 min_confidence: float = 0.25, enable_d3: bool = True,
                 max_pending: int = 16):
        self.client = D3KeepAliveClient(url=url, timeout=timeout) if enable_d3 else None
        self.npc_ttl_s = float(npc_ttl_s)
        self.district_ttl_s = float(district_ttl_s)
        self.min_confidence = float(min_confidence)
        self.max_pending = int(max_pending)
        self._lock = threading.Lock()
        self._cache: Dict[str, Tactics] = {}
        self._pending: Dict[str, Tuple[int, float, Dict[str, Any]]] = {}
        self._inflight: set[str] = set()
        self._wake = threading.Event()
        self._stop = threading.Event()
        self.stats = {"d3_ok": 0, "d3_err": 0, "d3_gated": 0, "cache_hit": 0, "fallback": 0}
        self._worker: Optional[threading.Thread] = None
        if enable_d3:
            self._worker = threading.Thread(target=self._run, name="npc-d3", daemon=True)
            self._worker.start()

    def close(self) -> None:
        self._stop.set()
        self._wake.set()
        if self._worker is not None:
            self._worker.join(timeout=1.5)
        if self.client is not None:
            self.client.close()

    def _ttl_for(self, role: str) -> float:
        return self.district_ttl_s if role == "district" else self.npc_ttl_s

    def _priority_for(self, obs: Dict[str, Any]) -> int:
        if obs.get("incident_ahead"):
            return 0
        role = obs.get("role", "traffic")
        if role == "race":
            return 1 if float(obs.get("dist_to_player_m", 999)) < 80 else 2
        if obs.get("player_closing"):
            return 1
        if role == "district":
            return 3
        return 4

    def request_and_get(self, obs: Dict[str, Any]) -> Tactics:
        npc_id = str(obs.get("npc_id", "npc0"))
        role = str(obs.get("role", "traffic"))
        now = time.monotonic()
        ttl = self._ttl_for(role)
        with self._lock:
            cached = self._cache.get(npc_id)
            expired = (cached is None) or ((now - cached.ts) >= ttl)
            if self.client is not None and expired and npc_id not in self._inflight:
                if not self.client.is_circuit_open():
                    prio = self._priority_for(obs)
                    # Coalesce newest observation per NPC; bound total pending.
                    if npc_id not in self._pending and len(self._pending) >= self.max_pending:
                        worst_id = max(self._pending, key=lambda k: (self._pending[k][0], -self._pending[k][1]))
                        if prio <= self._pending[worst_id][0]:
                            del self._pending[worst_id]
                            self._pending[npc_id] = (prio, now, dict(obs))
                    else:
                        self._pending[npc_id] = (prio, now, dict(obs))
                    self._wake.set()
            if cached is not None and (now - cached.ts) < ttl * 2.0:
                self.stats["cache_hit"] += 1
                # Always re-run hard safety against the CURRENT observation!
                fresh = dataclasses.replace(cached)
                return enforce_safety(fresh, obs)
        self.stats["fallback"] += 1
        return enforce_safety(deterministic_fallback(obs), obs)

    def _run(self) -> None:
        while not self._stop.is_set():
            item = None
            with self._lock:
                if self._pending:
                    best_id = min(self._pending, key=lambda k: (self._pending[k][0], self._pending[k][1]))
                    _, _, obs = self._pending.pop(best_id)
                    self._inflight.add(best_id)
                    item = (best_id, obs)
            if item is None:
                self._wake.wait(0.25)
                self._wake.clear()
                continue
            npc_id, obs = item
            base = deterministic_fallback(obs)
            try:
                kind, payload = build_d3_request(obs)
                raw, lat_ms = self.client.post(payload)  # type: ignore[union-attr]
                base.latency_ms = lat_ms
                tac = apply_d3_answer(base, kind, raw, obs, self.min_confidence)
                tac.ts = time.monotonic()
                if tac.source == "d3":
                    self.stats["d3_ok"] += 1
                else:
                    self.stats["d3_gated"] += 1
            except Exception:
                tac = enforce_safety(base, obs)
                tac.ts = time.monotonic()
                self.stats["d3_err"] += 1
            with self._lock:
                self._inflight.discard(npc_id)
                self._cache[npc_id] = tac

    def dump_table(self) -> List[Dict[str, Any]]:
        with self._lock:
            return [t.to_c_dict() for t in self._cache.values()]


# ---------------------------------------------------------------------------
# Scenarios, benchmark & CLI
# ---------------------------------------------------------------------------
SCENARIOS: List[Dict[str, Any]] = [
    {"npc_id": "dist_downtown", "role": "district", "district": "downtown",
     "weather": "rain", "time": "night", "density": "heavy"},
    {"npc_id": "dist_express", "role": "district", "district": "expressway",
     "weather": "clear", "time": "day", "density": "medium"},
    {"npc_id": "traf_red", "role": "traffic", "district": "downtown",
     "speed_kmh": 38, "speed_limit_kmh": 50, "light": "red",
     "dist_to_stop_m": 18, "lead_gap_m": 40, "left_lane_clear": True, "right_lane_clear": True},
    {"npc_id": "traf_yellow_stop", "role": "traffic", "district": "downtown",
     "speed_kmh": 42, "speed_limit_kmh": 50, "light": "yellow",
     "dist_to_stop_m": 28, "lead_gap_m": 35, "left_lane_clear": True, "right_lane_clear": True},
    {"npc_id": "traf_yield_player", "role": "traffic", "district": "industrial",
     "speed_kmh": 48, "speed_limit_kmh": 50, "light": "green",
     "player_closing": True, "lead_gap_m": 35, "right_lane_clear": True, "left_lane_clear": False},
    {"npc_id": "traf_incident_blocked", "role": "traffic", "district": "downtown",
     "speed_kmh": 25, "speed_limit_kmh": 50, "incident_ahead": True,
     "left_lane_clear": False, "right_lane_clear": False},
    {"npc_id": "traf_incident_detour", "role": "traffic", "district": "park",
     "speed_kmh": 30, "speed_limit_kmh": 45, "incident_ahead": True,
     "left_lane_clear": True, "right_lane_clear": False},
    {"npc_id": "race_overtake_left", "role": "race", "district": "expressway",
     "speed_kmh": 152, "ahead_speed_kmh": 134, "gap_ahead_m": 12,
     "left_lane_clear": True, "right_lane_clear": False, "dist_to_corner_m": 130,
     "skill": 0.85, "damage_pct": 8},
    {"npc_id": "race_defend", "role": "race", "district": "downtown",
     "speed_kmh": 118, "gap_ahead_m": 65, "rival_behind_close": True,
     "left_lane_clear": True, "right_lane_clear": True, "dist_to_corner_m": 70,
     "skill": 0.72, "damage_pct": 18},
    {"npc_id": "race_damaged", "role": "race", "district": "industrial",
     "speed_kmh": 108, "gap_ahead_m": 40, "left_lane_clear": False,
     "right_lane_clear": False, "dist_to_corner_m": 80, "skill": 0.45, "damage_pct": 72},
]


def percentile(vals: List[float], p: float) -> float:
    if not vals:
        return 0.0
    s = sorted(vals)
    idx = min(len(s) - 1, max(0, int(round((len(s) - 1) * p))))
    return s[idx]


def run_benchmark(url: str, runs: int = 6) -> Dict[str, Any]:
    client = D3KeepAliveClient(url=url, timeout=5.0)
    results: Dict[str, Any] = {"url": url, "runs": runs, "profiles": {}}
    probes = [SCENARIOS[2], SCENARIOS[7], SCENARIOS[0]]
    try:
        for obs in probes:
            kind, payload = build_d3_request(obs)
            latencies: List[float] = []
            toks = 0
            last_conf = 0.0
            for _ in range(runs):
                raw, ms = client.post(payload)
                latencies.append(ms)
                toks = int(raw.get("usage", {}).get("input_tokens", 0))
                ans_map = raw.get("answers", {})
                if ans_map:
                    first = next(iter(ans_map.values()))
                    last_conf = float(first.get("confidence", 0.0))
            results["profiles"][kind] = {
                "input_tokens": toks,
                "min_ms": round(min(latencies), 1),
                "p50_ms": round(percentile(latencies, 0.50), 1),
                "p95_ms": round(percentile(latencies, 0.95), 1),
                "max_ms": round(max(latencies), 1),
                "ms_per_tok": round(percentile(latencies, 0.50) / max(1, toks), 2),
                "sample_conf": round(last_conf, 3),
            }
    finally:
        client.close()
    return results


def run_scenarios(url: str, live: bool, timeout: float, min_conf: float,
                  out_path: Optional[str]) -> List[Dict[str, Any]]:
    rows: List[Dict[str, Any]] = []
    client = D3KeepAliveClient(url=url, timeout=timeout) if live else None
    try:
        for obs in SCENARIOS:
            base = deterministic_fallback(obs)
            if live and client is not None:
                try:
                    kind, payload = build_d3_request(obs)
                    raw, ms = client.post(payload)
                    base.latency_ms = ms
                    tac = apply_d3_answer(base, kind, raw, obs, min_conf)
                except Exception:
                    tac = enforce_safety(base, obs)
            else:
                tac = enforce_safety(base, obs)
            rows.append(tac.to_c_dict())
    finally:
        if client is not None:
            client.close()
    if out_path:
        Path(out_path).write_text(json.dumps(rows, indent=2) + "\n")
    return rows


def print_table(rows: List[Dict[str, Any]]) -> None:
    hdr = f"{'npc_id':22s} {'role':8s} {'tactic':18s} {'src':17s} {'conf':5s} {'ms':6s} {'spd':5s} {'agg':5s} {'crt':5s} {'clmp'}"
    print(hdr)
    print("-" * len(hdr))
    for r in rows:
        print(
            f"{r['id']:22s} {r['role']:8s} {r['tactic']:18s} {r['src']:17s} "
            f"{r['conf']:5.2f} {r['ms']:6.1f} {r['speed_scale']:5.2f} "
            f"{r['aggression']:5.2f} {r['courtesy']:5.2f} {r['clamped']}"
        )


def main() -> int:
    ap = argparse.ArgumentParser(description="NPC tactical decision layer for Midtown Madness Remix")
    sub = ap.add_subparsers(dest="cmd")
    p_bench = sub.add_parser("bench", help="Benchmark local /v1/systemone latency")
    p_bench.add_argument("--url", default=DEFAULT_URL)
    p_bench.add_argument("--runs", type=int, default=6)
    p_sc = sub.add_parser("scenarios", help="Run scenario matrix (offline or live D3)")
    p_sc.add_argument("--url", default=DEFAULT_URL)
    p_sc.add_argument("--live", action="store_true")
    p_sc.add_argument("--timeout", type=float, default=0.8)
    p_sc.add_argument("--min-conf", type=float, default=0.25)
    p_sc.add_argument("--out", default="")
    args = ap.parse_args()

    if args.cmd == "bench":
        res = run_benchmark(args.url, args.runs)
        print(json.dumps(res, indent=2))
        return 0
    if args.cmd == "scenarios":
        rows = run_scenarios(args.url, args.live, args.timeout, args.min_conf, args.out or None)
        print_table(rows)
        return 0
    # Default: offline scenario table
    print_table(run_scenarios(DEFAULT_URL, False, 0.8, 0.25, None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
