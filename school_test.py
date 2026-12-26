#!/usr/bin/env python3
"""Unit tests with synthetic scenarios for every rule in school.py."""

from __future__ import annotations

from contextlib import redirect_stdout
import io
import json
import math
from pathlib import Path
import tempfile
import unittest

import school


def make_frame(
    t: float,
    dt_ms: float = 100.0,
    speed_kmh: float = 40.0,
    rpm: float = 2200.0,
    redline: float = 6500.0,
    gear: int = 3,
    auto_gear: bool = False,
    num_gears: int = 5,
    throttle: float = 0.25,
    brakes: float = 0.0,
    handbrake: float = 0.0,
    steering: float = 0.0,
    yaw_rate: float = 0.0,
    heading_deg: float = 0.0,
    lateral_speed: float = 0.0,
    forward_speed: float | None = None,
    damage_pct: float = 0.0,
    pos: tuple[float, float, float] | None = None,
    forward: tuple[float, float, float] | None = None,
    **extra,
) -> dict:
    spd_ms = speed_kmh / 3.6
    d = {
        "t": round(t, 4),
        "dt_ms": dt_ms,
        "ready": True,
        "menu": False,
        "speed_ms": spd_ms,
        "speed_kmh": speed_kmh,
        "forward_speed": spd_ms if forward_speed is None else forward_speed,
        "lateral_speed": lateral_speed,
        "rpm": rpm,
        "redline": redline,
        "gear": gear,
        "auto_gear": auto_gear,
        "num_gears": num_gears,
        "throttle": throttle,
        "brakes": brakes,
        "handbrake": handbrake,
        "steering": steering,
        "yaw_rate": yaw_rate,
        "heading_deg": heading_deg,
        "damage_pct": damage_pct,
        "pos": list(pos) if pos else [0.0, 0.0, t * spd_ms],
    }
    if forward is not None:
        d["forward"] = list(forward)
    d.update(extra)
    return d


class SchoolRuleTests(unittest.TestCase):
    def test_clean_city_drive_passes(self) -> None:
        frames = [
            make_frame(i * 0.1, speed_kmh=42.0, lane_offset_m=0.05,
                       lead_dist_m=30.0, turn_signal="off",
                       mirror_check=("rear" if i % 60 == 0 else ""))
            for i in range(100)
        ]
        res = school.evaluate_session(frames, "idp_city")
        self.assertTrue(res.passed, res.fail_reasons)
        self.assertEqual(res.score, 100)
        self.assertEqual(res.penalty_points, 0)
        self.assertEqual(res.rules["lane_keeping"].status, "pass")
        self.assertEqual(res.rules["following_headway"].status, "pass")

    def test_lane_keeping_exact_and_fallback(self) -> None:
        exact = [
            make_frame(i * 0.1, speed_kmh=50.0, lane_offset_m=1.2 if i >= 5 else 0.0)
            for i in range(25)
        ]
        res = school.evaluate_session(exact, "idp_city")
        self.assertIn(res.rules["lane_keeping"].status, ("warn", "fail"))
        self.assertTrue(any(e.rule == "lane_keeping" and e.severity == "major" for e in res.events))

        # Fallback straight-line lateral drift without lane_offset_m.
        drift = [
            make_frame(i * 0.1, speed_kmh=45.0, heading_deg=0.0,
                       pos=(i * 0.15, 0.0, i * 1.25))
            for i in range(30)
        ]
        res2 = school.evaluate_session(drift, "idp_city")
        self.assertTrue(any(e.rule == "lane_keeping" for e in res2.events))

    def test_indicator_before_turn_and_lane_change(self) -> None:
        frames = []
        for i in range(60):
            t = i * 0.1
            if i < 20:
                frames.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.0, turn_signal="off"))
            elif i < 40:
                # Left turn (yaw_rate > 0) with NO indicator!
                frames.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.45,
                                         heading_deg=(i - 20) * 2.5, turn_signal="off"))
            else:
                frames.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.0,
                                         heading_deg=50.0, turn_signal="off"))
        res = school.evaluate_session(frames, "idp_city")
        self.assertTrue(any(e.rule == "indicator_usage" and e.severity == "major" for e in res.events))

        # Now same turn WITH proper 2.0s left indicator lead -> NO fault!
        good = []
        for i in range(60):
            t = i * 0.1
            if i < 20:
                good.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.0, turn_signal="left"))
            elif i < 40:
                good.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.45,
                                       heading_deg=(i - 20) * 2.5, turn_signal="left"))
            else:
                good.append(make_frame(t, speed_kmh=30.0, yaw_rate=0.0,
                                       heading_deg=50.0, turn_signal="off"))
        res_good = school.evaluate_session(good, "idp_city")
        self.assertFalse(any(e.rule == "indicator_usage" for e in res_good.events))

        # Lane change without signal using sig_bits packed format.
        lc = [
            make_frame(i * 0.1, speed_kmh=60.0, sig_bits=0,
                       lane_offset_m=0.0 if i < 10 else 2.2)
            for i in range(25)
        ]
        res_lc = school.evaluate_session(lc, "idp_highway")
        self.assertTrue(any(e.rule == "indicator_usage" and "lane change" in e.message for e in res_lc.events))

        # Unavailable when no signal fields exist at all.
        nosig = [make_frame(i * 0.1) for i in range(10)]
        self.assertEqual(school.evaluate_session(nosig).rules["indicator_usage"].status, "unavailable")

    def test_stop_sign_compliance(self) -> None:
        # Blown stop sign -> critical fail.
        blown = [
            make_frame(i * 0.1, speed_kmh=30.0, stop_sign_dist_m=15.0 - i * 1.5, stop_sign_id="s1")
            for i in range(15)
        ]
        res_b = school.evaluate_session(blown, "idp_city")
        self.assertFalse(res_b.passed)
        self.assertTrue(any(e.rule == "stop_sign_compliance" and e.severity == "critical" for e in res_b.events))

        # Full stop held for 1.3s before crossing stop line -> pass.
        good = []
        t = 0.0
        for d in [10.0, 6.0, 2.0]:
            good.append(make_frame(t, speed_kmh=20.0, stop_sign_dist_m=d, stop_sign_id="s1"))
            t += 0.1
        for _ in range(14):
            good.append(make_frame(t, speed_kmh=0.0, stop_sign_dist_m=0.5, stop_sign_id="s1"))
            t += 0.1
        for d in [-0.5, -3.0]:
            good.append(make_frame(t, speed_kmh=12.0, stop_sign_dist_m=d, stop_sign_id="s1"))
            t += 0.1
        res_g = school.evaluate_session(good, "idp_city")
        self.assertEqual(res_g.rules["stop_sign_compliance"].status, "pass")

    def test_speed_limit(self) -> None:
        frames = [make_frame(i * 0.1, speed_kmh=82.0) for i in range(25)]
        res = school.evaluate_session(frames, "idp_city")  # limit 50 -> +32 critical
        self.assertFalse(res.passed)
        self.assertTrue(any(e.rule == "speed_limit" and e.severity == "critical" for e in res.events))

    def test_following_headway_dry_and_wet(self) -> None:
        # 54 km/h = 15 m/s; lead_dist = 8 m -> 0.53s critical tailgating.
        close = [make_frame(i * 0.1, speed_kmh=54.0, lead_dist_m=8.0) for i in range(15)]
        res = school.evaluate_session(close, "idp_city")
        self.assertTrue(any(e.rule == "following_headway" and e.severity == "critical" for e in res.events))

        # 2.4s headway is OK dry, warns in wet weather (target 3.0s).
        wet = [make_frame(i * 0.1, speed_kmh=54.0, lead_dist_m=36.0, weather="rain") for i in range(25)]
        res_w = school.evaluate_session(wet, "idp_city")
        self.assertTrue(any(e.rule == "following_headway" and e.severity == "minor" for e in res_w.events))

        # Unavailable when lead_dist_m omitted.
        none_f = [make_frame(i * 0.1) for i in range(10)]
        self.assertEqual(school.evaluate_session(none_f).rules["following_headway"].status, "unavailable")

    def test_safe_cornering(self) -> None:
        # 20 m/s * 0.48 rad/s = 9.6 m/s^2 = 0.98 g -> critical.
        frames = [make_frame(i * 0.1, speed_kmh=72.0, yaw_rate=0.48, brakes=0.7) for i in range(12)]
        res = school.evaluate_session(frames, "idp_city")
        self.assertTrue(any(e.rule == "safe_cornering" and e.severity == "critical" for e in res.events))
        self.assertTrue(any("mid-corner" in e.message for e in res.events))

    def test_smoothness_jerk_and_stab(self) -> None:
        frames = [make_frame(0.0, speed_kmh=60.0, brakes=0.0)]
        # Sudden brake stomp in 0.1s -> high d_brk, decel, jerk.
        for i in range(1, 10):
            frames.append(make_frame(i * 0.1, speed_kmh=max(0.0, 60.0 - i * 3.8),
                                     brakes=0.9 if i >= 1 else 0.0))
        res = school.evaluate_session(frames, "idp_city")
        rules = [e.message for e in res.events if e.rule == "smoothness"]
        self.assertTrue(any("Brake stab" in m for m in rules))
        self.assertTrue(any("braking" in m or "jerk" in m for m in rules))

    def test_smooth_steering_oscillation(self) -> None:
        seq = [0.25, -0.25, 0.25, -0.25, 0.25, -0.25, 0.25]
        frames = [make_frame(i * 0.15, dt_ms=150.0, speed_kmh=60.0, steering=seq[i % len(seq)])
                  for i in range(12)]
        res = school.evaluate_session(frames, "idp_city")
        self.assertTrue(any(e.rule == "smooth_steering" for e in res.events))

    def test_reverse_parking(self) -> None:
        frames = [
            make_frame(0.0, gear=2, speed_kmh=10.0),
            make_frame(0.1, gear=0, speed_kmh=10.0),  # shifted R while moving!
            make_frame(0.2, gear=0, speed_kmh=28.0),  # reversing too fast!
            make_frame(0.3, gear=1, speed_kmh=0.0, park_gear=True, handbrake=0.0,
                       target_heading_deg=0.0, heading_deg=25.0),
        ]
        res = school.evaluate_session(frames, "parking_hill")
        msgs = [e.message for e in res.events if e.rule == "reverse_parking"]
        self.assertTrue(any("Shifted R<->D" in m for m in msgs))
        self.assertTrue(any("Too fast in reverse" in m for m in msgs))
        self.assertTrue(any("without setting handbrake" in m for m in msgs))
        self.assertTrue(any("alignment" in m for m in msgs))

    def test_hill_start(self) -> None:
        # Uphill 8% slope (forward[1] = 0.08), rollback > 1.0m -> critical.
        bad = [
            make_frame(0.0, speed_kmh=0.0, forward_speed=0.0, gear=2, forward=(0.0, 0.08, 0.997), handbrake=0.0),
            make_frame(0.5, dt_ms=500.0, speed_kmh=4.0, forward_speed=-1.2, gear=2, forward=(0.0, 0.08, 0.997)),
            make_frame(1.0, dt_ms=500.0, speed_kmh=4.0, forward_speed=-1.2, gear=2, forward=(0.0, 0.08, 0.997)),
            make_frame(1.5, dt_ms=500.0, speed_kmh=10.0, forward_speed=2.5, gear=2, forward=(0.0, 0.08, 0.997)),
        ]
        res_bad = school.evaluate_session(bad, "parking_hill")
        self.assertTrue(any(e.rule == "hill_start" and e.severity == "critical" for e in res_bad.events))

        # Clean hill start with handbrake -> info praise, no penalty.
        good = [
            make_frame(0.0, speed_kmh=0.0, forward_speed=0.0, gear=2, grade_pct=8.0, handbrake=1.0),
            make_frame(0.3, dt_ms=300.0, speed_kmh=2.0, forward_speed=0.5, gear=2, grade_pct=8.0, handbrake=0.5),
            make_frame(0.6, dt_ms=300.0, speed_kmh=10.0, forward_speed=2.8, gear=2, grade_pct=8.0, handbrake=0.0),
        ]
        res_g = school.evaluate_session(good, "parking_hill")
        self.assertEqual(res_g.rules["hill_start"].penalty, 0)
        self.assertTrue(any(e.rule == "hill_start" and e.severity == "info" for e in res_g.events))

    def test_mirror_checks(self) -> None:
        frames = [
            make_frame(0.0, gear=1, speed_kmh=0.0, mirror_check=""),
            make_frame(0.5, dt_ms=500.0, gear=0, speed_kmh=3.0, mirror_check=""),  # no rear check!
            make_frame(1.0, dt_ms=500.0, gear=0, speed_kmh=5.0, mirror_check="rear"),
        ]
        res = school.evaluate_session(frames, "idp_city")
        self.assertTrue(any(e.rule == "mirror_checks" and e.severity == "major" for e in res.events))

    def test_gear_discipline(self) -> None:
        frames = []
        for i in range(25):
            # Lugging in 5th gear at 25 km/h, 1200 RPM, full throttle.
            frames.append(make_frame(i * 0.1, speed_kmh=25.0, gear=5, auto_gear=False,
                                     rpm=1200.0, redline=6500.0, throttle=0.85))
        for i in range(25, 45):
            # Coasting in Neutral at 40 km/h.
            frames.append(make_frame(i * 0.1, speed_kmh=40.0, gear=1, auto_gear=False, rpm=900.0))
        for i in range(45, 58):
            # Over-revving past 98% redline.
            frames.append(make_frame(i * 0.1, speed_kmh=50.0, gear=2, auto_gear=False,
                                     rpm=6450.0, redline=6500.0))
        res = school.evaluate_session(frames, "idp_city")
        msgs = [e.message for e in res.events if e.rule == "gear_discipline"]
        self.assertTrue(any("lugging" in m for m in msgs))
        self.assertTrue(any("neutral" in m for m in msgs))
        self.assertTrue(any("redline" in m for m in msgs))

        auto_f = [make_frame(i * 0.1, auto_gear=True) for i in range(10)]
        self.assertEqual(school.evaluate_session(auto_f, "idp_city").rules["gear_discipline"].status, "n/a")

    def test_eco_vs_sport_and_collision_and_cli(self) -> None:
        eco_frames = [make_frame(i * 0.1, speed_kmh=45.0, rpm=2000.0, redline=6500.0, throttle=0.2)
                      for i in range(40)]
        agg_frames = [make_frame(i * 0.1, speed_kmh=70.0 + (i % 2) * 3.0, rpm=6100.0, redline=6500.0,
                                 throttle=1.0 if i % 2 == 0 else 0.0, steering=0.3 if i % 2 == 0 else -0.3,
                                 lateral_speed=6.0, yaw_rate=0.45, brakes=0.7 if i % 2 else 0.0)
                      for i in range(40)]
        r_eco = school.evaluate_session(eco_frames, "eco_drive")
        r_agg = school.evaluate_session(agg_frames, "eco_drive")
        self.assertGreater(r_eco.eco_score, r_agg.eco_score)
        self.assertGreater(r_eco.sport_score, r_agg.sport_score)

        # Collision triggers critical fail.
        hit = [make_frame(0.0, damage_pct=10.0), make_frame(0.1, damage_pct=13.5)]
        res_hit = school.evaluate_session(hit, "idp_city")
        self.assertFalse(res_hit.passed)
        self.assertTrue(any(e.rule == "collision" and e.severity == "critical" for e in res_hit.events))

        # Coach hint length <= 56 chars.
        hint = school.live_coach_hint(agg_frames, "idp_city")
        self.assertTrue(0 < len(hint) <= school.COACH_MAX_LEN)

        # CLI smoke test via temporary JSON file.
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "log.json"
            p.write_text(json.dumps(eco_frames))
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = school.main(["evaluate", str(p), "--curriculum", "eco_drive", "--json"])
            self.assertEqual(rc, 0)
            parsed = json.loads(buf.getvalue())
            self.assertTrue(parsed["passed"])

        # Live smoke check with empty/mocked hint fallback on missing field.
        self.assertEqual(math.isfinite(r_eco.duration_s), True)


if __name__ == "__main__":
    unittest.main()
