#!/usr/bin/env python3
"""Generate freestanding C and JSON vehicle specifications for Midtown Madness.

Combines:
  - /tmp/opencode/cars.json            (stock TUNE/VP*.MMCARSIM dump)
  - TUNE/VEHICLESTATS.CSV in core.ar   (in-game showroom stat sheet, optional)
  - BMS/<CAR>/{BODY_H,WHL*_H}.BMS      (mesh wheel centers/extents, optional)
  - Curated real-world / calibrated specs for all 12 player vehicles

Outputs:
  - build/carspecs.h     (freestanding C99/MSVC table: static const VehicleSpec kCarSpecs[12])
  - build/carspecs.json  (full spec + stock/BMS provenance for tooling & docs)

Pure Python stdlib only. Does not modify game files.
"""
from __future__ import annotations

import csv
import io
import json
import math
import os
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
STOCK_JSON = Path("/tmp/opencode/cars.json")
CORE_AR = Path(os.path.expanduser("~/Games/MidtownMadness/game/core.ar"))
OUT_H = ROOT / "build" / "carspecs.h"
OUT_JSON = ROOT / "build" / "carspecs.json"

PLAYER_CARS = (
    "VPBUG",
    "VPBULLET",
    "VPBUS",
    "VPCADDIE",
    "VPCOP",
    "VPFER",
    "VPFORD",
    "VPMTRUCK",
    "VPMUSTANG99",
    "VPPANOZ",
    "VPPANOZGT",
    "VPSEMI",
)

DRIVETRAIN_ID = {"RWD": 0, "FWD": 1, "AWD": 2}
TORQUE_PTS = 9
MAX_GEARS = 8
G = 9.80665
RHO_AIR = 1.225
RPM_TO_RADS = 2.0 * math.pi / 60.0


def load_ares_entries(path: Path) -> tuple[bytes, dict[str, tuple[int, int]]]:
    """Read ARES archive directory using pure stdlib (same format as ares.py)."""
    if not path.is_file():
        return b"", {}
    data = path.read_bytes()
    if len(data) < 16:
        return b"", {}
    magic, count, roots, size = struct.unpack_from("<4sIII", data, 0)
    if magic != b"ARES" or 16 + count * 12 + size > len(data):
        return b"", {}
    names = data[16 + count * 12 : 16 + count * 12 + size]

    def text(i: int) -> str:
        end = names.index(0, i)
        return names[i:end].decode("latin1")

    out: dict[str, tuple[int, int]] = {}
    seen: set[int] = set()

    def walk(start: int, n: int, parent: str) -> None:
        if start < 0 or n < 0 or start + n > count:
            return
        for i in range(start, start + n):
            if i in seen:
                continue
            seen.add(i)
            a, b, c = struct.unpack_from("<III", data, 16 + i * 12)
            nm = text(c >> 14).replace("\x01", str((c >> 1) & 8191))
            if b >> 23:
                nm += "." + text(b >> 23)
            p = parent + nm
            ln = b & 0x7FFFFF
            if c & 1:
                walk(a, ln, p + "/")
            elif a + ln <= len(data):
                out[p] = (a, ln)

    walk(0, roots, "")
    return data, out


def load_vehiclestats(data: bytes, entries: dict[str, tuple[int, int]]) -> dict[str, dict]:
    hit = entries.get("TUNE/VEHICLESTATS.CSV")
    if not hit:
        return {}
    off, sz = hit
    raw = data[off : off + sz].decode("latin1", errors="replace")
    reader = csv.DictReader(io.StringIO(raw))
    rows: dict[str, dict] = {}
    for row in reader:
        cleaned = {k.strip(): v.strip() for k, v in row.items() if k is not None}
        name = cleaned.get("VEHICLE", "")
        if name:
            rows[name] = cleaned
    return rows


def load_bms_geometry(data: bytes, entries: dict[str, tuple[int, int]]) -> dict[str, dict]:
    """Extract wheel center/radius and body box stats from BMS/<CAR>/*_H.BMS."""
    out: dict[str, dict] = {}
    for car in PLAYER_CARS:
        whls = {}
        body = None
        bk = f"BMS/{car}/BODY_H.BMS"
        if bk in entries:
            off, sz = entries[bk]
            if sz >= 48:
                body = struct.unpack_from("<12f", data, off)
        for wi in range(4):
            wk = f"BMS/{car}/WHL{wi}_H.BMS"
            if wk in entries:
                off, sz = entries[wk]
                if sz >= 48:
                    whls[wi] = struct.unpack_from("<12f", data, off)
        if whls and 0 in whls and 3 in whls:
            fl = whls[0]
            fr = whls.get(1)
            rr = whls.get(2)
            rl = whls[3]
            wb = float(rl[3] - fl[3])
            tr_f = float(fr[1] - fl[1]) if fr else 0.0
            tr_r = float(rr[1] - rl[1]) if rr else tr_f
            out[car] = {
                "wheelbase_m": round(wb, 3),
                "track_front_m": round(tr_f, 3),
                "track_rear_m": round(tr_r, 3),
                "wheel_center_y_front_m": round(float(fl[2]), 3),
                "wheel_center_y_rear_m": round(float(rl[2]), 3),
                "whl0_ext": [round(float(x), 3) for x in fl[8:11]],
                "whl2_ext": [round(float(x), 3) for x in (rr[8:11] if rr else rl[8:11])],
                "body_ext": [round(float(x), 3) for x in body[8:11]] if body else None,
            }
    return out


def load_mmcarsim_extras(data: bytes, entries: dict[str, tuple[int, int]]) -> dict[str, dict]:
    out: dict[str, dict] = {}
    keys = ("UpshiftThreshold", "DownshiftThreshold", "DamageSmokeOffset", "DriftTorque")
    for car in PLAYER_CARS:
        k = f"TUNE/{car}.MMCARSIM"
        if k not in entries:
            continue
        off, sz = entries[k]
        txt = data[off : off + sz].decode("latin1", errors="replace")
        rec = {}
        for key in keys:
            m = re.search(rf"\b{key}\s+([^\r\n]+)", txt)
            if m:
                rec[key] = m.group(1).strip()
        out[car] = rec
    return out


def magic_c_from_ratio(mu_slide: float, mu_peak: float) -> float:
    """Pacejka shape factor C in (1, 2) such that sin(C*pi/2) = mu_slide/mu_peak."""
    r = max(0.35, min(0.995, mu_slide / mu_peak))
    return 2.0 - (2.0 / math.pi) * math.asin(r)


def make_torque_curve(
    redline_rpm: float,
    peak_tq_nm: float,
    peak_pw_kw: float,
    raw_shape: list[float],
) -> tuple[list[float], float, float]:
    """Normalize a 9-point torque curve (0..1 of redline) and cap power cleanly."""
    assert len(raw_shape) == TORQUE_PTS
    mx = max(raw_shape)
    capped = [max(0.0, v / mx) for v in raw_shape]
    best_kw = 0.0
    for i, frac in enumerate(capped):
        rpm = redline_rpm * i / (TORQUE_PTS - 1)
        if rpm <= 0.0:
            continue
        pw_kw = (peak_tq_nm * frac) * (rpm * RPM_TO_RADS) / 1000.0
        if pw_kw > peak_pw_kw:
            capped[i] = (peak_pw_kw * 1000.0 / (rpm * RPM_TO_RADS)) / peak_tq_nm
        pw_kw2 = (peak_tq_nm * capped[i]) * (rpm * RPM_TO_RADS) / 1000.0
        if pw_kw2 > best_kw:
            best_kw = pw_kw2
    achieved_tq = max(capped) * peak_tq_nm
    return [round(v, 4) for v in capped], round(achieved_tq, 2), round(best_kw, 2)


def make_tyre(
    mu_peak: float,
    mu_slide: float,
    lat_b: float,
    long_b: float,
    curvature_e: float,
    load_ref_n: float,
    load_sens: float,
    relax_len_m: float,
) -> dict:
    return {
        "muPeak": round(mu_peak, 4),
        "muSlide": round(mu_slide, 4),
        "latB": round(lat_b, 4),
        "longB": round(long_b, 4),
        "shapeC": round(magic_c_from_ratio(mu_slide, mu_peak), 4),
        "curvatureE": round(curvature_e, 4),
        "loadRefN": round(load_ref_n, 1),
        "loadSens": round(load_sens, 4),
        "relaxLenM": round(relax_len_m, 4),
    }


def make_gear_array(reverse_ratio: float, fwd_ratios: list[float]) -> list[float]:
    """Pack into mmTransmission 8-slot layout: [R(<0), N(0), 1st, 2nd, ...]."""
    assert 1 <= len(fwd_ratios) <= 6
    arr = [-abs(reverse_ratio), 0.0] + [float(r) for r in fwd_ratios]
    while len(arr) < MAX_GEARS:
        arr.append(0.0)
    return [round(x, 4) for x in arr]


RAW_SPECS: dict[str, dict] = {
    "VPBUG": {
        "name": "1999 VW New Beetle 1.8T",
        "csvName": "Bug",
        "identityConfidence": "confirmed (ui.ar BEETLE.INFO + BMS)",
        "notes": "Calibrated to 1.8T 5-speed manual (~162 hp mild tune vs 150 hp stock, 240 hp MM1 CSV).",
        "drivetrain": "FWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 1265.0,
        "lengthM": 4.09,
        "widthM": 1.72,
        "wheelbase": 2.508,
        "frontWeightFrac": 0.61,
        "trackFront": 1.508,
        "trackRear": 1.494,
        "cgHeight": 0.54,
        "wheelRadiusFront": 0.312,
        "wheelRadiusRear": 0.312,
        "frontSpring": 28000.0,
        "rearSpring": 25000.0,
        "frontDamp": 3200.0,
        "rearDamp": 2900.0,
        "rollStiffFrontFrac": 0.60,
        "yawInertiaFactor": 0.90,
        "idleRpm": 850.0,
        "peakTorqueNm": 225.0,
        "peakTorqueRpm": 2600.0,
        "peakPowerKw": 121.0,  # ~162 hp
        "redlineRpm": 6500.0,
        "torqueShape": [0.44, 0.66, 0.94, 1.00, 1.00, 0.99, 0.96, 0.91, 0.78],
        "engineInertia": 0.14,
        "engineBrakeNm": 42.0,
        "drivetrainEff": 0.89,
        "reverseRatio": 3.60,
        "fwdGears": [3.30, 1.94, 1.31, 1.03, 0.84],
        "finalDrive": 3.94,
        "upshiftRpm": 6100.0,
        "downshiftRpm": 2100.0,
        "clutchEngageRpm": 1750.0,
        "shiftTimeSec": 0.22,
        "maxBrakeDecelG": 1.05,
        "brakeBiasFront": 0.70,
        "handbrakeTorqueRearNm": 2800.0,
        "absSlipTarget": 0.13,
        "cdA": 0.78,
        "clAFront": -0.04,
        "clARear": -0.03,
        "crr": 0.012,
        "frontTyre": (0.95, 0.79, 8.2, 12.2, 0.10, 0.10, 0.45),
        "rearTyre": (0.97, 0.81, 8.8, 12.6, 0.10, 0.10, 0.45),
        "maxSteerLowDeg": 34.0,
        "steerWheelRatio": 16.0,
        "steerRateDegS": 560.0,
        "steerReturnDegS": 820.0,
        "steerAssistDefault": 0.30,
        "understeerGrad": 0.0022,
    },
    "VPBULLET": {
        "name": "1968 Ford Mustang Fastback 390 GT",
        "csvName": "68 Mustang",
        "identityConfidence": "confirmed (ui.ar FASTBACK.INFO + BMS)",
        "notes": "Classic 390ci S-code FE V8 (270 hp / 475 Nm net), 4-speed Toploader, period radial tyres, no ABS.",
        "drivetrain": "RWD",
        "hasAbs": 0,
        "autoDefault": 0,
        "mass": 1510.0,
        "lengthM": 4.66,
        "widthM": 1.80,
        "wheelbase": 2.743,
        "frontWeightFrac": 0.55,
        "trackFront": 1.486,
        "trackRear": 1.486,
        "cgHeight": 0.53,
        "wheelRadiusFront": 0.335,
        "wheelRadiusRear": 0.335,
        "frontSpring": 32000.0,
        "rearSpring": 28000.0,
        "frontDamp": 3000.0,
        "rearDamp": 2600.0,
        "rollStiffFrontFrac": 0.58,
        "yawInertiaFactor": 0.94,
        "idleRpm": 750.0,
        "peakTorqueNm": 475.0,
        "peakTorqueRpm": 3000.0,
        "peakPowerKw": 201.0,  # ~270 hp
        "redlineRpm": 5600.0,
        "torqueShape": [0.48, 0.74, 0.90, 0.98, 1.00, 0.98, 0.92, 0.84, 0.69],
        "engineInertia": 0.24,
        "engineBrakeNm": 72.0,
        "drivetrainEff": 0.87,
        "reverseRatio": 2.78,
        "fwdGears": [2.78, 1.93, 1.36, 1.00],
        "finalDrive": 3.25,
        "upshiftRpm": 5300.0,
        "downshiftRpm": 1950.0,
        "clutchEngageRpm": 1500.0,
        "shiftTimeSec": 0.28,
        "maxBrakeDecelG": 0.86,
        "brakeBiasFront": 0.68,
        "handbrakeTorqueRearNm": 3400.0,
        "absSlipTarget": 0.14,
        "cdA": 0.84,
        "clAFront": -0.08,
        "clARear": -0.04,
        "crr": 0.014,
        "frontTyre": (0.86, 0.71, 7.0, 10.6, 0.15, 0.11, 0.55),
        "rearTyre": (0.89, 0.73, 7.4, 11.2, 0.15, 0.11, 0.55),
        "maxSteerLowDeg": 32.0,
        "steerWheelRatio": 17.5,
        "steerRateDegS": 540.0,
        "steerReturnDegS": 780.0,
        "steerAssistDefault": 0.32,
        "understeerGrad": 0.0018,
    },
    "VPBUS": {
        "name": "New Flyer D40LF City Transit Bus",
        "csvName": "Bus",
        "identityConfidence": "high (ui.ar BUS.INFO + BMS wb=7.36 m)",
        "notes": "40-ft low-floor urban bus (12.2 t curb + ~2 t passengers = 14.2 t loaded). Series 50 / Allison B400R 6-speed.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 14200.0,
        "lengthM": 12.18,
        "widthM": 2.59,
        "wheelbase": 7.36,
        "frontWeightFrac": 0.36,
        "trackFront": 2.14,
        "trackRear": 1.98,
        "cgHeight": 1.25,
        "wheelRadiusFront": 0.525,
        "wheelRadiusRear": 0.525,
        "frontSpring": 195000.0,
        "rearSpring": 290000.0,
        "frontDamp": 21000.0,
        "rearDamp": 28000.0,
        "rollStiffFrontFrac": 0.42,
        "yawInertiaFactor": 0.98,
        "idleRpm": 600.0,
        "peakTorqueNm": 1300.0,
        "peakTorqueRpm": 1200.0,
        "peakPowerKw": 235.0,  # ~315 hp
        "redlineRpm": 2300.0,
        "torqueShape": [0.46, 0.76, 0.93, 0.99, 1.00, 0.99, 0.96, 0.89, 0.76],
        "engineInertia": 1.35,
        "engineBrakeNm": 260.0,
        "drivetrainEff": 0.86,
        "reverseRatio": 5.03,
        "fwdGears": [3.49, 1.86, 1.41, 1.00, 0.75, 0.65],
        "finalDrive": 5.38,
        "upshiftRpm": 2220.0,
        "downshiftRpm": 980.0,
        "clutchEngageRpm": 900.0,
        "shiftTimeSec": 0.36,
        "maxBrakeDecelG": 0.62,
        "brakeBiasFront": 0.44,
        "handbrakeTorqueRearNm": 65000.0,
        "absSlipTarget": 0.14,
        "cdA": 6.00,
        "clAFront": 0.0,
        "clARear": 0.0,
        "crr": 0.0085,
        "frontTyre": (0.76, 0.62, 6.2, 9.5, 0.20, 0.08, 0.80),
        "rearTyre": (0.78, 0.64, 6.8, 10.2, 0.20, 0.08, 0.80),
        "maxSteerLowDeg": 42.0,
        "steerWheelRatio": 22.0,
        "steerRateDegS": 440.0,
        "steerReturnDegS": 680.0,
        "steerAssistDefault": 0.25,
        "understeerGrad": 0.0030,
    },
    "VPCADDIE": {
        "name": "1999 Cadillac Eldorado ETC",
        "csvName": "Caddi",
        "identityConfidence": "confirmed (ui.ar CADDI.INFO + BMS)",
        "notes": "4.6L Northstar DOHC V8 FWD touring coupe, 4T80-E 4-speed auto, 3.71 final drive, ABS.",
        "drivetrain": "FWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 1743.0,
        "lengthM": 5.09,
        "widthM": 1.92,
        "wheelbase": 2.743,
        "frontWeightFrac": 0.62,
        "trackFront": 1.570,
        "trackRear": 1.554,
        "cgHeight": 0.55,
        "wheelRadiusFront": 0.338,
        "wheelRadiusRear": 0.338,
        "frontSpring": 31000.0,
        "rearSpring": 25000.0,
        "frontDamp": 3300.0,
        "rearDamp": 2800.0,
        "rollStiffFrontFrac": 0.62,
        "yawInertiaFactor": 0.96,
        "idleRpm": 700.0,
        "peakTorqueNm": 400.0,
        "peakTorqueRpm": 4400.0,
        "peakPowerKw": 224.0,  # ~300 hp
        "redlineRpm": 6500.0,
        "torqueShape": [0.44, 0.66, 0.82, 0.92, 0.97, 1.00, 0.98, 0.94, 0.82],
        "engineInertia": 0.21,
        "engineBrakeNm": 56.0,
        "drivetrainEff": 0.87,
        "reverseRatio": 2.14,
        "fwdGears": [2.96, 1.63, 1.00, 0.68],
        "finalDrive": 3.71,
        "upshiftRpm": 6200.0,
        "downshiftRpm": 2200.0,
        "clutchEngageRpm": 1450.0,
        "shiftTimeSec": 0.30,
        "maxBrakeDecelG": 0.98,
        "brakeBiasFront": 0.72,
        "handbrakeTorqueRearNm": 3400.0,
        "absSlipTarget": 0.13,
        "cdA": 0.74,
        "clAFront": -0.04,
        "clARear": -0.02,
        "crr": 0.012,
        "frontTyre": (0.92, 0.76, 7.8, 11.6, 0.10, 0.10, 0.48),
        "rearTyre": (0.94, 0.78, 8.2, 12.0, 0.10, 0.10, 0.48),
        "maxSteerLowDeg": 33.0,
        "steerWheelRatio": 16.2,
        "steerRateDegS": 540.0,
        "steerReturnDegS": 800.0,
        "steerAssistDefault": 0.30,
        "understeerGrad": 0.0028,
    },
    "VPCOP": {
        "name": "1999 Ford Mustang GT Cruiser",
        "csvName": "Cop Car",
        "identityConfidence": "confirmed (ui.ar COP.INFO + BMS matches VPMUSTANG99)",
        "notes": "Pursuit-package Mustang GT: lightbar (+CdA), cage (+mass), uprated springs/brakes, 3.55 axle, ~285 hp.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 1560.0,
        "lengthM": 4.66,
        "widthM": 1.86,
        "wheelbase": 2.573,
        "frontWeightFrac": 0.55,
        "trackFront": 1.534,
        "trackRear": 1.540,
        "cgHeight": 0.54,
        "wheelRadiusFront": 0.326,
        "wheelRadiusRear": 0.326,
        "frontSpring": 44000.0,
        "rearSpring": 38000.0,
        "frontDamp": 4200.0,
        "rearDamp": 3700.0,
        "rollStiffFrontFrac": 0.55,
        "yawInertiaFactor": 0.92,
        "idleRpm": 750.0,
        "peakTorqueNm": 425.0,
        "peakTorqueRpm": 4000.0,
        "peakPowerKw": 213.0,  # ~285 hp
        "redlineRpm": 6000.0,
        "torqueShape": [0.46, 0.68, 0.84, 0.94, 0.99, 1.00, 0.97, 0.91, 0.77],
        "engineInertia": 0.20,
        "engineBrakeNm": 60.0,
        "drivetrainEff": 0.88,
        "reverseRatio": 3.22,
        "fwdGears": [3.37, 1.99, 1.33, 1.00, 0.67],
        "finalDrive": 3.55,
        "upshiftRpm": 5800.0,
        "downshiftRpm": 2200.0,
        "clutchEngageRpm": 1550.0,
        "shiftTimeSec": 0.20,
        "maxBrakeDecelG": 1.08,
        "brakeBiasFront": 0.67,
        "handbrakeTorqueRearNm": 3600.0,
        "absSlipTarget": 0.13,
        "cdA": 0.88,
        "clAFront": -0.02,
        "clARear": 0.02,
        "crr": 0.012,
        "frontTyre": (0.99, 0.82, 8.6, 12.8, 0.10, 0.10, 0.44),
        "rearTyre": (1.02, 0.85, 9.0, 13.2, 0.10, 0.10, 0.44),
        "maxSteerLowDeg": 32.0,
        "steerWheelRatio": 15.0,
        "steerRateDegS": 580.0,
        "steerReturnDegS": 860.0,
        "steerAssistDefault": 0.30,
        "understeerGrad": 0.0016,
    },
    "VPFER": {
        "name": "Ferrari F355 Berlinetta (cut vehicle)",
        "csvName": None,
        "identityConfidence": "high (DLP/VPFER.DLP + ENGINEFERRARI1.22K.WAV + 8500 rpm/6-spd TUNE)",
        "notes": "Cut before release (licensing); repurposed as VCK 'Red Rocket'. Mid-engine 3.5L V8, 6-speed gated manual, Bosch ABS.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 0,
        "mass": 1420.0,
        "lengthM": 4.25,
        "widthM": 1.90,
        "wheelbase": 2.450,
        "frontWeightFrac": 0.42,
        "trackFront": 1.514,
        "trackRear": 1.615,
        "cgHeight": 0.44,
        "wheelRadiusFront": 0.320,
        "wheelRadiusRear": 0.330,
        "frontSpring": 52000.0,
        "rearSpring": 62000.0,
        "frontDamp": 4800.0,
        "rearDamp": 5400.0,
        "rollStiffFrontFrac": 0.46,
        "yawInertiaFactor": 0.84,
        "idleRpm": 950.0,
        "peakTorqueNm": 363.0,
        "peakTorqueRpm": 6000.0,
        "peakPowerKw": 280.0,  # ~375 hp
        "redlineRpm": 8500.0,
        "torqueShape": [0.36, 0.56, 0.72, 0.84, 0.92, 0.98, 1.00, 0.96, 0.87],
        "engineInertia": 0.12,
        "engineBrakeNm": 65.0,
        "drivetrainEff": 0.89,
        "reverseRatio": 3.07,
        "fwdGears": [3.07, 2.16, 1.61, 1.27, 1.03, 0.84],
        "finalDrive": 4.35,
        "upshiftRpm": 8250.0,
        "downshiftRpm": 3200.0,
        "clutchEngageRpm": 2300.0,
        "shiftTimeSec": 0.20,
        "maxBrakeDecelG": 1.18,
        "brakeBiasFront": 0.62,
        "handbrakeTorqueRearNm": 3200.0,
        "absSlipTarget": 0.12,
        "cdA": 0.57,
        "clAFront": 0.08,
        "clARear": 0.14,
        "crr": 0.011,
        "frontTyre": (1.07, 0.88, 9.6, 13.8, 0.12, 0.11, 0.36),
        "rearTyre": (1.12, 0.92, 10.6, 14.5, 0.12, 0.11, 0.36),
        "maxSteerLowDeg": 32.0,
        "steerWheelRatio": 14.2,
        "steerRateDegS": 620.0,
        "steerReturnDegS": 900.0,
        "steerAssistDefault": 0.32,
        "understeerGrad": 0.0012,
    },
    "VPFORD": {
        "name": "1999 Ford F-350 Super Duty",
        "csvName": "F350",
        "identityConfidence": "confirmed (ui.ar F350.INFO + BMS wb=4.43 m)",
        "notes": "Crew-cab long-box mass (3050 kg). Power blended to 365 hp / 760 Nm (MMCARSIM 390 hp vs stock 7.3L 235 hp) for ~8-9 s 0-100.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 3050.0,
        "lengthM": 6.66,
        "widthM": 2.03,
        "wheelbase": 4.43,
        "frontWeightFrac": 0.54,
        "trackFront": 1.73,
        "trackRear": 1.70,
        "cgHeight": 0.78,
        "wheelRadiusFront": 0.400,
        "wheelRadiusRear": 0.400,
        "frontSpring": 58000.0,
        "rearSpring": 68000.0,
        "frontDamp": 5400.0,
        "rearDamp": 6200.0,
        "rollStiffFrontFrac": 0.54,
        "yawInertiaFactor": 0.95,
        "idleRpm": 680.0,
        "peakTorqueNm": 760.0,
        "peakTorqueRpm": 2200.0,
        "peakPowerKw": 272.0,  # ~365 hp
        "redlineRpm": 4200.0,
        "torqueShape": [0.50, 0.78, 0.94, 1.00, 1.00, 0.99, 0.96, 0.93, 0.80],
        "engineInertia": 0.42,
        "engineBrakeNm": 120.0,
        "drivetrainEff": 0.88,
        "reverseRatio": 2.18,
        "fwdGears": [2.71, 1.54, 1.00, 0.71],
        "finalDrive": 4.10,
        "upshiftRpm": 4000.0,
        "downshiftRpm": 1500.0,
        "clutchEngageRpm": 1250.0,
        "shiftTimeSec": 0.28,
        "maxBrakeDecelG": 0.82,
        "brakeBiasFront": 0.66,
        "handbrakeTorqueRearNm": 6500.0,
        "absSlipTarget": 0.14,
        "cdA": 1.65,
        "clAFront": -0.05,
        "clARear": 0.0,
        "crr": 0.014,
        "frontTyre": (0.85, 0.70, 6.8, 10.4, 0.16, 0.10, 0.65),
        "rearTyre": (0.88, 0.73, 7.2, 11.0, 0.16, 0.10, 0.65),
        "maxSteerLowDeg": 36.0,
        "steerWheelRatio": 18.0,
        "steerRateDegS": 490.0,
        "steerReturnDegS": 720.0,
        "steerAssistDefault": 0.28,
        "understeerGrad": 0.0024,
    },
    "VPMTRUCK": {
        "name": "Monster Truck (cut vehicle)",
        "csvName": None,
        "identityConfidence": "medium-high (TUNE/VPMTRUCK.MMCARSIM: 5t/800hp/0.4m susp/1.99m smoke/0.95 drag; no mesh in retail core.ar)",
        "notes": "Cut before release (Angel Studios Truck Demo / Monster Truck Madness overlap). AWD 4850 kg, 800 hp V8, planetary hub ratio, no ABS.",
        "drivetrain": "AWD",
        "hasAbs": 0,
        "autoDefault": 1,
        "mass": 4850.0,
        "lengthM": 5.30,
        "widthM": 3.55,
        "wheelbase": 3.65,
        "frontWeightFrac": 0.50,
        "trackFront": 2.85,
        "trackRear": 2.85,
        "cgHeight": 1.30,
        "wheelRadiusFront": 0.78,
        "wheelRadiusRear": 0.78,
        "frontSpring": 42000.0,
        "rearSpring": 42000.0,
        "frontDamp": 5800.0,
        "rearDamp": 5800.0,
        "rollStiffFrontFrac": 0.52,
        "yawInertiaFactor": 0.96,
        "idleRpm": 950.0,
        "peakTorqueNm": 1080.0,
        "peakTorqueRpm": 4400.0,
        "peakPowerKw": 597.0,  # ~800 hp
        "redlineRpm": 6500.0,
        "torqueShape": [0.46, 0.70, 0.86, 0.95, 0.99, 1.00, 0.97, 0.92, 0.78],
        "engineInertia": 0.45,
        "engineBrakeNm": 140.0,
        "drivetrainEff": 0.83,
        "reverseRatio": 3.20,
        "fwdGears": [3.10, 2.15, 1.55, 1.15, 0.88],
        "finalDrive": 9.50,
        "upshiftRpm": 6100.0,
        "downshiftRpm": 2600.0,
        "clutchEngageRpm": 1800.0,
        "shiftTimeSec": 0.34,
        "maxBrakeDecelG": 0.72,
        "brakeBiasFront": 0.54,
        "handbrakeTorqueRearNm": 36000.0,
        "absSlipTarget": 0.15,
        "cdA": 3.20,
        "clAFront": 0.0,
        "clARear": 0.0,
        "crr": 0.024,
        "frontTyre": (0.82, 0.68, 5.8, 9.0, 0.22, 0.09, 0.95),
        "rearTyre": (0.84, 0.69, 6.0, 9.2, 0.22, 0.09, 0.95),
        "maxSteerLowDeg": 34.0,
        "steerWheelRatio": 20.0,
        "steerRateDegS": 440.0,
        "steerReturnDegS": 660.0,
        "steerAssistDefault": 0.25,
        "understeerGrad": 0.0020,
    },
    "VPMUSTANG99": {
        "name": "1999 Ford Mustang GT",
        "csvName": "99 Mustang",
        "identityConfidence": "confirmed (ui.ar MUSTANG99.INFO + BMS)",
        "notes": "4.6L PI SOHC V8 (260 hp, 302 lb-ft), Tremec T-45 5-speed manual, 3.27 axle, ABS.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 0,
        "mass": 1470.0,
        "lengthM": 4.66,
        "widthM": 1.86,
        "wheelbase": 2.573,
        "frontWeightFrac": 0.55,
        "trackFront": 1.534,
        "trackRear": 1.540,
        "cgHeight": 0.52,
        "wheelRadiusFront": 0.326,
        "wheelRadiusRear": 0.326,
        "frontSpring": 38000.0,
        "rearSpring": 32000.0,
        "frontDamp": 3800.0,
        "rearDamp": 3300.0,
        "rollStiffFrontFrac": 0.56,
        "yawInertiaFactor": 0.91,
        "idleRpm": 750.0,
        "peakTorqueNm": 409.0,
        "peakTorqueRpm": 4000.0,
        "peakPowerKw": 194.0,  # ~260 hp
        "redlineRpm": 6000.0,
        "torqueShape": [0.44, 0.66, 0.84, 0.94, 0.99, 1.00, 0.96, 0.88, 0.72],
        "engineInertia": 0.20,
        "engineBrakeNm": 58.0,
        "drivetrainEff": 0.88,
        "reverseRatio": 3.22,
        "fwdGears": [3.37, 1.99, 1.33, 1.00, 0.67],
        "finalDrive": 3.27,
        "upshiftRpm": 5750.0,
        "downshiftRpm": 2150.0,
        "clutchEngageRpm": 1550.0,
        "shiftTimeSec": 0.21,
        "maxBrakeDecelG": 1.04,
        "brakeBiasFront": 0.68,
        "handbrakeTorqueRearNm": 3400.0,
        "absSlipTarget": 0.13,
        "cdA": 0.74,
        "clAFront": -0.04,
        "clARear": 0.00,
        "crr": 0.012,
        "frontTyre": (0.98, 0.82, 8.5, 12.6, 0.10, 0.10, 0.44),
        "rearTyre": (1.02, 0.85, 8.9, 13.2, 0.10, 0.10, 0.44),
        "maxSteerLowDeg": 32.0,
        "steerWheelRatio": 15.2,
        "steerRateDegS": 560.0,
        "steerReturnDegS": 840.0,
        "steerAssistDefault": 0.30,
        "understeerGrad": 0.0017,
    },
    "VPPANOZ": {
        "name": "1999 Panoz AIV Roadster",
        "csvName": "Panoz Roadster",
        "identityConfidence": "confirmed (ui.ar ROADSTER.INFO + BMS)",
        "notes": "Aluminum-intensive 1166 kg roadster with SVT Cobra 4.6L DOHC V8 (305 hp, 407 Nm), T-45 5-speed.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 0,
        "mass": 1166.0,
        "lengthM": 4.02,
        "widthM": 1.85,
        "wheelbase": 2.654,
        "frontWeightFrac": 0.49,
        "trackFront": 1.699,
        "trackRear": 1.618,
        "cgHeight": 0.46,
        "wheelRadiusFront": 0.320,
        "wheelRadiusRear": 0.326,
        "frontSpring": 42000.0,
        "rearSpring": 40000.0,
        "frontDamp": 3900.0,
        "rearDamp": 3700.0,
        "rollStiffFrontFrac": 0.52,
        "yawInertiaFactor": 0.86,
        "idleRpm": 800.0,
        "peakTorqueNm": 407.0,
        "peakTorqueRpm": 4800.0,
        "peakPowerKw": 227.0,  # ~305 hp
        "redlineRpm": 6800.0,
        "torqueShape": [0.42, 0.64, 0.80, 0.90, 0.95, 0.99, 1.00, 0.95, 0.82],
        "engineInertia": 0.16,
        "engineBrakeNm": 56.0,
        "drivetrainEff": 0.89,
        "reverseRatio": 3.22,
        "fwdGears": [3.37, 1.99, 1.33, 1.00, 0.67],
        "finalDrive": 3.27,
        "upshiftRpm": 6550.0,
        "downshiftRpm": 2400.0,
        "clutchEngageRpm": 1750.0,
        "shiftTimeSec": 0.20,
        "maxBrakeDecelG": 1.12,
        "brakeBiasFront": 0.65,
        "handbrakeTorqueRearNm": 3100.0,
        "absSlipTarget": 0.12,
        "cdA": 0.86,
        "clAFront": -0.02,
        "clARear": 0.04,
        "crr": 0.011,
        "frontTyre": (1.06, 0.88, 9.4, 13.6, 0.11, 0.11, 0.38),
        "rearTyre": (1.10, 0.91, 10.0, 14.4, 0.11, 0.11, 0.38),
        "maxSteerLowDeg": 31.0,
        "steerWheelRatio": 14.4,
        "steerRateDegS": 600.0,
        "steerReturnDegS": 880.0,
        "steerAssistDefault": 0.32,
        "understeerGrad": 0.0014,
    },
    "VPPANOZGT": {
        "name": "1998 Panoz Esperante GTR-1",
        "csvName": "Panoz GT",
        "identityConfidence": "confirmed (ui.ar PANOZGT.INFO + BMS)",
        "notes": "Front-mid-engine 6.0L Roush/Elan V8 GT1 homologation spec (1150 kg, 600 hp, 700 Nm, downforce aero).",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 0,
        "mass": 1150.0,
        "lengthM": 4.70,
        "widthM": 1.99,
        "wheelbase": 2.687,
        "frontWeightFrac": 0.46,
        "trackFront": 1.595,
        "trackRear": 1.554,
        "cgHeight": 0.36,
        "wheelRadiusFront": 0.330,
        "wheelRadiusRear": 0.340,
        "frontSpring": 110000.0,
        "rearSpring": 120000.0,
        "frontDamp": 7800.0,
        "rearDamp": 8400.0,
        "rollStiffFrontFrac": 0.50,
        "yawInertiaFactor": 0.86,
        "idleRpm": 1100.0,
        "peakTorqueNm": 700.0,
        "peakTorqueRpm": 5500.0,
        "peakPowerKw": 447.0,  # ~600 hp
        "redlineRpm": 7800.0,
        "torqueShape": [0.42, 0.66, 0.80, 0.89, 0.96, 1.00, 0.99, 0.92, 0.78],
        "engineInertia": 0.14,
        "engineBrakeNm": 88.0,
        "drivetrainEff": 0.90,
        "reverseRatio": 2.85,
        "fwdGears": [2.65, 1.90, 1.45, 1.15, 0.94, 0.78],
        "finalDrive": 3.44,
        "upshiftRpm": 7550.0,
        "downshiftRpm": 3200.0,
        "clutchEngageRpm": 2400.0,
        "shiftTimeSec": 0.13,
        "maxBrakeDecelG": 1.38,
        "brakeBiasFront": 0.60,
        "handbrakeTorqueRearNm": 3200.0,
        "absSlipTarget": 0.11,
        "cdA": 0.62,
        "clAFront": 0.42,
        "clARear": 0.68,
        "crr": 0.011,
        "frontTyre": (1.28, 1.08, 11.2, 15.8, 0.14, 0.11, 0.32),
        "rearTyre": (1.35, 1.14, 12.2, 16.5, 0.14, 0.11, 0.32),
        "maxSteerLowDeg": 29.0,
        "steerWheelRatio": 13.0,
        "steerRateDegS": 640.0,
        "steerReturnDegS": 920.0,
        "steerAssistDefault": 0.30,
        "understeerGrad": 0.0010,
    },
    "VPSEMI": {
        "name": "1998 Freightliner Century Class",
        "csvName": "Freightliner",
        "identityConfidence": "confirmed (ui.ar SEMI.INFO + BMS wb=5.29 m)",
        "notes": "Moderately loaded rig (16800 kg; bobtail ~7800 kg, full 36t GCW) so 0-100 km/h sits in 25-35 s. Series 60 470 hp, FMVSS-121 ABS.",
        "drivetrain": "RWD",
        "hasAbs": 1,
        "autoDefault": 1,
        "mass": 16800.0,
        "lengthM": 8.40,
        "widthM": 2.59,
        "wheelbase": 5.29,
        "frontWeightFrac": 0.40,
        "trackFront": 2.02,
        "trackRear": 1.86,
        "cgHeight": 1.45,
        "wheelRadiusFront": 0.505,
        "wheelRadiusRear": 0.505,
        "frontSpring": 220000.0,
        "rearSpring": 380000.0,
        "frontDamp": 24000.0,
        "rearDamp": 36000.0,
        "rollStiffFrontFrac": 0.44,
        "yawInertiaFactor": 0.96,
        "idleRpm": 600.0,
        "peakTorqueNm": 2100.0,
        "peakTorqueRpm": 1200.0,
        "peakPowerKw": 350.0,  # ~470 hp
        "redlineRpm": 2100.0,
        "torqueShape": [0.44, 0.76, 0.94, 0.99, 1.00, 0.99, 0.96, 0.90, 0.76],
        "engineInertia": 1.65,
        "engineBrakeNm": 380.0,
        "drivetrainEff": 0.87,
        "reverseRatio": 6.40,
        "fwdGears": [5.80, 3.60, 2.35, 1.55, 1.05, 0.74],
        "finalDrive": 4.10,
        "upshiftRpm": 2020.0,
        "downshiftRpm": 1000.0,
        "clutchEngageRpm": 900.0,
        "shiftTimeSec": 0.40,
        "maxBrakeDecelG": 0.58,
        "brakeBiasFront": 0.42,
        "handbrakeTorqueRearNm": 72000.0,
        "absSlipTarget": 0.14,
        "cdA": 4.60,
        "clAFront": 0.0,
        "clARear": 0.0,
        "crr": 0.0075,
        "frontTyre": (0.74, 0.60, 6.0, 9.2, 0.20, 0.08, 0.85),
        "rearTyre": (0.76, 0.62, 6.6, 9.8, 0.20, 0.08, 0.85),
        "maxSteerLowDeg": 44.0,
        "steerWheelRatio": 22.0,
        "steerRateDegS": 430.0,
        "steerReturnDegS": 660.0,
        "steerAssistDefault": 0.22,
        "understeerGrad": 0.0028,
    },
}


def build_spec(car_id: str, raw: dict, stock: dict | None, csv_row: dict | None, bms: dict | None, extras: dict | None) -> dict:
    mass = raw["mass"]
    wb = raw["wheelbase"]
    fw = raw["frontWeightFrac"]
    a = wb * (1.0 - fw)
    b = wb * fw
    iz = mass * (raw["lengthM"] ** 2 + raw["widthM"] ** 2) / 12.0 * raw["yawInertiaFactor"]

    norm_curve, achieved_tq, achieved_kw = make_torque_curve(
        raw["redlineRpm"], raw["peakTorqueNm"], raw["peakPowerKw"], raw["torqueShape"]
    )

    f_load_ref = 0.5 * mass * G * fw
    r_load_ref = 0.5 * mass * G * (1.0 - fw)
    ft = raw["frontTyre"]
    rt = raw["rearTyre"]
    front_tyre = make_tyre(ft[0], ft[1], ft[2], ft[3], ft[4], 2.0 * f_load_ref, ft[5], ft[6])
    rear_tyre = make_tyre(rt[0], rt[1], rt[2], rt[3], rt[4], 2.0 * r_load_ref, rt[5], rt[6])

    total_brake_force = mass * G * raw["maxBrakeDecelG"]
    max_brake_tq_f = total_brake_force * raw["brakeBiasFront"] * raw["wheelRadiusFront"]
    max_brake_tq_r = total_brake_force * (1.0 - raw["brakeBiasFront"]) * raw["wheelRadiusRear"]

    max_steer_low_rad = math.radians(raw["maxSteerLowDeg"])
    mu_avg = 0.5 * (ft[0] + rt[0])
    lat_accel_cap = min(1.30 * mu_avg * G, 15.0)
    gear_ratios = make_gear_array(raw["reverseRatio"], raw["fwdGears"])

    return {
        "id": car_id,
        "name": raw["name"],
        "drivetrain": DRIVETRAIN_ID[raw["drivetrain"]],
        "drivetrainName": raw["drivetrain"],
        "numFwdGears": len(raw["fwdGears"]),
        "hasAbs": int(raw["hasAbs"]),
        "autoDefault": int(raw["autoDefault"]),
        "mass": round(mass, 1),
        "yawInertia": round(iz, 1),
        "wheelbase": round(wb, 4),
        "cgToFront": round(a, 4),
        "cgToRear": round(b, 4),
        "cgHeight": round(raw["cgHeight"], 4),
        "trackFront": round(raw["trackFront"], 4),
        "trackRear": round(raw["trackRear"], 4),
        "frontWeightFrac": round(fw, 4),
        "wheelRadiusFront": round(raw["wheelRadiusFront"], 4),
        "wheelRadiusRear": round(raw["wheelRadiusRear"], 4),
        "frontSpring": round(raw["frontSpring"], 1),
        "rearSpring": round(raw["rearSpring"], 1),
        "frontDamp": round(raw["frontDamp"], 1),
        "rearDamp": round(raw["rearDamp"], 1),
        "rollStiffFrontFrac": round(raw["rollStiffFrontFrac"], 4),
        "idleRpm": round(raw["idleRpm"], 1),
        "peakTorqueNm": round(achieved_tq, 2),
        "peakTorqueRpm": round(raw["peakTorqueRpm"], 1),
        "peakPowerKw": round(achieved_kw, 2),
        "redlineRpm": round(raw["redlineRpm"], 1),
        "torqueCurve": norm_curve,
        "engineInertia": round(raw["engineInertia"], 4),
        "engineBrakeNm": round(raw["engineBrakeNm"], 2),
        "drivetrainEff": round(raw["drivetrainEff"], 4),
        "gearRatios": gear_ratios,
        "finalDrive": round(raw["finalDrive"], 4),
        "upshiftRpm": round(raw["upshiftRpm"], 1),
        "downshiftRpm": round(raw["downshiftRpm"], 1),
        "clutchEngageRpm": round(raw["clutchEngageRpm"], 1),
        "shiftTimeSec": round(raw["shiftTimeSec"], 3),
        "maxBrakeDecelG": round(raw["maxBrakeDecelG"], 3),
        "brakeBiasFront": round(raw["brakeBiasFront"], 3),
        "maxBrakeTorqueFrontNm": round(max_brake_tq_f, 1),
        "maxBrakeTorqueRearNm": round(max_brake_tq_r, 1),
        "handbrakeTorqueRearNm": round(raw["handbrakeTorqueRearNm"], 1),
        "absSlipTarget": round(raw["absSlipTarget"], 3),
        "cdA": round(raw["cdA"], 4),
        "clAFront": round(raw["clAFront"], 4),
        "clARear": round(raw["clARear"], 4),
        "crr": round(raw["crr"], 5),
        "frontTyre": front_tyre,
        "rearTyre": rear_tyre,
        "maxSteerLowRad": round(max_steer_low_rad, 5),
        "steerWheelRatio": round(raw["steerWheelRatio"], 3),
        "steerRateRadS": round(math.radians(raw["steerRateDegS"]), 4),
        "steerReturnRadS": round(math.radians(raw["steerReturnDegS"]), 4),
        "steerLatAccelCap": round(lat_accel_cap, 3),
        "steerAssistDefault": round(raw["steerAssistDefault"], 3),
        "understeerGrad": round(raw["understeerGrad"], 5),
        "provenance": {
            "identityConfidence": raw["identityConfidence"],
            "notes": raw["notes"],
            "bms": bms,
            "vehiclestatsCsv": csv_row,
            "stockMmCarSim": stock,
            "stockExtras": extras,
        },
    }


def fmt_f(v: float) -> str:
    s = f"{float(v):.6g}"
    if "." not in s and "e" not in s and "E" not in s:
        s += ".0"
    return s + "f"


def emit_header(specs: list[dict]) -> str:
    lines = [
        "/* Auto-generated by carpack.py — do not edit by hand. */",
        "#ifndef CARSPECS_H",
        "#define CARSPECS_H",
        "",
        "/* Include vehicle.h before carspecs.h so VehicleSpec is declared. */",
        "#define VEH_CAR_COUNT " + str(len(specs)),
        "",
        "enum {",
    ]
    for i, sp in enumerate(specs):
        lines.append(f"  VEH_CAR_{sp['id']} = {i},")
    lines += [
        "};",
        "",
        "static const VehicleSpec kCarSpecs[VEH_CAR_COUNT] = {",
    ]
    for sp in specs:
        tc = ", ".join(fmt_f(x) for x in sp["torqueCurve"])
        gr = ", ".join(fmt_f(x) for x in sp["gearRatios"])
        ft = sp["frontTyre"]
        rt = sp["rearTyre"]
        lines += [
            f"  {{ /* {sp['id']} — {sp['name']} */",
            f'    "{sp["id"]}", "{sp["name"]}",',
            f"    {sp['drivetrain']}, {sp['numFwdGears']}, {sp['hasAbs']}, {sp['autoDefault']},",
            f"    {fmt_f(sp['mass'])}, {fmt_f(sp['yawInertia'])},",
            f"    {fmt_f(sp['wheelbase'])}, {fmt_f(sp['cgToFront'])}, {fmt_f(sp['cgToRear'])}, {fmt_f(sp['cgHeight'])},",
            f"    {fmt_f(sp['trackFront'])}, {fmt_f(sp['trackRear'])}, {fmt_f(sp['frontWeightFrac'])},",
            f"    {fmt_f(sp['wheelRadiusFront'])}, {fmt_f(sp['wheelRadiusRear'])},",
            f"    {fmt_f(sp['frontSpring'])}, {fmt_f(sp['rearSpring'])},",
            f"    {fmt_f(sp['frontDamp'])}, {fmt_f(sp['rearDamp'])}, {fmt_f(sp['rollStiffFrontFrac'])},",
            f"    {fmt_f(sp['idleRpm'])}, {fmt_f(sp['peakTorqueNm'])}, {fmt_f(sp['peakTorqueRpm'])},",
            f"    {fmt_f(sp['peakPowerKw'])}, {fmt_f(sp['redlineRpm'])},",
            f"    {{ {tc} }},",
            f"    {fmt_f(sp['engineInertia'])}, {fmt_f(sp['engineBrakeNm'])}, {fmt_f(sp['drivetrainEff'])},",
            f"    {{ {gr} }},",
            f"    {fmt_f(sp['finalDrive'])}, {fmt_f(sp['upshiftRpm'])}, {fmt_f(sp['downshiftRpm'])},",
            f"    {fmt_f(sp['clutchEngageRpm'])}, {fmt_f(sp['shiftTimeSec'])},",
            f"    {fmt_f(sp['maxBrakeDecelG'])}, {fmt_f(sp['brakeBiasFront'])},",
            f"    {fmt_f(sp['maxBrakeTorqueFrontNm'])}, {fmt_f(sp['maxBrakeTorqueRearNm'])},",
            f"    {fmt_f(sp['handbrakeTorqueRearNm'])}, {fmt_f(sp['absSlipTarget'])},",
            f"    {fmt_f(sp['cdA'])}, {fmt_f(sp['clAFront'])}, {fmt_f(sp['clARear'])}, {fmt_f(sp['crr'])},",
            f"    {{ {fmt_f(ft['muPeak'])}, {fmt_f(ft['muSlide'])}, {fmt_f(ft['latB'])}, {fmt_f(ft['longB'])}, "
            f"{fmt_f(ft['shapeC'])}, {fmt_f(ft['curvatureE'])}, {fmt_f(ft['loadRefN'])}, "
            f"{fmt_f(ft['loadSens'])}, {fmt_f(ft['relaxLenM'])} }},",
            f"    {{ {fmt_f(rt['muPeak'])}, {fmt_f(rt['muSlide'])}, {fmt_f(rt['latB'])}, {fmt_f(rt['longB'])}, "
            f"{fmt_f(rt['shapeC'])}, {fmt_f(rt['curvatureE'])}, {fmt_f(rt['loadRefN'])}, "
            f"{fmt_f(rt['loadSens'])}, {fmt_f(rt['relaxLenM'])} }},",
            f"    {fmt_f(sp['maxSteerLowRad'])}, {fmt_f(sp['steerWheelRatio'])},",
            f"    {fmt_f(sp['steerRateRadS'])}, {fmt_f(sp['steerReturnRadS'])},",
            f"    {fmt_f(sp['steerLatAccelCap'])}, {fmt_f(sp['steerAssistDefault'])}, {fmt_f(sp['understeerGrad'])}",
            "  },",
        ]
    lines += [
        "};",
        "",
        "static const VehicleSpec *vehFindSpec(const char *id) {",
        "  if (!id) return 0;",
        "  for (int i = 0; i < VEH_CAR_COUNT; i++) {",
        "    const char *a = kCarSpecs[i].id;",
        "    const char *b = id;",
        "    while (*a && *b) {",
        "      char ca = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;",
        "      char cb = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;",
        "      if (ca != cb) break;",
        "      a++; b++;",
        "    }",
        "    if (*a == 0 && *b == 0) return &kCarSpecs[i];",
        "  }",
        "  return 0;",
        "}",
        "",
        "#endif /* CARSPECS_H */",
        "",
    ]
    return "\n".join(lines)


def main() -> int:
    stock_all = {}
    if STOCK_JSON.is_file():
        stock_all = json.loads(STOCK_JSON.read_text(encoding="utf-8"))
    else:
        print(f"warning: {STOCK_JSON} missing; continuing without stock JSON", file=sys.stderr)

    core_data, core_entries = load_ares_entries(CORE_AR)
    csv_rows = load_vehiclestats(core_data, core_entries) if core_data else {}
    bms_geom = load_bms_geometry(core_data, core_entries) if core_data else {}
    extras_all = load_mmcarsim_extras(core_data, core_entries) if core_data else {}

    specs = []
    for car_id in PLAYER_CARS:
        raw = RAW_SPECS[car_id]
        csv_row = csv_rows.get(raw["csvName"]) if raw.get("csvName") else None
        specs.append(
            build_spec(
                car_id,
                raw,
                stock_all.get(car_id),
                csv_row,
                bms_geom.get(car_id),
                extras_all.get(car_id),
            )
        )

    OUT_H.parent.mkdir(parents=True, exist_ok=True)
    OUT_H.write_text(emit_header(specs), encoding="utf-8")
    payload = {
        "schemaVersion": 1,
        "airDensityKgM3": RHO_AIR,
        "gravityMS2": G,
        "torquePoints": TORQUE_PTS,
        "cars": specs,
    }
    OUT_JSON.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    print(f"Wrote {OUT_H} and {OUT_JSON} ({len(specs)} vehicles)")
    for sp in specs:
        hp = sp["peakPowerKw"] / 0.7457
        top_g = sp["gearRatios"][1 + sp["numFwdGears"]]
        r_r = sp["wheelRadiusRear"]
        v_top = (sp["redlineRpm"] * RPM_TO_RADS) / (top_g * sp["finalDrive"]) * r_r * 3.6
        print(
            f"  {sp['id']:12s} {sp['drivetrainName']:3s} {sp['mass']:7.0f}kg "
            f"{hp:5.0f}hp {sp['peakTorqueNm']:6.0f}Nm red={sp['redlineRpm']:5.0f} "
            f"wb={sp['wheelbase']:.2f}m gears={sp['numFwdGears']} v_red_top={v_top:5.0f}km/h"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
