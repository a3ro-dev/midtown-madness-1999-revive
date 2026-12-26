#!/usr/bin/env python3
"""Driving-test examiner and international driving-permit (IDP) curriculum.

Pure Python stdlib only. Read-only against mcb.py: accepts a sequence of
telemetry state dicts as produced by mcb.Bridge.state() (or JSON logs of them),
plus optional signal/map fields once wired into agent.bin pad[].

Usage:
  python3 school.py evaluate LOG.json [--curriculum idp_city] [--speed-limit 50]
  python3 school.py live [--curriculum idp_city] [--seconds 60] [--out log.json]
  python3 school.py curricula
  python3 school.py schema
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass, field
import json
import math
from pathlib import Path
import sys
import time
from typing import Any, Dict, List, Optional, Sequence, Tuple

G_MS2 = 9.80665
COACH_MAX_LEN = 56

SEVERITY_PENALTY = {
    "info": 0,
    "minor": 2,
    "major": 6,
    "critical": 15,
}

# Recommended agent.bin pad[0..19] (bytes 176..255, 20 x uint32/float32)
# layout so driving.h + vehicle.h + signals.h + AI map queries feed school.py
# without breaking any existing field offset (0..175).
RECOMMENDED_PAD_LAYOUT = [
    ("pad[0]", 176, "u32", "sig_bits", "Packed 32-bit snapshot from signals.h sigPackBits()"),
    ("pad[1]", 180, "f32", "wiper_pos", "Wiper blade position 0..1 for cockpit/HUD"),
    ("pad[2]", 184, "f32", "lane_offset_m", "Signed offset from current lane center (m, + = right)"),
    ("pad[3]", 188, "f32", "lane_width_m", "Current lane width (m, default 3.5)"),
    ("pad[4]", 192, "f32", "road_heading_deg", "Current road tangent heading (deg)"),
    ("pad[5]", 196, "f32", "road_curvature", "Signed road curvature (1/m)"),
    ("pad[6]", 200, "f32", "lane_confidence", "0..1 confidence of AI-map lane match"),
    ("pad[7]", 204, "f32", "speed_limit_kmh", "Active road speed limit (km/h)"),
    ("pad[8]", 208, "f32", "lead_dist_m", "Distance to nearest ahead vehicle in lane (m, <0 none)"),
    ("pad[9]", 212, "f32", "lead_speed_ms", "Longitudinal speed of lead vehicle (m/s)"),
    ("pad[10]", 216, "f32", "stop_sign_dist_m", "Distance to next stop line (m, <0 none)"),
    ("pad[11]", 220, "f32", "grade_pct", "Road slope percent (+ uphill, - downhill)"),
    ("pad[12]", 224, "u32", "road_flags", "bit0=off_road, bit1=stop_zone, bit2=in_intersection, bit3=wrong_way"),
    ("pad[13]", 228, "u32", "weather", "mmWeather enum: 0=Sun, 1=Fog, 2=Rain, 3=Snow"),
    ("pad[14]", 232, "u32", "wheel_surface", "4 x 8-bit surface codes (FL, FR, BL, BR)"),
    ("pad[15]", 236, "f32", "clutch", "Clutch pedal 0..1 (1=disengaged)"),
    ("pad[16]", 240, "f32", "steer_cmd", "Raw normalized driver steering input (-1..+1)"),
    ("pad[17]", 244, "u32", "mirror_events", "Rolling counter/mask of L/R/Rear check button taps"),
    ("pad[18]", 248, "f32", "target_heading_deg", "Optional parking bay heading target (deg)"),
    ("pad[19]", 252, "u32", "schema_ver", "Extension version (1) so readers detect populated pad[]"),
]

# Required extra inputs documented per rule.
RULE_INPUT_SPEC = {
    "lane_keeping": {
        "available": ["pos", "forward", "vel", "lateral_speed", "steering", "yaw_rate", "heading_deg", "speed_ms"],
        "recommended_pad": ["lane_offset_m", "lane_width_m", "road_heading_deg", "road_curvature", "lane_confidence", "road_flags"],
        "fallback": "Cross-track drift & lateral oscillation heuristic on straight segments.",
    },
    "indicator_usage": {
        "available": ["heading_deg", "yaw_rate", "speed_ms", "steering"],
        "recommended_pad": ["sig_bits (turn_state, lamp_turn_left/right, lamp_hazard, turn_mode)"],
        "fallback": "Marked unavailable when no signal field is present in log.",
    },
    "stop_sign_compliance": {
        "available": ["speed_kmh", "dt_ms", "brakes", "pos"],
        "recommended_pad": ["stop_sign_dist_m", "road_flags (stop_zone)"],
        "fallback": "Detects low-speed stop attempts (<12 km/h -> accelerate) as rolling vs full stop.",
    },
    "speed_limit": {
        "available": ["speed_kmh"],
        "recommended_pad": ["speed_limit_kmh"],
        "fallback": "Uses curriculum default speed limit (or --speed-limit).",
    },
    "following_headway": {
        "available": ["speed_ms"],
        "recommended_pad": ["lead_dist_m", "lead_speed_ms", "weather"],
        "fallback": "Marked unavailable when lead_dist_m is absent.",
    },
    "safe_cornering": {
        "available": ["forward_speed", "lateral_speed", "yaw_rate", "brakes", "speed_kmh"],
        "recommended_pad": ["weather", "wheel_surface"],
        "fallback": "Uses rigid-body |forward_speed * yaw_rate| and slip angle.",
    },
    "smoothness": {
        "available": ["forward_speed", "throttle", "brakes", "damage_pct", "dt_ms"],
        "recommended_pad": ["lead_dist_m (exempts emergency braking)"],
        "fallback": "Longitudinal acceleration, jerk, brake/throttle rate of change.",
    },
    "smooth_steering": {
        "available": ["steering", "speed_kmh", "yaw_rate"],
        "recommended_pad": ["steer_cmd (raw stick before shaping)"],
        "fallback": "Steering rate and oscillation reversal count.",
    },
    "reverse_parking": {
        "available": ["gear", "speed_kmh", "forward_speed", "handbrake", "heading_deg"],
        "recommended_pad": ["sig_bits (park_gear, handbrake_latched)", "mirror_events", "target_heading_deg"],
        "fallback": "Checks reverse speed, moving R<->D shift, and handbrake at park.",
    },
    "hill_start": {
        "available": ["forward (pitch via forward[1])", "speed_kmh", "forward_speed", "handbrake", "gear", "throttle"],
        "recommended_pad": ["grade_pct", "sig_bits (handbrake_latched)"],
        "fallback": "Uses forward[1] slope estimate when grade_pct is absent.",
    },
    "mirror_checks": {
        "available": ["gear", "speed_kmh", "heading_deg", "yaw_rate"],
        "recommended_pad": ["sig_bits (check_left/right/rear)", "mirror_events"],
        "fallback": "Marked unavailable when no mirror-check input channel is present.",
    },
    "gear_discipline": {
        "available": ["auto_gear", "gear", "num_gears", "rpm", "redline", "throttle", "speed_kmh", "forward_speed", "yaw_rate"],
        "recommended_pad": ["clutch", "sig_bits (stalled)"],
        "fallback": "Skips clutch-specific checks; evaluates lugging, over-rev, coasting, corner shifts.",
    },
    "eco_sport": {
        "available": ["rpm", "redline", "throttle", "brakes", "forward_speed", "speed_kmh", "yaw_rate", "steering"],
        "recommended_pad": ["wheel_surface", "weather"],
        "fallback": "Scores both eco efficiency (0-100) and sport control (0-100).",
    },
    "collision": {
        "available": ["damage_pct"],
        "recommended_pad": [],
        "fallback": "Flags damage_pct jumps > 0.2% as collisions.",
    },
}


@dataclass(frozen=True)
class Curriculum:
    name: str
    title: str
    profile: str  # "standard", "eco", "sport"
    speed_limit_kmh: float
    speed_tolerance_kmh: float = 4.0
    max_penalty: int = 15
    max_major: int = 1
    fail_on_critical: bool = True
    strict_stops: bool = False
    lat_g_minor: float = 0.45
    lat_g_major: float = 0.65
    lat_g_critical: float = 0.85
    eco_upshift_rpm_ratio: float = 0.58
    min_indicator_lead_s: float = 1.5
    max_reverse_kmh: float = 15.0
    dry_headway_warn_s: float = 2.0
    wet_headway_warn_s: float = 3.0


CURRICULA: Dict[str, Curriculum] = {
    "idp_city": Curriculum(
        name="idp_city",
        title="IDP City Road Test",
        profile="standard",
        speed_limit_kmh=50.0,
        speed_tolerance_kmh=4.0,
        max_penalty=15,
        max_major=1,
        fail_on_critical=True,
        strict_stops=False,
    ),
    "idp_highway": Curriculum(
        name="idp_highway",
        title="IDP Highway & Merge",
        profile="standard",
        speed_limit_kmh=100.0,
        speed_tolerance_kmh=5.0,
        max_penalty=15,
        max_major=1,
        fail_on_critical=True,
        lat_g_minor=0.38,
        lat_g_major=0.55,
        lat_g_critical=0.75,
    ),
    "parking_hill": Curriculum(
        name="parking_hill",
        title="Reverse, Parking & Hill Start",
        profile="standard",
        speed_limit_kmh=30.0,
        speed_tolerance_kmh=3.0,
        max_penalty=12,
        max_major=1,
        fail_on_critical=True,
        max_reverse_kmh=12.0,
    ),
    "eco_drive": Curriculum(
        name="eco_drive",
        title="Eco-Driving Assessment",
        profile="eco",
        speed_limit_kmh=60.0,
        speed_tolerance_kmh=3.0,
        max_penalty=16,
        max_major=2,
        fail_on_critical=True,
        lat_g_minor=0.36,
        lat_g_major=0.55,
        lat_g_critical=0.75,
        eco_upshift_rpm_ratio=0.50,
    ),
    "track_sport": Curriculum(
        name="track_sport",
        title="Sport Control Assessment",
        profile="sport",
        speed_limit_kmh=160.0,
        speed_tolerance_kmh=10.0,
        max_penalty=20,
        max_major=2,
        fail_on_critical=True,
        lat_g_minor=0.95,
        lat_g_major=1.15,
        lat_g_critical=1.35,
        eco_upshift_rpm_ratio=0.92,
    ),
}


@dataclass
class RuleEvent:
    t: float
    rule: str
    severity: str  # info, minor, major, critical
    penalty: int
    message: str
    hint: str
    data: Dict[str, Any] = field(default_factory=dict)


@dataclass
class RuleReport:
    rule: str
    status: str  # pass, warn, fail, unavailable, n/a
    score: Optional[int]
    penalty: int
    event_count: int
    note: str
    recommended_pad: List[str] = field(default_factory=list)


@dataclass
class ExamResult:
    curriculum: str
    title: str
    profile: str
    duration_s: float
    samples: int
    passed: bool
    score: int
    penalty_points: int
    counts: Dict[str, int]
    eco_score: int
    sport_score: int
    fail_reasons: List[str]
    coach_hints: List[str]
    rules: Dict[str, RuleReport]
    events: List[RuleEvent]

    def to_dict(self) -> Dict[str, Any]:
        return asdict(self)


def _clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else hi if v > hi else v


def _wrap_deg(d: float) -> float:
    while d > 180.0:
        d -= 360.0
    while d < -180.0:
        d += 360.0
    return d


def _short_hint(text: str) -> str:
    text = " ".join(text.strip().split())
    if len(text) <= COACH_MAX_LEN:
        return text
    return text[: COACH_MAX_LEN - 3].rstrip() + "..."


def _decode_sig_bits(bits: int) -> Dict[str, Any]:
    turn_state = bits & 3
    turn_name = {0: "off", 1: "left", 2: "right"}.get(turn_state, "off")
    hazard = bool((bits >> 4) & 1)
    if hazard:
        turn_name = "hazard"
    return {
        "turn_signal": turn_name,
        "lamp_turn_left": bool((bits >> 2) & 1),
        "lamp_turn_right": bool((bits >> 3) & 1),
        "hazard": hazard,
        "light_switch": (bits >> 5) & 3,
        "lamp_low": bool((bits >> 7) & 1),
        "lamp_high": bool((bits >> 8) & 1),
        "lamp_brake": bool((bits >> 9) & 1),
        "lamp_reverse": bool((bits >> 10) & 1),
        "horn_active": bool((bits >> 11) & 1),
        "wiper_mode": (bits >> 12) & 3,
        "washer_spray": bool((bits >> 14) & 1),
        "ignition": (bits >> 15) & 3,
        "engine_running": bool((bits >> 17) & 1),
        "stalled": bool((bits >> 18) & 1),
        "handbrake_latched": bool((bits >> 19) & 1),
        "park_gear": bool((bits >> 20) & 1),
        "check_left": bool((bits >> 21) & 1),
        "check_right": bool((bits >> 22) & 1),
        "check_rear": bool((bits >> 23) & 1),
        "turn_mode": (bits >> 25) & 3,
    }


def _extract_turn_signal(s: Dict[str, Any], sig: Optional[Dict[str, Any]]) -> Optional[str]:
    if "turn_signal" in s and s["turn_signal"] is not None:
        val = str(s["turn_signal"]).lower().strip()
        if val in ("off", "none", ""):
            return "off"
        if val in ("left", "l", "right", "r", "hazard", "both"):
            return {"l": "left", "r": "right", "both": "hazard"}.get(val, val)
    if "lamp_hazard" in s or "lamp_turn_left" in s or "lamp_turn_right" in s:
        if s.get("lamp_hazard") or s.get("hazard"):
            return "hazard"
        left = bool(s.get("lamp_turn_left"))
        right = bool(s.get("lamp_turn_right"))
        if left and right:
            return "hazard"
        return "left" if left else ("right" if right else "off")
    if "turn_state" in s and s["turn_state"] is not None:
        return {0: "off", 1: "left", 2: "right"}.get(int(s["turn_state"]), "off")
    if sig is not None:
        return sig["turn_signal"]
    return None


def _extract_mirror_checks(s: Dict[str, Any], sig: Optional[Dict[str, Any]]) -> Tuple[bool, List[str]]:
    present = False
    hits: List[str] = []
    if "mirror_check" in s:
        present = True
        mc = s["mirror_check"]
        if isinstance(mc, str):
            for tok in mc.lower().replace(",", " ").split():
                if tok in ("left", "right", "rear"):
                    hits.append(tok)
        elif isinstance(mc, (list, tuple, set)):
            for tok in mc:
                t = str(tok).lower()
                if t in ("left", "right", "rear"):
                    hits.append(t)
    if any(k in s for k in ("check_left", "check_right", "check_rear")):
        present = True
        if s.get("check_left"):
            hits.append("left")
        if s.get("check_right"):
            hits.append("right")
        if s.get("check_rear"):
            hits.append("rear")
    if sig is not None:
        present = True
        if sig["check_left"]:
            hits.append("left")
        if sig["check_right"]:
            hits.append("right")
        if sig["check_rear"]:
            hits.append("rear")
    return present, hits


def _is_wet(s: Dict[str, Any]) -> bool:
    w = s.get("weather")
    if isinstance(w, str):
        return w.lower() in ("rain", "snow", "wet", "ice")
    if isinstance(w, (int, float)):
        return int(w) in (2, 3)
    return False


def _normalize_samples(raw_samples: Sequence[Dict[str, Any]]) -> List[Dict[str, Any]]:
    """Convert raw mcb.py dicts (or user-play-1.json dicts) into uniform frames."""
    if not raw_samples:
        return []
    observed_max_rpm = max((float(s.get("rpm", 0.0) or 0.0) for s in raw_samples), default=0.0)
    fallback_redline = max(7000.0, observed_max_rpm * 1.05)

    out: List[Dict[str, Any]] = []
    t_cur = 0.0
    prev_t_key: Optional[float] = None
    prev_clock: Optional[float] = None
    prev_tick: Optional[float] = None
    prev_hdg: Optional[float] = None

    for i, s in enumerate(raw_samples):
        if s.get("menu") is True or s.get("ready") is False:
            continue
        # Timebase resolution priority: t (s) -> clock_ms -> tick -> dt_ms
        dt = 0.0
        if "t" in s and s["t"] is not None:
            tk = float(s["t"])
            if prev_t_key is None:
                dt = float(s.get("dt_ms", 0.0) or 0.0) * 0.001
            else:
                dt = tk - prev_t_key
            prev_t_key = tk
            t_cur = tk
        elif "clock_ms" in s and s["clock_ms"] is not None:
            ck = float(s["clock_ms"]) * 0.001
            if prev_clock is None:
                dt = float(s.get("dt_ms", 0.0) or 0.0) * 0.001
            else:
                dt = ck - prev_clock
            prev_clock = ck
            t_cur += dt if i > 0 else 0.0
        elif "tick" in s and s["tick"] is not None:
            tk = float(s["tick"]) * 0.001
            if prev_tick is None:
                dt = float(s.get("dt_ms", 0.0) or 0.0) * 0.001
            else:
                dt = tk - prev_tick
            prev_tick = tk
            t_cur += dt if i > 0 else 0.0
        else:
            dt = float(s.get("dt_ms", 50.0) or 50.0) * 0.001
            t_cur += dt if i > 0 else 0.0

        if dt < 0.0 or dt > 2.0:
            dt = 0.0

        sig = _decode_sig_bits(int(s["sig_bits"])) if s.get("sig_bits") is not None else None
        speed_kmh = float(s.get("speed_kmh", float(s.get("speed_ms", 0.0) or 0.0) * 3.6) or 0.0)
        speed_ms = float(s.get("speed_ms", speed_kmh / 3.6) or 0.0)
        fwd_spd = float(s.get("forward_speed", speed_ms) or 0.0)
        lat_spd = float(s.get("lateral_speed", 0.0) or 0.0)
        yaw_rate = float(s.get("yaw_rate", 0.0) or 0.0)
        heading_deg = float(s.get("heading_deg", 0.0) or 0.0)
        pos = s.get("pos") or [0.0, 0.0, 0.0]
        fwd = s.get("forward")
        if fwd is not None and len(fwd) >= 2:
            grade_pct = float(fwd[1]) * 100.0
        else:
            grade_pct = None
        if s.get("grade_pct") is not None:
            grade_pct = float(s["grade_pct"])

        # Fallback yaw_rate from heading delta if missing
        if "yaw_rate" not in s and prev_hdg is not None and dt > 1e-3:
            yaw_rate = math.radians(_wrap_deg(heading_deg - prev_hdg)) / dt
        prev_hdg = heading_deg

        redline = float(s.get("redline") or 0.0)
        if redline <= 0.0:
            redline = fallback_redline

        mc_present, mc_hits = _extract_mirror_checks(s, sig)
        handbrake = float(s.get("handbrake", 0.0) or 0.0)
        hb_latched = bool(s.get("handbrake_latched")) or (sig["handbrake_latched"] if sig else False)
        park_gear = bool(s.get("park_gear")) or (sig["park_gear"] if sig else False)
        has_park_field = ("park_gear" in s) or (sig is not None)

        out.append({
            "t": t_cur,
            "dt": dt,
            "speed_kmh": speed_kmh,
            "speed_ms": speed_ms,
            "forward_speed": fwd_spd,
            "lateral_speed": lat_spd,
            "yaw_rate": yaw_rate,
            "heading_deg": heading_deg,
            "pos": (float(pos[0]), float(pos[1]), float(pos[2])),
            "steering": float(s.get("steering", 0.0) or 0.0),
            "throttle": _clamp(float(s.get("throttle", 0.0) or 0.0), 0.0, 1.0),
            "brakes": _clamp(float(s.get("brakes", 0.0) or 0.0), 0.0, 1.0),
            "handbrake": handbrake,
            "handbrake_latched": hb_latched,
            "park_gear": park_gear,
            "has_park_field": has_park_field,
            "gear": int(s.get("gear", 2)),
            "auto_gear": bool(s.get("auto_gear")) if "auto_gear" in s else None,
            "num_gears": int(s.get("num_gears", 6) or 6),
            "rpm": float(s.get("rpm", 0.0) or 0.0),
            "redline": redline,
            "damage_pct": float(s.get("damage_pct", 0.0) or 0.0),
            "turn_signal": _extract_turn_signal(s, sig),
            "lane_offset_m": float(s["lane_offset_m"]) if s.get("lane_offset_m") is not None else None,
            "lane_width_m": float(s.get("lane_width_m", 3.5) or 3.5),
            "speed_limit_kmh": float(s["speed_limit_kmh"]) if s.get("speed_limit_kmh") is not None else None,
            "lead_dist_m": float(s["lead_dist_m"]) if s.get("lead_dist_m") is not None else None,
            "lead_speed_ms": float(s["lead_speed_ms"]) if s.get("lead_speed_ms") is not None else None,
            "stop_sign_dist_m": float(s["stop_sign_dist_m"]) if s.get("stop_sign_dist_m") is not None else None,
            "stop_sign_id": s.get("stop_sign_id"),
            "grade_pct": grade_pct,
            "wet": _is_wet(s),
            "mirror_present": mc_present,
            "mirror_hits": mc_hits,
            "stalled": bool(s.get("stalled")) or (sig["stalled"] if sig else False),
            "stop_reason": s.get("stop_reason"),
            "target_heading_deg": float(s["target_heading_deg"]) if s.get("target_heading_deg") is not None else None,
            "has_turn_signal": _extract_turn_signal(s, sig) is not None,
        })
    return out


class _Recorder:
    def __init__(self) -> None:
        self.events: List[RuleEvent] = []
        self._cooldown: Dict[Tuple[str, str], float] = {}

    def emit(self, t: float, rule: str, severity: str, message: str, hint: str,
             cooldown_s: float = 0.0, tag: str = "", penalty: Optional[int] = None,
             **data: Any) -> None:
        key = (rule, tag or severity)
        if cooldown_s > 0.0:
            last = self._cooldown.get(key)
            if last is not None and (t - last) < cooldown_s:
                return
        self._cooldown[key] = t
        pen = SEVERITY_PENALTY[severity] if penalty is None else penalty
        self.events.append(RuleEvent(
            t=round(t, 3),
            rule=rule,
            severity=severity,
            penalty=pen,
            message=message,
            hint=_short_hint(hint),
            data=data,
        ))


def _check_collisions(frames: List[Dict[str, Any]], rec: _Recorder) -> str:
    for i in range(1, len(frames)):
        dp = frames[i]["damage_pct"] - frames[i - 1]["damage_pct"]
        if dp > 0.2:
            sev = "critical" if dp >= 1.0 else "major"
            rec.emit(
                frames[i]["t"], "collision", sev,
                f"Vehicle impact (+{dp:.1f}% damage)",
                "Impact! Keep safe space and slow down.",
                cooldown_s=1.0, tag="impact", delta_pct=round(dp, 2),
            )
    return "evaluated"


def _check_lane_keeping(frames: List[Dict[str, Any]], rec: _Recorder) -> Tuple[str, str]:
    has_lane = any(f["lane_offset_m"] is not None for f in frames)
    if has_lane:
        warn_t = 0.0
        crit_t = 0.0
        for f in frames:
            off = f["lane_offset_m"]
            if off is None or f["speed_kmh"] < 15.0:
                warn_t = crit_t = 0.0
                continue
            half_lane = f["lane_width_m"] * 0.5
            # Typical passenger car width ~1.8m -> half-width 0.9m.
            depart = max(0.75, half_lane - 0.90)
            warn = depart * 0.65
            aoff = abs(off)
            if aoff > depart:
                crit_t += f["dt"]
                if crit_t >= 0.6:
                    side = "right" if off > 0 else "left"
                    rec.emit(
                        f["t"], "lane_keeping", "major",
                        f"Lane departure {aoff:.2f}m {side}",
                        f"Stay centered; drifting {side} of lane.",
                        cooldown_s=3.0, tag="depart", offset_m=round(off, 2),
                    )
                    crit_t = 0.0
            elif aoff > warn:
                crit_t = 0.0
                warn_t += f["dt"]
                if warn_t >= 1.0:
                    side = "right" if off > 0 else "left"
                    rec.emit(
                        f["t"], "lane_keeping", "minor",
                        f"Drifting {aoff:.2f}m {side} in lane",
                        "Keep your vehicle centered in the lane.",
                        cooldown_s=3.0, tag="drift", offset_m=round(off, 2),
                    )
                    warn_t = 0.0
            else:
                warn_t = crit_t = 0.0
        return "evaluated", "Using lane_offset_m / lane_width_m."

    # Fallback heuristic: straight-line lateral drift & high lateral slip.
    anchor: Optional[Tuple[float, float, float, float]] = None  # (x, z, nfx, nfz)
    straight_t = 0.0
    max_drift = 0.0
    drift_warn_t = 0.0
    for f in frames:
        spd = f["speed_ms"]
        if spd < 5.0 or abs(f["yaw_rate"]) > 0.09:
            anchor = None
            straight_t = 0.0
            max_drift = 0.0
            drift_warn_t = 0.0
            continue
        hdg = math.radians(f["heading_deg"])
        nfx, nfz = math.sin(hdg), math.cos(hdg)
        px, _, pz = f["pos"]
        if anchor is None:
            anchor = (px, pz, nfx, nfz)
            straight_t = 0.0
            max_drift = 0.0
            continue
        straight_t += f["dt"]
        ax, az, afx, afz = anchor
        # Cross-track offset perpendicular to anchor direction.
        ct = (px - ax) * (-afz) + (pz - az) * afx
        max_drift = max(max_drift, abs(ct))
        if straight_t >= 1.2 and abs(ct) > 1.6:
            drift_warn_t += f["dt"]
            if drift_warn_t >= 0.4:
                rec.emit(
                    f["t"], "lane_keeping", "minor",
                    f"Straight-line lateral drift {ct:+.2f}m (no lane map)",
                    "Hold a steady line on straight stretches.",
                    cooldown_s=4.0, tag="heuristic_drift", drift_m=round(ct, 2),
                )
                anchor = (px, pz, nfx, nfz)
                straight_t = 0.0
                drift_warn_t = 0.0
        if abs(f["lateral_speed"]) > 2.2 and spd > 10.0:
            rec.emit(
                f["t"], "lane_keeping", "minor",
                f"Excess lateral slip {abs(f['lateral_speed']):.1f} m/s",
                "Ease steering to keep tires tracking cleanly.",
                cooldown_s=3.0, tag="lat_slip", lat_ms=round(f["lateral_speed"], 2),
            )
    return "evaluated", "Heuristic fallback (add lane_offset_m to pad[] for exact lane lines)."


def _check_indicators(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    if not any(f["has_turn_signal"] for f in frames):
        return "unavailable", "No turn_signal / sig_bits present in telemetry log."

    # Helper: check whether expected signal was on before t_turn in [t_turn - lead, t_turn].
    def signal_lead_status(idx: int, want: str) -> Tuple[bool, bool]:
        t_turn = frames[idx]["t"]
        t_need_start = t_turn - cur.min_indicator_lead_s
        wrong = False
        active_start: Optional[float] = None
        j = idx
        while j >= 0 and frames[j]["t"] >= t_turn - 6.0:
            sig = frames[j]["turn_signal"]
            if sig == want:
                active_start = frames[j]["t"]
            elif sig in ("left", "right") and sig != want:
                wrong = True
                break
            elif sig == "off" and active_start is not None:
                break
            j -= 1
        if active_start is not None and active_start <= t_need_start + 0.15:
            return True, wrong
        return False, wrong

    # 1. Detect turns via accumulated heading change >= 30 deg.
    turn_accum = 0.0
    turn_start_idx: Optional[int] = None
    in_turn_dir = 0
    for i in range(1, len(frames)):
        f = frames[i]
        dt = f["dt"]
        if f["speed_ms"] < 1.5 or dt <= 0.0:
            turn_accum = 0.0
            turn_start_idx = None
            in_turn_dir = 0
            continue
        dyaw = f["yaw_rate"] * dt
        if abs(f["yaw_rate"]) >= 0.10:
            d = 1 if f["yaw_rate"] > 0 else -1
            if in_turn_dir == 0 or in_turn_dir == d:
                if turn_start_idx is None:
                    turn_start_idx = i
                in_turn_dir = d
                turn_accum += dyaw
            else:
                turn_accum = dyaw
                in_turn_dir = d
                turn_start_idx = i
            if abs(math.degrees(turn_accum)) >= 30.0 and turn_start_idx is not None:
                # Live Open1560 sign: yaw_rate > 0 is LEFT (CCW from +Y).
                want = "left" if in_turn_dir > 0 else "right"
                ok, wrong = signal_lead_status(turn_start_idx, want)
                if wrong:
                    rec.emit(
                        frames[turn_start_idx]["t"], "indicator_usage", "major",
                        f"Wrong indicator before {want} turn",
                        f"Signal {want.upper()} before turning {want}.",
                        cooldown_s=3.0, tag="wrong_turn_sig",
                    )
                elif not ok:
                    rec.emit(
                        frames[turn_start_idx]["t"], "indicator_usage", "major",
                        f"Missing/late {want} indicator before turn",
                        f"Signal {want.upper()} 1.5s before turning.",
                        cooldown_s=3.0, tag="miss_turn_sig",
                    )
                # Consume this turn until straight again.
                turn_accum = 0.0
                turn_start_idx = None
                in_turn_dir = 0
        else:
            turn_accum *= 0.85
            if abs(math.degrees(turn_accum)) < 5.0:
                turn_accum = 0.0
                turn_start_idx = None
                in_turn_dir = 0

    # 2. Detect lane changes when lane_offset_m is present (shift >= 1.8m).
    if any(f["lane_offset_m"] is not None for f in frames):
        base_off: Optional[float] = None
        lc_start = 0
        for i, f in enumerate(frames):
            off = f["lane_offset_m"]
            if off is None or f["speed_kmh"] < 20.0:
                base_off = None
                continue
            if base_off is None:
                base_off = off
                lc_start = i
                continue
            delta = off - base_off
            if abs(delta) >= 1.8:
                want = "right" if delta > 0 else "left"
                ok, wrong = signal_lead_status(lc_start, want)
                if wrong or not ok:
                    rec.emit(
                        f["t"], "indicator_usage", "major",
                        f"{'Wrong' if wrong else 'Missing'} signal on {want} lane change",
                        f"Indicate {want.upper()} before changing lanes.",
                        cooldown_s=3.0, tag="miss_lc_sig",
                    )
                base_off = off
                lc_start = i

    # 3. Left indicator on straight too long (forgot to cancel).
    on_straight_t = 0.0
    for f in frames:
        sig = f["turn_signal"]
        if sig in ("left", "right") and f["speed_kmh"] > 15.0 and abs(f["yaw_rate"]) < 0.08:
            on_straight_t += f["dt"]
            if on_straight_t >= 12.0:
                rec.emit(
                    f["t"], "indicator_usage", "minor",
                    f"Indicator ({sig}) left on {on_straight_t:.0f}s on straight",
                    "Cancel your turn signal after the maneuver.",
                    cooldown_s=10.0, tag="left_on",
                )
                on_straight_t = 0.0
        else:
            on_straight_t = 0.0

    # 4. Pulling over / stopping without signal (when not flagged as intersection).
    for i in range(1, len(frames)):
        prev, cur_f = frames[i - 1], frames[i]
        if prev["speed_kmh"] >= 15.0 and cur_f["speed_kmh"] < 2.0 and cur_f["stop_reason"] == "pull_over":
            if cur_f["turn_signal"] not in ("left", "right", "hazard"):
                rec.emit(
                    cur_f["t"], "indicator_usage", "minor",
                    "Pulled over without signaling",
                    "Signal before pulling over to stop.",
                    cooldown_s=4.0, tag="pullover_sig",
                )

    return "evaluated", "Checked turn lead time, lane changes, and cancel discipline."


def _check_stop_signs(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    has_zones = any(f["stop_sign_dist_m"] is not None for f in frames)
    if has_zones:
        active_id: Any = None
        min_spd = 999.0
        stop_hold = 0.0
        last_dist: Optional[float] = None
        for f in frames:
            d = f["stop_sign_dist_m"]
            sid = f["stop_sign_id"] if f["stop_sign_id"] is not None else "zone"
            if d is None or d > 25.0:
                if active_id is not None and last_dist is not None and last_dist <= 3.0:
                    # Exited zone; evaluate.
                    if min_spd > 10.0:
                        rec.emit(f["t"], "stop_sign_compliance", "critical",
                                 f"Ran stop sign (min {min_spd:.1f} km/h)",
                                 "Come to a complete stop at stop signs.", tag="blown_stop")
                    elif stop_hold < 1.0:
                        rec.emit(f["t"], "stop_sign_compliance", "major",
                                 f"Rolling stop (held {stop_hold:.2f}s, min {min_spd:.1f} km/h)",
                                 "Hold full stop for at least 1 second.", tag="rolling_stop")
                active_id = None
                min_spd = 999.0
                stop_hold = 0.0
                last_dist = None
                continue
            if active_id != sid:
                active_id = sid
                min_spd = 999.0
                stop_hold = 0.0
            min_spd = min(min_spd, f["speed_kmh"])
            if f["speed_kmh"] <= 1.0:
                stop_hold += f["dt"]
            # Crossing past stop line (d <= 0)
            if last_dist is not None and last_dist > 0.0 and d <= 0.0:
                if min_spd > 10.0:
                    rec.emit(f["t"], "stop_sign_compliance", "critical",
                             f"Ran stop sign (min {min_spd:.1f} km/h)",
                             "Come to a complete stop at stop signs.", tag=f"blown_{sid}")
                elif stop_hold < 1.0:
                    rec.emit(f["t"], "stop_sign_compliance", "major",
                             f"Rolling stop (held {stop_hold:.2f}s, min {min_spd:.1f} km/h)",
                             "Hold full stop for at least 1 second.", tag=f"roll_{sid}")
                active_id = None
            last_dist = d
        return "evaluated", "Evaluated stop_sign_dist_m zones (<=1 km/h for >=1.0s)."

    # Fallback: detect stop attempts (dropped from >=15 km/h to <12 km/h then sped up).
    in_attempt = False
    was_fast = False
    min_spd = 999.0
    hold_s = 0.0
    attempt_t = 0.0
    for f in frames:
        spd = f["speed_kmh"]
        if spd >= 15.0:
            if in_attempt:
                if min_spd <= 1.0 and hold_s < 1.0:
                    sev = "minor" if cur.strict_stops else "info"
                    rec.emit(attempt_t, "stop_sign_compliance", sev,
                             f"Brief stop ({hold_s:.2f}s < 1.0s; no map stop data)",
                             "Pause a full second at every stop.",
                             cooldown_s=3.0, tag="short_stop")
                elif 1.0 < min_spd < 8.0:
                    sev = "minor" if cur.strict_stops else "info"
                    rec.emit(attempt_t, "stop_sign_compliance", sev,
                             f"Rolling hesitation ({min_spd:.1f} km/h; no map stop data)",
                             "Come to a full zero-speed stop.",
                             cooldown_s=3.0, tag="roll_hesit")
                in_attempt = False
            was_fast = True
        elif was_fast and spd < 12.0:
            if not in_attempt:
                in_attempt = True
                min_spd = spd
                hold_s = 0.0
                attempt_t = f["t"]
            else:
                min_spd = min(min_spd, spd)
            if spd <= 1.0:
                hold_s += f["dt"]
    return "evaluated", "Heuristic fallback (add stop_sign_dist_m to pad[] for exact signs)."


def _check_speed_limit(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    over_t = 0.0
    has_map_limit = any(f["speed_limit_kmh"] is not None for f in frames)
    for f in frames:
        lim = f["speed_limit_kmh"] if f["speed_limit_kmh"] is not None else cur.speed_limit_kmh
        excess = f["speed_kmh"] - lim
        if excess > cur.speed_tolerance_kmh:
            over_t += f["dt"]
            if excess > 25.0 and over_t >= 1.0:
                rec.emit(f["t"], "speed_limit", "critical",
                         f"Severe speeding: {f['speed_kmh']:.0f}/{lim:.0f} km/h (+{excess:.0f})",
                         f"Slow down! Limit is {lim:.0f} km/h.",
                         cooldown_s=5.0, tag="speed_crit", excess=round(excess, 1))
                over_t = 0.0
            elif excess > 12.0 and over_t >= 1.5:
                rec.emit(f["t"], "speed_limit", "major",
                         f"Speeding: {f['speed_kmh']:.0f}/{lim:.0f} km/h (+{excess:.0f})",
                         f"Ease off gas. Limit is {lim:.0f} km/h.",
                         cooldown_s=5.0, tag="speed_maj", excess=round(excess, 1))
                over_t = 0.0
            elif over_t >= 2.0:
                rec.emit(f["t"], "speed_limit", "minor",
                         f"Over limit: {f['speed_kmh']:.0f}/{lim:.0f} km/h (+{excess:.0f})",
                         f"Watch speed. Limit is {lim:.0f} km/h.",
                         cooldown_s=5.0, tag="speed_min", excess=round(excess, 1))
                over_t = 0.0
        else:
            over_t = max(0.0, over_t - f["dt"])
    note = "Using per-frame speed_limit_kmh." if has_map_limit else f"Using fixed {cur.speed_limit_kmh:.0f} km/h limit."
    return "evaluated", note


def _check_headway(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    valid = [f for f in frames if f["lead_dist_m"] is not None and f["lead_dist_m"] >= 0.0]
    if not valid:
        return "unavailable", "No lead_dist_m traffic distance present in telemetry log."
    close_t = 0.0
    for f in frames:
        d = f["lead_dist_m"]
        if d is None or d < 0.0 or f["speed_kmh"] < 20.0:
            close_t = 0.0
            continue
        thw = d / max(f["speed_ms"], 0.1)
        safe = cur.wet_headway_warn_s if f["wet"] else cur.dry_headway_warn_s
        if thw < 0.7:
            rec.emit(f["t"], "following_headway", "critical",
                     f"Dangerous tailgating: {thw:.2f}s ({d:.1f}m)",
                     "Drop back! Keep at least 2 seconds gap.",
                     cooldown_s=3.0, tag="thw_crit", thw_s=round(thw, 2))
            close_t = 0.0
        elif thw < 1.2:
            close_t += f["dt"]
            if close_t >= 0.8:
                rec.emit(f["t"], "following_headway", "major",
                         f"Too close: {thw:.2f}s headway ({d:.1f}m)",
                         "Increase following gap to 2+ seconds.",
                         cooldown_s=4.0, tag="thw_maj", thw_s=round(thw, 2))
                close_t = 0.0
        elif thw < safe:
            close_t += f["dt"]
            if close_t >= 1.5:
                rec.emit(f["t"], "following_headway", "minor",
                         f"Short headway: {thw:.2f}s (target >= {safe:.1f}s)",
                         "Leave 3s gap in wet weather, 2s dry." if f["wet"] else "Leave a 2-second gap ahead.",
                         cooldown_s=5.0, tag="thw_min", thw_s=round(thw, 2))
                close_t = 0.0
        else:
            close_t = 0.0
    return "evaluated", "Checked time headway against 2s dry / 3s wet rule."


def _check_cornering(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> str:
    minor_t = 0.0
    major_t = 0.0
    for f in frames:
        spd = abs(f["forward_speed"])
        a_lat_g = abs(spd * f["yaw_rate"]) / G_MS2
        slip_deg = math.degrees(math.atan2(abs(f["lateral_speed"]), max(spd, 2.0)))
        if f["speed_kmh"] > 30.0 and (a_lat_g > cur.lat_g_critical or slip_deg > 18.0):
            rec.emit(f["t"], "safe_cornering", "critical",
                     f"Unsafe cornering: {a_lat_g:.2f}g, slip {slip_deg:.0f} deg",
                     "Too fast in turn! Brake before corners.",
                     cooldown_s=3.0, tag="corn_crit", lat_g=round(a_lat_g, 2), slip_deg=round(slip_deg, 1))
            minor_t = major_t = 0.0
        elif f["speed_kmh"] > 20.0 and (a_lat_g > cur.lat_g_major or slip_deg > 10.0):
            major_t += f["dt"]
            if major_t >= 0.25:
                rec.emit(f["t"], "safe_cornering", "major",
                         f"Aggressive turn: {a_lat_g:.2f}g, slip {slip_deg:.0f} deg",
                         "Slow earlier before turning into corners.",
                         cooldown_s=3.0, tag="corn_maj", lat_g=round(a_lat_g, 2))
                major_t = 0.0
        elif f["speed_kmh"] > 15.0 and a_lat_g > cur.lat_g_minor:
            minor_t += f["dt"]
            if minor_t >= 0.35:
                rec.emit(f["t"], "safe_cornering", "minor",
                         f"Brisk cornering: {a_lat_g:.2f}g",
                         "Take turns smoother and at lower speed.",
                         cooldown_s=3.5, tag="corn_min", lat_g=round(a_lat_g, 2))
                minor_t = 0.0
        else:
            minor_t = major_t = 0.0

        # Hard braking mid-corner.
        if f["brakes"] > 0.55 and a_lat_g > 0.35 and f["speed_kmh"] > 25.0:
            rec.emit(f["t"], "safe_cornering", "minor",
                     f"Heavy braking mid-corner ({a_lat_g:.2f}g)",
                     "Brake in a straight line before turning.",
                     cooldown_s=3.5, tag="corn_brake")
    return "evaluated"


def _check_smoothness(frames: List[Dict[str, Any]], rec: _Recorder) -> str:
    prev_a: Optional[float] = None
    for i in range(1, len(frames)):
        p, f = frames[i - 1], frames[i]
        dt = f["dt"]
        if dt < 0.01 or dt > 0.5 or (f["damage_pct"] - p["damage_pct"]) > 0.05:
            prev_a = None
            continue
        a_lon = (f["forward_speed"] - p["forward_speed"]) / dt
        d_brk = (f["brakes"] - p["brakes"]) / dt
        d_thr = (f["throttle"] - p["throttle"]) / dt
        emerg_ok = f["lead_dist_m"] is not None and 0.0 <= f["lead_dist_m"] < 10.0

        if not emerg_ok and d_brk > 2.8 and f["brakes"] > 0.55 and f["speed_kmh"] > 10.0:
            rec.emit(f["t"], "smoothness", "minor",
                     f"Brake stab ({d_brk:.1f}/s)",
                     "Squeeze the brake pedal progressively.",
                     cooldown_s=3.0, tag="brk_stab")
        if d_thr > 3.5 and f["throttle"] > 0.65 and f["speed_kmh"] < 55.0:
            rec.emit(f["t"], "smoothness", "minor",
                     f"Throttle stab ({d_thr:.1f}/s)",
                     "Feed throttle smoothly from stops/turns.",
                     cooldown_s=3.0, tag="thr_stab")
        if not emerg_ok and a_lon < -8.0 and f["speed_kmh"] > 10.0:
            rec.emit(f["t"], "smoothness", "major",
                     f"Harsh braking ({a_lon:.1f} m/s^2)",
                     "Brake earlier to avoid slamming brakes.",
                     cooldown_s=3.0, tag="hard_brk")
        elif not emerg_ok and a_lon < -5.5 and f["speed_kmh"] > 10.0:
            rec.emit(f["t"], "smoothness", "minor",
                     f"Firm braking ({a_lon:.1f} m/s^2)",
                     "Start braking gently further ahead.",
                     cooldown_s=3.5, tag="firm_brk")

        if prev_a is not None:
            jerk = (a_lon - prev_a) / dt
            if not emerg_ok and abs(jerk) > 8.5 and f["speed_kmh"] > 8.0:
                rec.emit(f["t"], "smoothness", "major",
                         f"Harsh longitudinal jerk ({jerk:+.1f} m/s^3)",
                         "Blend gas and brake gently for comfort.",
                         cooldown_s=3.0, tag="jerk_maj")
            elif not emerg_ok and abs(jerk) > 4.8 and f["speed_kmh"] > 8.0:
                rec.emit(f["t"], "smoothness", "minor",
                         f"Jerky speed change ({jerk:+.1f} m/s^3)",
                         "Ease pedals smoothly; avoid abrupt inputs.",
                         cooldown_s=3.5, tag="jerk_min")
        prev_a = a_lon
    return "evaluated"


def _check_steering(frames: List[Dict[str, Any]], rec: _Recorder) -> str:
    reversals: List[float] = []
    last_dir = 0
    for i in range(1, len(frames)):
        p, f = frames[i - 1], frames[i]
        dt = f["dt"]
        if dt < 0.01 or dt > 0.5:
            continue
        ds = (f["steering"] - p["steering"]) / dt
        if f["speed_kmh"] > 40.0 and abs(ds) > 2.5:
            rec.emit(f["t"], "smooth_steering", "minor",
                     f"Abrupt steering input ({abs(ds):.1f}/s)",
                     "Turn the wheel smoothly at road speed.",
                     cooldown_s=3.0, tag="steer_rate")
        if abs(f["steering"]) > 0.08 and f["speed_kmh"] > 20.0:
            cur_dir = 1 if f["steering"] > 0 else -1
            if last_dir != 0 and cur_dir != last_dir:
                reversals.append(f["t"])
            last_dir = cur_dir
        reversals = [rt for rt in reversals if f["t"] - rt <= 2.0]
        if len(reversals) >= 4:
            rec.emit(f["t"], "smooth_steering", "minor",
                     "Steering oscillation / sawing detected",
                     "Look ahead and make small steady inputs.",
                     cooldown_s=4.0, tag="steer_osc")
            reversals.clear()
    return "evaluated"


def _check_reverse_parking(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    saw_reverse = False
    for i, f in enumerate(frames):
        if i > 0:
            prev = frames[i - 1]
            # Shifting into/out of reverse while moving.
            if (prev["gear"] == 0) != (f["gear"] == 0) and abs(prev["forward_speed"]) > 0.85:
                rec.emit(f["t"], "reverse_parking", "major",
                         f"Shifted R<->D while moving ({prev['speed_kmh']:.1f} km/h)",
                         "Stop fully before shifting to/from Reverse.",
                         cooldown_s=2.0, tag="rev_shift")
        if f["gear"] == 0:
            saw_reverse = True
            if f["speed_kmh"] > 25.0:
                rec.emit(f["t"], "reverse_parking", "major",
                         f"Too fast in reverse ({f['speed_kmh']:.1f} km/h)",
                         f"Keep reverse speed under {cur.max_reverse_kmh:.0f} km/h.",
                         cooldown_s=3.0, tag="rev_fast_maj")
            elif f["speed_kmh"] > cur.max_reverse_kmh:
                rec.emit(f["t"], "reverse_parking", "minor",
                         f"Reverse brisk ({f['speed_kmh']:.1f} km/h)",
                         f"Creep slowly in reverse (<{cur.max_reverse_kmh:.0f} km/h).",
                         cooldown_s=3.0, tag="rev_fast_min")
        # Parking finish check when in park gear.
        if f["park_gear"] and f["speed_kmh"] < 0.5 and f["handbrake"] < 0.2 and not f["handbrake_latched"]:
            if i == len(frames) - 1 or not frames[i + 1]["park_gear"]:
                rec.emit(f["t"], "reverse_parking", "minor",
                         "Parked without setting handbrake",
                         "Set the parking brake after parking.",
                         cooldown_s=5.0, tag="park_no_hb")
        if f["park_gear"] and f["target_heading_deg"] is not None and f["speed_kmh"] < 0.5:
            err = abs(_wrap_deg(f["heading_deg"] - f["target_heading_deg"]))
            if err > 15.0:
                rec.emit(f["t"], "reverse_parking", "minor",
                         f"Parking alignment off by {err:.0f} deg",
                         "Straighten the car parallel to the bay.",
                         cooldown_s=10.0, tag="park_align")
    if not saw_reverse and not any(f["park_gear"] for f in frames):
        return "n/a", "No reverse or park maneuver performed in this session."
    return "evaluated", "Checked reverse speed, stop-before-shift, and parking brake."


def _check_hill_start(frames: List[Dict[str, Any]], rec: _Recorder) -> Tuple[str, str]:
    saw_hill = False
    in_hill = False
    used_hb = False
    rollback_m = 0.0
    hill_start_t = 0.0
    for f in frames:
        grade = f["grade_pct"]
        if grade is None:
            continue
        on_slope = grade >= 5.0
        hb_on = f["handbrake"] > 0.3 or f["handbrake_latched"]
        if on_slope and f["speed_kmh"] < 1.5 and f["gear"] >= 2:
            if not in_hill:
                in_hill = True
                saw_hill = True
                used_hb = hb_on
                rollback_m = 0.0
                hill_start_t = f["t"]
            else:
                if hb_on:
                    used_hb = True
        elif in_hill:
            if hb_on:
                used_hb = True
            if f["forward_speed"] < -0.15:
                rollback_m += abs(f["forward_speed"]) * f["dt"]
            if f["forward_speed"] > 1.8:
                # Completed hill launch.
                if rollback_m > 1.0:
                    rec.emit(hill_start_t, "hill_start", "critical",
                             f"Hill-start rollback {rollback_m:.2f}m",
                             "Use handbrake to hold until bite point.",
                             tag="hill_crit", rollback_m=round(rollback_m, 2))
                elif rollback_m > 0.30:
                    rec.emit(hill_start_t, "hill_start", "major",
                             f"Hill-start rollback {rollback_m:.2f}m",
                             "Release handbrake only as car pulls forward.",
                             tag="hill_maj", rollback_m=round(rollback_m, 2))
                elif not used_hb and rollback_m > 0.10:
                    rec.emit(hill_start_t, "hill_start", "minor",
                             f"Hill start without handbrake ({rollback_m:.2f}m slip)",
                             "Hold handbrake on steep uphill starts.",
                             tag="hill_no_hb")
                elif used_hb:
                    rec.emit(hill_start_t, "hill_start", "info",
                             f"Clean hill start with handbrake ({rollback_m:.2f}m)",
                             "Nice controlled hill start.",
                             tag="hill_ok")
                in_hill = False
            elif f["t"] - hill_start_t > 12.0:
                in_hill = False
    if not saw_hill:
        return "n/a", "No uphill start (>=5% grade) encountered."
    return "evaluated", "Checked handbrake usage and rollback on >=5% uphill starts."


def _check_mirror_checks(frames: List[Dict[str, Any]], rec: _Recorder) -> Tuple[str, str]:
    if not any(f["mirror_present"] for f in frames):
        return "unavailable", "No mirror_check / check_left|right|rear button events present."
    last_check = {"left": -999.0, "right": -999.0, "rear": -999.0}
    last_any_rear = frames[0]["t"] if frames else 0.0
    prev_gear = frames[0]["gear"] if frames else 1
    prev_spd = frames[0]["speed_kmh"] if frames else 0.0
    turn_accum = 0.0

    for f in frames:
        t = f["t"]
        for side in f["mirror_hits"]:
            last_check[side] = t
            if side == "rear":
                last_any_rear = t
        # Check before reversing
        if prev_gear != 0 and f["gear"] == 0:
            if (t - last_check["rear"]) > 3.0:
                rec.emit(t, "mirror_checks", "major",
                         "No rear mirror check before reversing",
                         "Check rear view before shifting to Reverse.",
                         cooldown_s=3.0, tag="mc_rev")
        # Check before pulling away from stop
        if prev_spd < 1.0 and f["speed_kmh"] >= 5.0:
            if (t - max(last_check["left"], last_check["right"], last_check["rear"])) > 4.0:
                rec.emit(t, "mirror_checks", "minor",
                         "No mirror/shoulder check pulling away",
                         "Check mirrors & blind spot before moving off.",
                         cooldown_s=4.0, tag="mc_pulloff")
        # Check before turns (>=30 deg)
        if f["speed_ms"] >= 1.5 and abs(f["yaw_rate"]) >= 0.12:
            turn_accum += f["yaw_rate"] * f["dt"]
            if abs(math.degrees(turn_accum)) >= 30.0:
                side = "left" if turn_accum > 0 else "right"
                if (t - last_check[side]) > 3.5:
                    rec.emit(t, "mirror_checks", "minor",
                             f"No {side} shoulder check before turn",
                             f"Check {side} mirror/blind spot before turning.",
                             cooldown_s=3.5, tag=f"mc_turn_{side}")
                turn_accum = 0.0
        else:
            turn_accum *= 0.8
        # Periodic rear mirror scan while driving
        if f["speed_kmh"] > 25.0 and (t - last_any_rear) > 12.0:
            rec.emit(t, "mirror_checks", "minor",
                     "Overdue rear-view mirror scan (>12s)",
                     "Scan your rear-view mirror every 8-12s.",
                     cooldown_s=12.0, tag="mc_scan")
            last_any_rear = t
        prev_gear = f["gear"]
        prev_spd = f["speed_kmh"]
    return "evaluated", "Checked L/R/Rear mirror & shoulder checks via button events."


def _check_gear_discipline(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[str, str]:
    manual_frames = [f for f in frames if f["auto_gear"] is False]
    if any(f["auto_gear"] is True for f in frames) and not manual_frames:
        return "n/a", "Automatic transmission active; manual shift checks skipped."

    lug_t = 0.0
    overrev_t = 0.0
    coast_t = 0.0
    high_rpm_eco_t = 0.0
    prev_gear = frames[0]["gear"] if frames else 2

    for f in frames:
        if f["auto_gear"] is True:
            prev_gear = f["gear"]
            continue
        ratio = f["rpm"] / max(f["redline"], 1.0)
        a_lat_g = abs(f["forward_speed"] * f["yaw_rate"]) / G_MS2

        # Lugging in high gear
        if f["gear"] >= 3 and f["throttle"] > 0.6 and ratio < 0.28 and f["speed_kmh"] > 12.0:
            lug_t += f["dt"]
            if lug_t >= 1.5:
                rec.emit(f["t"], "gear_discipline", "minor",
                         f"Engine lugging in gear {f['gear'] - 1} ({f['rpm']:.0f} RPM)",
                         "Downshift for smoother power under load.",
                         cooldown_s=4.0, tag="lug")
                lug_t = 0.0
        else:
            lug_t = 0.0

        # Over-revving
        if ratio > 0.92 and f["gear"] >= 2:
            overrev_t += f["dt"]
            if ratio > 0.98 or overrev_t >= 0.8:
                rec.emit(f["t"], "gear_discipline", "minor" if cur.profile != "eco" else "major",
                         f"Over-revving near redline ({f['rpm']:.0f}/{f['redline']:.0f} RPM)",
                         "Shift up before reaching the redline.",
                         cooldown_s=3.5, tag="overrev")
                overrev_t = 0.0
        else:
            overrev_t = 0.0

        # Coasting in Neutral
        if f["gear"] == 1 and f["speed_kmh"] > 15.0:
            coast_t += f["dt"]
            if coast_t >= 1.5:
                rec.emit(f["t"], "gear_discipline", "major",
                         f"Coasting in neutral at {f['speed_kmh']:.0f} km/h",
                         "Keep the car in gear while moving.",
                         cooldown_s=4.0, tag="neutral_coast")
                coast_t = 0.0
        else:
            coast_t = 0.0

        # Shifting while turning hard
        if f["gear"] != prev_gear and f["gear"] >= 2 and prev_gear >= 2 and a_lat_g > 0.45:
            rec.emit(f["t"], "gear_discipline", "minor",
                     f"Shifted mid-corner ({a_lat_g:.2f}g)",
                     "Finish shifting before turning into corners.",
                     cooldown_s=3.0, tag="corner_shift")

        # Late upshift for eco profile
        if (cur.profile == "eco" and f["gear"] >= 2 and f["gear"] < f["num_gears"]
                and ratio > cur.eco_upshift_rpm_ratio and f["throttle"] < 0.65):
            high_rpm_eco_t += f["dt"]
            if high_rpm_eco_t >= 2.0:
                rec.emit(f["t"], "gear_discipline", "minor",
                         f"Late upshift in eco mode ({ratio * 100:.0f}% redline)",
                         "Shift up earlier to save fuel.",
                         cooldown_s=5.0, tag="eco_late_shift")
                high_rpm_eco_t = 0.0
        else:
            high_rpm_eco_t = 0.0

        prev_gear = f["gear"]
    note = "Evaluated manual gearbox discipline." if manual_frames else "auto_gear missing; evaluated as manual."
    return "evaluated", note


def _score_eco_sport(frames: List[Dict[str, Any]], cur: Curriculum, rec: _Recorder) -> Tuple[int, int]:
    total_dt = sum(f["dt"] for f in frames) or 1.0
    rpm_weighted = 0.0
    idle_s = 0.0
    hard_accel_n = 0
    hard_brk_n = 0
    skid_s = 0.0
    smooth_thr_pen = 0.0
    smooth_str_pen = 0.0
    corner_brake_n = 0

    for i, f in enumerate(frames):
        dt = f["dt"]
        rpm_weighted += (f["rpm"] / max(f["redline"], 1.0)) * dt
        if f["speed_kmh"] < 1.0 and f["rpm"] > 200.0:
            idle_s += dt
        if i > 0 and 0.01 <= dt <= 0.5:
            p = frames[i - 1]
            a_lon = (f["forward_speed"] - p["forward_speed"]) / dt
            if a_lon > 3.2:
                hard_accel_n += 1
            if a_lon < -5.5:
                hard_brk_n += 1
            d_thr = abs(f["throttle"] - p["throttle"]) / dt
            d_str = abs(f["steering"] - p["steering"]) / dt
            if d_thr > 3.0:
                smooth_thr_pen += dt
            if d_str > 2.2 and f["speed_kmh"] > 30.0:
                smooth_str_pen += dt
        spd = abs(f["forward_speed"])
        a_lat_g = abs(spd * f["yaw_rate"]) / G_MS2
        slip_deg = math.degrees(math.atan2(abs(f["lateral_speed"]), max(spd, 2.0)))
        if slip_deg > 10.0 and f["speed_kmh"] > 20.0:
            skid_s += dt
        if f["brakes"] > 0.55 and a_lat_g > 0.45 and f["speed_kmh"] > 25.0:
            corner_brake_n += 1

    avg_rpm = rpm_weighted / total_dt
    # Eco score: rewards low RPM, gentle acceleration, minimal waste braking & idle.
    eco = 100.0
    eco -= max(0.0, avg_rpm - 0.38) * 90.0
    eco -= min(30.0, hard_accel_n * 1.2)
    eco -= min(25.0, hard_brk_n * 2.0)
    eco -= max(0.0, idle_s - 10.0) * 0.8
    eco -= min(15.0, smooth_thr_pen * 6.0)
    eco_score = int(round(_clamp(eco, 0.0, 100.0)))

    # Sport control score: rewards balanced grip, smooth inputs, no panic braking/skid.
    sport = 100.0
    sport -= min(40.0, skid_s * 12.0)
    sport -= min(25.0, corner_brake_n * 3.0)
    sport -= min(20.0, smooth_str_pen * 10.0)
    sport -= min(15.0, smooth_thr_pen * 5.0)
    sport_score = int(round(_clamp(sport, 0.0, 100.0)))

    if cur.profile == "eco" and eco_score < 70:
        rec.emit(frames[-1]["t"], "eco_sport", "minor",
                 f"Eco score low ({eco_score}/100, avg RPM {avg_rpm * 100:.0f}%)",
                 "Upshift earlier and coast down to stops.",
                 penalty=4, tag="eco_low")
    elif cur.profile == "sport" and sport_score < 70:
        rec.emit(frames[-1]["t"], "eco_sport", "minor",
                 f"Sport control score low ({sport_score}/100)",
                 "Be smoother on steering, brakes, and slip.",
                 penalty=4, tag="sport_low")
    return eco_score, sport_score


def evaluate_session(
    raw_samples: Sequence[Dict[str, Any]],
    curriculum: str | Curriculum = "idp_city",
    speed_limit_kmh: Optional[float] = None,
    strict_stops: Optional[bool] = None,
) -> ExamResult:
    """Evaluate a sequence of mcb.py telemetry dicts against an exam curriculum."""
    cur = CURRICULA[curriculum] if isinstance(curriculum, str) else curriculum
    if speed_limit_kmh is not None or strict_stops is not None:
        cur = Curriculum(**{
            **asdict(cur),
            "speed_limit_kmh": cur.speed_limit_kmh if speed_limit_kmh is None else float(speed_limit_kmh),
            "strict_stops": cur.strict_stops if strict_stops is None else bool(strict_stops),
        })

    frames = _normalize_samples(raw_samples)
    if not frames:
        empty_rules = {
            r: RuleReport(r, "unavailable", None, 0, 0, "No active driving samples.",
                          list(RULE_INPUT_SPEC[r]["recommended_pad"]))
            for r in RULE_INPUT_SPEC
        }
        return ExamResult(
            curriculum=cur.name, title=cur.title, profile=cur.profile,
            duration_s=0.0, samples=0, passed=False, score=0, penalty_points=0,
            counts={"info": 0, "minor": 0, "major": 0, "critical": 0},
            eco_score=0, sport_score=0, fail_reasons=["No active driving telemetry"],
            coach_hints=["Enter a drive session to start grading."],
            rules=empty_rules, events=[],
        )

    rec = _Recorder()
    statuses: Dict[str, Tuple[str, str]] = {}
    statuses["collision"] = (_check_collisions(frames, rec), "Monitored damage_pct jumps.")
    statuses["lane_keeping"] = _check_lane_keeping(frames, rec)
    statuses["indicator_usage"] = _check_indicators(frames, cur, rec)
    statuses["stop_sign_compliance"] = _check_stop_signs(frames, cur, rec)
    statuses["speed_limit"] = _check_speed_limit(frames, cur, rec)
    statuses["following_headway"] = _check_headway(frames, cur, rec)
    statuses["safe_cornering"] = (_check_cornering(frames, cur, rec), "Rigid-body lateral g and slip angle.")
    statuses["smoothness"] = (_check_smoothness(frames, rec), "Longitudinal acceleration, jerk, pedal rates.")
    statuses["smooth_steering"] = (_check_steering(frames, rec), "Steering rate and oscillation reversals.")
    statuses["reverse_parking"] = _check_reverse_parking(frames, cur, rec)
    statuses["hill_start"] = _check_hill_start(frames, rec)
    statuses["mirror_checks"] = _check_mirror_checks(frames, rec)
    statuses["gear_discipline"] = _check_gear_discipline(frames, cur, rec)
    eco_score, sport_score = _score_eco_sport(frames, cur, rec)
    statuses["eco_sport"] = (
        "evaluated",
        f"Eco={eco_score}/100, Sport={sport_score}/100 (profile={cur.profile}).",
    )

    events = sorted(rec.events, key=lambda e: e.t)
    counts = {"info": 0, "minor": 0, "major": 0, "critical": 0}
    by_rule: Dict[str, List[RuleEvent]] = {r: [] for r in RULE_INPUT_SPEC}
    for e in events:
        counts[e.severity] = counts.get(e.severity, 0) + 1
        by_rule.setdefault(e.rule, []).append(e)

    total_penalty = sum(e.penalty for e in events)
    score = int(round(_clamp(100 - total_penalty, 0, 100)))

    fail_reasons: List[str] = []
    if cur.fail_on_critical and counts["critical"] > 0:
        fail_reasons.append(f"{counts['critical']} critical fault(s)")
    if counts["major"] > cur.max_major:
        fail_reasons.append(f"{counts['major']} major faults (max {cur.max_major})")
    if total_penalty > cur.max_penalty:
        fail_reasons.append(f"{total_penalty} penalty pts (max {cur.max_penalty})")
    passed = len(fail_reasons) == 0

    rules: Dict[str, RuleReport] = {}
    for r, (state, note) in statuses.items():
        evs = by_rule.get(r, [])
        pen = sum(e.penalty for e in evs)
        if state in ("unavailable", "n/a"):
            rules[r] = RuleReport(r, state, None, 0, 0, note, list(RULE_INPUT_SPEC[r]["recommended_pad"]))
        else:
            r_score = int(round(_clamp(100 - pen * 4, 0, 100)))
            if any(e.severity == "critical" for e in evs) or pen >= 12:
                r_status = "fail"
            elif pen > 0:
                r_status = "warn"
            else:
                r_status = "pass"
            rules[r] = RuleReport(r, r_status, r_score, pen, len(evs), note,
                                  list(RULE_INPUT_SPEC[r]["recommended_pad"]))

    # Rank short coach hints by severity then recency, deduplicated.
    sev_rank = {"critical": 3, "major": 2, "minor": 1, "info": 0}
    seen: set[str] = set()
    coach_hints: List[str] = []
    for e in sorted(events, key=lambda x: (-sev_rank.get(x.severity, 0), -x.t)):
        if e.severity == "info" or e.hint in seen:
            continue
        seen.add(e.hint)
        coach_hints.append(e.hint)
        if len(coach_hints) >= 5:
            break
    if not coach_hints:
        coach_hints.append("Great drive! Keep scanning mirrors & smooth inputs.")

    duration = max(0.0, frames[-1]["t"] - frames[0]["t"])
    return ExamResult(
        curriculum=cur.name, title=cur.title, profile=cur.profile,
        duration_s=round(duration, 2), samples=len(frames), passed=passed,
        score=score, penalty_points=total_penalty, counts=counts,
        eco_score=eco_score, sport_score=sport_score,
        fail_reasons=fail_reasons, coach_hints=coach_hints,
        rules=rules, events=events,
    )


def live_coach_hint(raw_samples: Sequence[Dict[str, Any]],
                    curriculum: str = "idp_city",
                    window: int = 120) -> str:
    """Return one short coaching hint (<=56 chars) for the coach.h overlay."""
    tail = raw_samples[-window:] if len(raw_samples) > window else raw_samples
    res = evaluate_session(tail, curriculum=curriculum)
    return _short_hint(res.coach_hints[0] if res.coach_hints else "")


def _format_report(res: ExamResult, verbose: bool = False) -> str:
    status = "PASS" if res.passed else "FAIL"
    lines = [
        f"=== {res.title} ({res.curriculum}, profile={res.profile}) ===",
        f"Result: {status} | Score: {res.score}/100 | Penalty: {res.penalty_points} pts | "
        f"Duration: {res.duration_s:.1f}s ({res.samples} samples)",
        f"Faults: critical={res.counts['critical']} major={res.counts['major']} "
        f"minor={res.counts['minor']} info={res.counts['info']}",
        f"Style:  eco={res.eco_score}/100 | sport={res.sport_score}/100",
    ]
    if res.fail_reasons:
        lines.append("Fail reasons: " + "; ".join(res.fail_reasons))
    lines.append("\nRules:")
    for r in res.rules.values():
        sc = "--" if r.score is None else f"{r.score:3d}"
        lines.append(f"  {r.rule:22s} {r.status:11s} score={sc} pen={r.penalty:2d} ev={r.event_count:2d}  {r.note}")
    lines.append("\nTop coach hints:")
    for h in res.coach_hints:
        lines.append(f"  - {h}")
    if verbose and res.events:
        lines.append("\nEvents:")
        for e in res.events:
            lines.append(f"  [{e.t:6.2f}s] {e.severity.upper():8s} {e.rule:20s} (-{e.penalty:2d}) {e.message}")
    return "\n".join(lines)


def _cmd_evaluate(args: argparse.Namespace) -> int:
    data = json.loads(Path(args.log).read_text())
    if isinstance(data, dict) and "samples" in data:
        samples = data["samples"]
    elif isinstance(data, list):
        samples = data
    else:
        raise SystemExit("LOG must be a JSON list of telemetry dicts or {'samples': [...]}")
    res = evaluate_session(
        samples, curriculum=args.curriculum,
        speed_limit_kmh=args.speed_limit, strict_stops=args.strict,
    )
    if args.json:
        print(json.dumps(res.to_dict(), indent=2))
    else:
        print(_format_report(res, verbose=args.verbose))
    return 0 if res.passed else 1


def _cmd_live(args: argparse.Namespace) -> int:
    # Guarded read-only import of mcb.py (never writes agent.bin or asserts vpad).
    try:
        import mcb  # type: ignore
    except Exception as exc:
        print(f"error: could not import mcb.py ({exc})", file=sys.stderr)
        return 2
    bridge = mcb.Bridge(heartbeat=False)
    samples: List[Dict[str, Any]] = []
    last_tick = None
    t0 = time.monotonic()
    last_hint = ""
    try:
        print(f"school: observing live telemetry for {args.seconds:.0f}s (read-only)...")
        while (time.monotonic() - t0) < args.seconds:
            st = bridge.state()
            if not st.get("magic_ok"):
                time.sleep(0.2)
                continue
            if st.get("in_race") and st.get("tick") != last_tick:
                last_tick = st["tick"]
                st_copy = dict(st)
                st_copy["t"] = round(time.monotonic() - t0, 3)
                samples.append(st_copy)
                if len(samples) % 30 == 0:
                    hint = live_coach_hint(samples, curriculum=args.curriculum)
                    if hint != last_hint:
                        last_hint = hint
                        print(f"[{st_copy['t']:5.1f}s] coach: {hint}")
            time.sleep(1.0 / 30.0)
    except KeyboardInterrupt:
        pass
    finally:
        bridge.close()
    if args.out:
        Path(args.out).write_text(json.dumps(samples))
    res = evaluate_session(samples, curriculum=args.curriculum, speed_limit_kmh=args.speed_limit)
    print(json.dumps(res.to_dict(), indent=2) if args.json else _format_report(res, verbose=args.verbose))
    return 0 if res.passed else 1


def _cmd_curricula(_args: argparse.Namespace) -> int:
    for c in CURRICULA.values():
        print(f"{c.name:14s} profile={c.profile:8s} limit={c.speed_limit_kmh:5.0f} km/h "
              f"max_pen={c.max_penalty:2d} max_maj={c.max_major}  {c.title}")
    return 0


def _cmd_schema(_args: argparse.Namespace) -> int:
    print("Recommended agent.bin pad[0..19] extension (bytes 176..255):")
    for slot, off, typ, name, desc in RECOMMENDED_PAD_LAYOUT:
        print(f"  {slot:7s} @{off:3d} {typ:3s} {name:20s} {desc}")
    print("\nPer-rule telemetry inputs:")
    for rule, spec in RULE_INPUT_SPEC.items():
        print(f"  {rule}:")
        print(f"    available: {', '.join(spec['available'])}")
        if spec["recommended_pad"]:
            print(f"    add pad[]: {', '.join(spec['recommended_pad'])}")
        print(f"    fallback:  {spec['fallback']}")
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Midtown Madness Remix driving-test examiner")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_ev = sub.add_parser("evaluate", help="Evaluate a recorded JSON telemetry log")
    p_ev.add_argument("log", help="Path to JSON telemetry log")
    p_ev.add_argument("--curriculum", choices=sorted(CURRICULA), default="idp_city")
    p_ev.add_argument("--speed-limit", type=float, default=None)
    p_ev.add_argument("--strict", action="store_true", help="Penalize heuristic rolling stops")
    p_ev.add_argument("--json", action="store_true")
    p_ev.add_argument("--verbose", action="store_true")
    p_ev.set_defaults(func=_cmd_evaluate)

    p_lv = sub.add_parser("live", help="Observe mcb.py telemetry live (read-only)")
    p_lv.add_argument("--curriculum", choices=sorted(CURRICULA), default="idp_city")
    p_lv.add_argument("--seconds", type=float, default=60.0)
    p_lv.add_argument("--speed-limit", type=float, default=None)
    p_lv.add_argument("--out", default=None, help="Optionally save captured JSON samples")
    p_lv.add_argument("--json", action="store_true")
    p_lv.add_argument("--verbose", action="store_true")
    p_lv.set_defaults(func=_cmd_live)

    p_cu = sub.add_parser("curricula", help="List available exam curricula")
    p_cu.set_defaults(func=_cmd_curricula)

    p_sc = sub.add_parser("schema", help="Print recommended agent.bin pad[] layout")
    p_sc.set_defaults(func=_cmd_schema)

    args = ap.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":
    raise SystemExit(main())
