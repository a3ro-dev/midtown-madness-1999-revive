#!/usr/bin/env python3
"""MCB - Midtown Madness Remix agent bridge.

The game DLL and this process share remix/agent.bin (256 bytes):
  game DLL -> telemetry (seqlock) and virtual gamepad polling
  mcb.py   -> virtual gamepad input (lease kept fresh by a heartbeat)

Usage:
  mcb.py state                       print one telemetry sample as JSON
  mcb.py serve [--port 9932]         HTTP JSON API + screenshot/tap/autopilot
  mcb.py mcp                         MCP stdio server (tools for LLM agents)
  mcb.py drive SECONDS [options]     run the autopilot for a while

Only the Python standard library is required.
"""
import argparse
import json
import math
import mmap
import os
import shutil
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def _default_agent_bin():
    env = os.environ.get("MCB_AGENT")
    if env:
        return Path(env)
    local = ROOT / "remix" / "agent.bin"
    live = Path.home() / "Games" / "MidtownMadness" / "remix" / "agent.bin"
    for cand in (local, live):
        try:
            if cand.exists() and cand.stat().st_size >= 8:
                with open(cand, "rb") as f:
                    if struct.unpack_from("<I", f.read(8), 4)[0] == 0x4D434231:
                        return cand
        except OSError:
            pass
    return live if live.parent.exists() else local


AGENT_BIN = _default_agent_bin()
AGENT_MAGIC = 0x4D434231  # "MCB1"
AGENT_SIZE = 256
D3_URL = os.environ.get("MMR_D3_URL", "http://127.0.0.1:9931/v1/systemone")

# 0 seq | 4 magic | 8 inputSeq | 12 flags | 16 axis[6] | 40 buttons | 44 pad
# 48 tick | 52 ready | 56 menu | 60 gear | 64 autoGear | 68 numGears
# 72..112 11 floats (speedRaw..handbrake) | 116 pos | 128 forward | 140 vel
# 152 cam | 164 yawRate | 168 dt | 172 clock | 176 pad[20]
FMT = struct.Struct("<IIII6iIIIIIiii" + "f" * 11 + "f" * 12 + "ff" + "i20I")
assert FMT.size == AGENT_SIZE

BUTTONS = {
    "a": 0, "south": 0, "b": 1, "east": 1, "x": 2, "west": 2, "y": 3, "north": 3,
    "back": 4, "view": 4, "select": 4, "guide": 5,
    "start": 6, "menu": 6, "l3": 7, "left_stick": 7, "r3": 8, "right_stick": 8,
    "lb": 9, "left_shoulder": 9, "rb": 10, "right_shoulder": 10,
    "dpad_up": 11, "dpad_down": 12, "dpad_left": 13, "dpad_right": 14,
}
TRIGGER_REST = -32768
TRIGGER_SPAN = 65535


def button_mask(buttons):
    """Accept a name, a list of names, or an int bitmask."""
    if buttons is None:
        return None
    if isinstance(buttons, int):
        return buttons & 0xFFFFFFFF
    if isinstance(buttons, str):
        buttons = [buttons]
    mask = 0
    for b in buttons:
        if isinstance(b, int):
            mask |= 1 << b
        elif isinstance(b, str):
            key = b.strip().lower()
            if key not in BUTTONS:
                raise KeyError(f"unknown button {b!r}; known: {sorted(BUTTONS)}")
            mask |= 1 << BUTTONS[key]
        else:
            raise TypeError(f"bad button {b!r}")
    return mask


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def axis_from_unit(value):
    """-1..1 -> SDL -32768..32767."""
    return int(round(clamp(value, -1.0, 1.0) * 32767))


def trigger_from_unit(value):
    """0..1 -> SDL trigger axis resting at -32768."""
    return int(round(TRIGGER_REST + clamp(value, 0.0, 1.0) * TRIGGER_SPAN))


class Bridge:
    """Shared-memory gamepad + telemetry client with lease heartbeat."""

    def __init__(self, path=None, heartbeat=True):
        self.path = Path(path) if path else AGENT_BIN
        self.path.parent.mkdir(parents=True, exist_ok=True)
        if not self.path.exists():
            with open(self.path, "wb") as f:
                f.write(b"\0" * AGENT_SIZE)
        self.fd = os.open(str(self.path), os.O_RDWR)
        self.mm = mmap.mmap(self.fd, AGENT_SIZE)
        self.lock = threading.RLock()
        self.axis = [0, 0, 0, 0, TRIGGER_REST, TRIGGER_REST]
        self.buttons = 0
        self.vpad = False
        self._owned = False  # True once this client asserted virtual-pad control
        self.inseq = struct.unpack_from("<I", self.mm, 8)[0]
        self._last_tick = None
        self._last_wall = 0.0
        self._stop = threading.Event()
        self._heart = None
        if heartbeat:
            self._heart = threading.Thread(target=self._heartbeat, daemon=True)
            self._heart.start()

    # -- input side ---------------------------------------------------------
    def _commit(self):
        flags = 1 if self.vpad else 0
        if self.vpad:
            self._owned = True
        struct.pack_into("<I6iI", self.mm, 12, flags, *self.axis,
                         self.buttons & 0xFFFFFFFF)
        self.inseq = (self.inseq + 1) & 0xFFFFFFFF
        struct.pack_into("<I", self.mm, 8, self.inseq)

    def _heartbeat(self):
        while not self._stop.wait(0.15):
            with self.lock:
                if self.vpad:
                    self._commit()

    def set(self, steer=None, throttle=None, brake=None, handbrake=None,
            buttons=None, lx=None, ly=None, rx=None, ry=None, lt=None, rt=None,
            vpad=True):
        """Apply controls. Unspecified controls keep their previous value."""
        with self.lock:
            if steer is not None:
                self.axis[0] = axis_from_unit(steer)
            if ly is not None:
                self.axis[1] = axis_from_unit(ly)
            if rx is not None:
                self.axis[2] = axis_from_unit(rx)
            if ry is not None:
                self.axis[3] = axis_from_unit(ry)
            if lx is not None:
                self.axis[0] = int(clamp(lx, -32768, 32767))
            if throttle is not None:
                self.axis[5] = trigger_from_unit(throttle)
            if brake is not None:
                self.axis[4] = trigger_from_unit(brake)
            if rt is not None:
                self.axis[5] = int(clamp(rt, -32768, 32767))
            if lt is not None:
                self.axis[4] = int(clamp(lt, -32768, 32767))
            if buttons is not None:
                self.buttons = button_mask(buttons)
            if handbrake is not None:
                # player0.cfg: handbrake is bound to the A button (JButton1)
                if handbrake:
                    self.buttons |= 1 << BUTTONS["a"]
                else:
                    self.buttons &= ~(1 << BUTTONS["a"])
            self.vpad = bool(vpad)
            self._commit()
        return self.state()

    def neutral(self):
        """Centre steering, release pedals, clear handbrake; keep other buttons."""
        with self.lock:
            self.axis[0] = 0
            self.axis[1] = 0
            self.axis[2] = 0
            self.axis[3] = 0
            self.axis[4] = TRIGGER_REST
            self.axis[5] = TRIGGER_REST
            self.buttons &= ~1  # A = handbrake
            self._commit()
        return self.state()

    def press(self, buttons):
        with self.lock:
            self.buttons |= button_mask(buttons)
            self.vpad = True
            self._commit()

    def unpress(self, buttons):
        with self.lock:
            self.buttons &= ~button_mask(buttons)
            self.vpad = True
            self._commit()

    def tap(self, button, hold_ms=90):
        mask = button_mask(button)
        with self.lock:
            if mask == 0:
                raise ValueError("tap needs a button")
            self.buttons |= mask
            self.vpad = True
            self._commit()
            time.sleep(max(0.01, hold_ms / 1000.0))
            self.buttons &= ~mask
            self._commit()
        return self.state()

    def release(self):
        """Hand control back to the physical gamepad."""
        with self.lock:
            self.vpad = False
            self.axis = [0, 0, 0, 0, TRIGGER_REST, TRIGGER_REST]
            self.buttons = 0
            self._commit()
        return self.state()

    def close(self):
        self._stop.set()
        # Read-only observers (e.g. `mcb.py state`) never touched the pad and
        # must not write flags=0/inputSeq on exit, which would drop a live lease.
        if self._owned:
            try:
                self.release()
            except Exception:
                pass
        try:
            self.mm.close()
            os.close(self.fd)
        except Exception:
            pass

    # -- telemetry side -----------------------------------------------------
    def state(self):
        with self.lock:
            s1 = struct.unpack_from("<I", self.mm, 0)[0]
            vals = None
            for _ in range(64):
                if s1 & 1:
                    time.sleep(0.0003)
                    s1 = struct.unpack_from("<I", self.mm, 0)[0]
                    continue
                vals = FMT.unpack_from(self.mm, 0)
                s2 = vals[0]
                if s1 == s2:
                    break
                s1 = s2
            if vals is None:
                vals = FMT.unpack_from(self.mm, 0)
        (seq, magic, input_seq, flags, *rest) = vals
        axis = list(rest[0:6])
        (buttons, _reserved0, tick, ready, menu, gear, auto_gear, num_gears,
         speed_raw, speed_kmh, rpm, redline, damage, max_damage, mass,
         steering, throttle, brakes, handbrake,
         px, py, pz, fx, fy, fz, vx, vy, vz, cx, cy, cz,
         yaw_rate, dt, clock) = rest[6:40]
        wall = time.monotonic()
        if tick != self._last_tick:
            self._last_tick = tick
            self._last_wall = wall
            age_ms = 0.0
        else:
            age_ms = (wall - self._last_wall) * 1000.0
        flen = math.sqrt(fx * fx + fy * fy + fz * fz) or 1.0
        nfx, nfy, nfz = fx / flen, fy / flen, fz / flen
        # right vector = cross(forward, up) with up = (0, 1, 0); +X when facing -Z
        rx_, rz_ = -nfz, nfx
        forward_speed = vx * nfx + vy * nfy + vz * nfz
        lateral_speed = vx * rx_ + vz * rz_
        heading_deg = math.degrees(math.atan2(nfx, nfz))
        return {
            "magic_ok": magic == AGENT_MAGIC,
            "ready": bool(ready),
            "menu": bool(menu),
            "in_race": bool(ready) and not menu,
            "tick": tick,
            "age_ms": round(age_ms, 1),
            "gear": gear,
            "auto_gear": bool(auto_gear),
            "num_gears": num_gears,
            "speed_ms": round(speed_raw, 3),
            "speed_kmh": round(speed_kmh, 2),
            "speed_mph": round(speed_kmh * 0.621371, 2),
            "rpm": round(rpm, 1),
            "redline": round(redline, 1),
            "damage": round(damage, 3),
            "max_damage": round(max_damage, 3),
            "damage_pct": round(damage / max_damage * 100.0, 2) if max_damage > 0 else 0.0,
            "mass": round(mass, 2),
            "steering": round(steering, 4),
            "throttle": round(throttle, 4),
            "brakes": round(brakes, 4),
            "handbrake": round(handbrake, 4),
            "pos": [round(px, 3), round(py, 3), round(pz, 3)],
            "forward": [round(fx, 4), round(fy, 4), round(fz, 4)],
            "vel": [round(vx, 3), round(vy, 3), round(vz, 3)],
            "cam": [round(cx, 3), round(cy, 3), round(cz, 3)],
            "yaw_rate": round(yaw_rate, 4),
            "forward_speed": round(forward_speed, 3),
            "lateral_speed": round(lateral_speed, 3),
            "heading_deg": round(heading_deg, 2),
            "dt_ms": round(dt, 2),
            "clock_ms": clock,
            "sim_seq": seq,
            "vpad_sent": bool(flags & 1),
            "input_seq": input_seq,
        }


# ---------------------------------------------------------------------------
# D3 decision model client (llama.cpp /v1/systemone)
# ---------------------------------------------------------------------------
class D3Client:
    def __init__(self, url=D3_URL, timeout=8.0):
        self.url = url
        self.timeout = timeout

    def systemone(self, state, questions):
        body = json.dumps({"state": state, "questions": questions}).encode()
        req = urllib.request.Request(self.url, data=body,
                                     headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=self.timeout) as r:
            return json.loads(r.read().decode())

    def drive_decision(self, state, aggression=2):
        """Ask the D3 edge decision model for driving guidance."""
        qs = {
            "action": {
                "type": "choice",
                "instructions": "Pick the best driving action for the next 2 seconds in an urban street race.",
                "criteria": {
                    "stay": "keep current lane and speed",
                    "accelerate": "full throttle in lane",
                    "overtake_left": "steer left into the left lane and accelerate",
                    "overtake_right": "steer right into the right lane and accelerate",
                    "brake": "ease off and brake",
                },
            },
            "aggression_now": {
                "type": "score",
                "instructions": "How aggressive should the driver be right now?",
                "criteria": ["very cautious", "cautious", "balanced", "aggressive", "reckless"],
            },
        }
        ans = self.systemone(state, qs).get("answers", {})
        act = ans.get("action", {})
        # A cowering prior must not stop the demo car from driving off.
        # Positive steer turns left, so overtake_left is a positive bias.
        weights = {"stay": 0.0, "accelerate": 0.03, "overtake_left": 0.22,
                   "overtake_right": -0.22, "brake": 0.0}
        choice = act.get("choice", "stay")
        conf = float(act.get("confidence", 0.0))
        steer_bias = weights.get(choice, 0.0) * (0.5 + conf)
        return {
            "action": choice,
            "confidence": conf,
            "probabilities": act.get("probabilities", {}),
            "aggression": ans.get("aggression_now", {}).get("score"),
            "steer_bias": steer_bias,
            "throttle_scale": 0.55 if choice == "brake" else 1.0,
        }


# ---------------------------------------------------------------------------
# Autopilot: closed-loop speed + heading stabaliser for scripted agent play
# ---------------------------------------------------------------------------
class Autopilot(threading.Thread):
    def __init__(self, bridge, seconds=5.0, target_kmh=60.0, steer_bias=0.0,
                 yaw_gain=0.35, steer_gain=0.02, d3=None, d3_period=1.6,
                 shift_up="rb", shift_down="lb", use_shifts=True,
                 stop_on_stuck=True, on_sample=None, stop_event=None):
        super().__init__(daemon=True)
        self.b = bridge
        self.seconds = float(seconds)
        self.target_kmh = float(target_kmh)
        self.steer_bias = float(steer_bias)
        self.yaw_gain = float(yaw_gain)
        self.steer_gain = float(steer_gain)
        self.d3 = d3
        self.d3_period = float(d3_period)
        self.shift_up = shift_up
        self.shift_down = shift_down
        self.use_shifts = use_shifts
        self.stop_on_stuck = stop_on_stuck
        self.on_sample = on_sample
        self.external_stop = stop_event or threading.Event()
        self.result = {}
        self._last_shift = 0.0
        self._d3 = None
        self._d3_at = 0.0
        self._d3_busy = False

    def _d3_worker(self, snapshot, kw):
        try:
            self._d3 = self.d3.drive_decision(snapshot)
        except Exception as exc:  # pragma: no cover - network best effort
            self._d3 = {"error": str(exc)}
        self._d3_busy = False

    def run(self):
        b = self.b
        t0 = time.monotonic()
        samples = []
        max_kmh = 0.0
        stuck_since = None
        stuck = False
        last_tap = 0.0
        start_pos = None
        reason = "time"
        while time.monotonic() - t0 < self.seconds and not self.external_stop.is_set():
            st = b.state()
            if not st["in_race"]:
                reason = "not_in_race"
                time.sleep(0.05)
                continue
            if start_pos is None:
                start_pos = st["pos"]
            if st["age_ms"] > 600:
                time.sleep(0.02)
                continue
            now = time.monotonic()
            kmh = st["speed_kmh"]
            max_kmh = max(max_kmh, kmh)
            # --- D3 decision model in the background ---------------------
            d3_bias = 0.0
            d3_scale = 1.0
            if self.d3 is not None and not self._d3_busy and now - self._d3_at >= self.d3_period:
                self._d3_at = now
                self._d3_busy = True
                snapshot = {"speed_kmh": round(kmh, 1), "rpm": round(st["rpm"]), "gear": st["gear"],
                            "steering": round(st["steering"], 3), "yaw_rate": round(st["yaw_rate"], 3),
                            "damage_pct": st["damage_pct"], "lateral_speed": st["lateral_speed"]}
                threading.Thread(target=self._d3_worker, args=(snapshot, {}), daemon=True).start()
            if self._d3 and "error" not in self._d3:
                d3_bias = self._d3.get("steer_bias", 0.0) * 0.5
                d3_scale = self._d3.get("throttle_scale", 1.0)
            # --- speed controller ----------------------------------------
            target = self.target_kmh
            err = target - kmh
            if kmh > target + 4:
                throttle = 0.0
                brake = clamp((kmh - target) / 40.0, 0.05, 0.85)
            else:
                throttle = clamp(0.45 + err * 0.05, 0.0, 1.0) * d3_scale
                brake = 0.0
            # --- steering: heading hold + yaw damping + optional D3 bias --
            # Live signs: +steer turns left, yaw_rate<0 in a left turn, lateral_speed>0
            # when the velocity points right of the nose. Both terms damp rotation.
            steer = clamp(self.steer_bias + d3_bias + self.yaw_gain * st["yaw_rate"]
                          - self.steer_gain * st["lateral_speed"], -0.8, 0.8)
            # --- gearbox --------------------------------------------------
            if self.use_shifts and not st["auto_gear"] and now - last_tap > 0.45:
                up = st["redline"] * 0.90
                down = st["redline"] * 0.42
                if st["rpm"] > up and st["gear"] < st["num_gears"] - 1:
                    b.tap(self.shift_up, 70)
                    last_tap = now
                    self._last_shift = now
                elif st["rpm"] < down and st["gear"] > 2 and kmh > 10:
                    b.tap(self.shift_down, 70)
                    last_tap = now
                    self._last_shift = now
            b.set(steer=steer, throttle=throttle, brake=brake)
            # --- stuck detection -----------------------------------------
            if self.stop_on_stuck and throttle > 0.4 and kmh < 1.5:
                stuck_since = stuck_since or now
                if now - stuck_since > 2.5:
                    stuck = True
                    reason = "stuck"
                    break
            else:
                stuck_since = None
            samples.append((round(now - t0, 2), round(kmh, 1), round(steer, 3),
                            round(throttle, 2), st["gear"], round(st["rpm"])))
            if self.on_sample:
                self.on_sample(st)
            time.sleep(1 / 60.0)
        # stop: neutral pedals so the car coasts, keep vpad leased for a moment
        try:
            b.neutral()
        except Exception:
            pass
        end = b.state()
        self.result = {
            "seconds": round(time.monotonic() - t0, 2),
            "reason": reason,
            "stuck": stuck,
            "max_speed_kmh": round(max_kmh, 1),
            "end_speed_kmh": end["speed_kmh"],
            "start_pos": start_pos,
            "end_pos": end["pos"],
            "distance_m": round(math.dist(start_pos, end["pos"]), 2) if start_pos else 0.0,
            "end_gear": end["gear"],
            "end_damage_pct": end["damage_pct"],
            "d3": self._d3,
            "samples": samples[-6:],
        }
        return self.result


# ---------------------------------------------------------------------------
# Screenshot helper (X11 root window via ImageMagick import)
# ---------------------------------------------------------------------------
def screenshot(path=None, display=None):
    # Restrict captures to the game window. Never fall back to the desktop.
    name = path or f"shot-{time.time_ns()}.png"
    if not isinstance(name, str) or Path(name).name != name or not name.endswith(".png"):
        raise ValueError("expected a PNG filename without directories")
    out = ROOT / "shots" / name
    out.parent.mkdir(exist_ok=True)
    env = dict(os.environ)
    if display:
        env["DISPLAY"] = display
    ids = subprocess.check_output(
        ["xdotool", "search", "--onlyvisible", "--name", "^Midtown Madness!$"],
        text=True, env=env, timeout=5).splitlines()
    if len(ids) != 1 or not ids[0].isdigit():
        raise RuntimeError("expected one visible Midtown Madness window")
    png = subprocess.check_output(["import", "-window", ids[0], "png:-"],
                                  env=env, timeout=15)
    if not png.startswith(b"\x89PNG\r\n\x1a\n"):
        raise RuntimeError("capture failed")
    with out.open("xb") as f:
        f.write(png)
    return str(out)


# ---------------------------------------------------------------------------
# Operations shared by HTTP and MCP
# ---------------------------------------------------------------------------
class RemixOps:
    def __init__(self, bridge):
        self.b = bridge
        self._auto = None
        self._auto_lock = threading.Lock()

    def state(self):
        return self.b.state()

    def control(self, **kw):
        allowed = {"steer", "throttle", "brake", "handbrake", "buttons", "lx", "ly",
                   "rx", "ry", "lt", "rt", "vpad"}
        clean = {k: v for k, v in kw.items() if k in allowed and v is not None}
        return self.b.set(**clean)

    def tap(self, button, hold_ms=90):
        return self.b.tap(button, hold_ms)

    def release(self):
        return self.b.release()

    def autopilot(self, seconds=4.0, target_kmh=60.0, steer_bias=0.0, use_d3=False,
                  yaw_gain=0.35, steer_gain=0.02, shift_up="rb", shift_down="lb",
                  use_shifts=True, stop_on_stuck=True, **kw):
        d3 = D3Client() if use_d3 else None
        auto = Autopilot(self.b, seconds=seconds, target_kmh=target_kmh,
                         steer_bias=steer_bias, yaw_gain=yaw_gain, steer_gain=steer_gain,
                         d3=d3, shift_up=shift_up, shift_down=shift_down,
                         use_shifts=use_shifts, stop_on_stuck=stop_on_stuck,
                         stop_event=kw.get("stop_event"))
        auto.start()
        auto.join(timeout=float(seconds) + 5.0)
        return auto.result

    def autopilot_start(self, **kw):
        with self._auto_lock:
            if self._auto and self._auto.is_alive():
                raise RuntimeError("autopilot already running")
            d3 = D3Client() if kw.pop("use_d3", False) else None
            allowed = {"seconds", "target_kmh", "steer_bias", "yaw_gain", "steer_gain",
                       "d3_period", "shift_up", "shift_down", "use_shifts", "stop_on_stuck"}
            args = {k: v for k, v in kw.items() if k in allowed}
            self._auto = Autopilot(self.b, d3=d3, **args)
            self._auto.start()
            return {"started": True}

    def autopilot_stop(self):
        with self._auto_lock:
            if self._auto and self._auto.is_alive():
                self._auto.external_stop.set()
                self._auto.join(timeout=2.0)
                return {"stopped": True, "result": self._auto.result}
            return {"stopped": False}

    def screenshot(self, path=None):
        return {"path": screenshot(path)}


# ---------------------------------------------------------------------------
# HTTP server
# ---------------------------------------------------------------------------
def make_handler(ops):
    class Handler(BaseHTTPRequestHandler):
        server_version = "MCB/1.0"

        def log_message(self, fmt, *args):
            if os.environ.get("MCB_VERBOSE"):
                sys.stderr.write("mcb http: " + fmt % args + "\n")

        def _json(self, code, obj):
            data = json.dumps(obj).encode()
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def _body(self):
            n = int(self.headers.get("Content-Length") or 0)
            if n > 65536:
                raise ValueError("request too large")
            if n <= 0:
                return {}
            return json.loads(self.rfile.read(n).decode() or "{}")

        def do_GET(self):
            try:
                if self.path in ("/health", "/"):
                    st = ops.state()
                    self._json(200, {"ok": st["magic_ok"], "ready": st["ready"],
                                     "menu": st["menu"], "in_race": st["in_race"],
                                     "tick": st["tick"]})
                elif self.path.startswith("/state"):
                    self._json(200, ops.state())
                else:
                    self._json(404, {"error": "not found"})
            except Exception as exc:
                self._json(500, {"error": str(exc)})

        def do_POST(self):
            if self.headers.get("Origin") or self.headers.get_content_type() != "application/json":
                return self._json(403, {"error": "local JSON clients only"})
            try:
                body = self._body()
                path = self.path.split("?")[0]
                if path == "/control":
                    self._json(200, ops.control(**body))
                elif path == "/tap":
                    self._json(200, ops.tap(body.get("button", "a"), body.get("hold_ms", 90)))
                elif path == "/release":
                    self._json(200, ops.release())
                elif path == "/autopilot":
                    self._json(200, ops.autopilot(**body))
                elif path == "/autopilot/start":
                    self._json(200, ops.autopilot_start(**body))
                elif path == "/autopilot/stop":
                    self._json(200, ops.autopilot_stop())
                elif path == "/screenshot":
                    self._json(200, ops.screenshot(body.get("path")))
                else:
                    self._json(404, {"error": "not found"})
            except Exception as exc:
                self._json(400, {"error": str(exc)})

    return Handler


def serve(port=9932, host="127.0.0.1"):
    bridge = Bridge()
    ops = RemixOps(bridge)
    httpd = ThreadingHTTPServer((host, port), make_handler(ops))
    print(f"mcb: HTTP listening on http://{host}:{port} (agent.bin={bridge.path})", flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        bridge.close()


# ---------------------------------------------------------------------------
# MCP stdio server (newline-delimited JSON-RPC 2.0)
# ---------------------------------------------------------------------------
TOOLS = [
    {"name": "game_state",
     "description": "Read live telemetry from Midtown Madness Remix: menu/race state, speed, gear, rpm, damage, position, velocity, heading, steering, pedals and virtual-pad lease status.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "set_controls",
     "description": "Drive the car with the virtual gamepad. steer -1..1, throttle 0..1, brake 0..1, handbrake bool, buttons list of names (a,b,x,y,start,back,lb,rb,l3,r3,dpad_up,...). Controls persist (heartbeat keeps the lease) until changed or released.",
     "inputSchema": {"type": "object", "properties": {
         "steer": {"type": "number", "minimum": -1, "maximum": 1},
         "throttle": {"type": "number", "minimum": 0, "maximum": 1},
         "brake": {"type": "number", "minimum": 0, "maximum": 1},
         "handbrake": {"type": "boolean"},
         "buttons": {"type": "array", "items": {"type": "string"}},
     }}},
    {"name": "press_button",
     "description": "Press and release one gamepad button (e.g. a/start/b/dpad_up/dpad_down/dpad_left/dpad_right/back) to navigate menus or tap controls.",
     "inputSchema": {"type": "object", "properties": {
         "button": {"type": "string"},
         "hold_ms": {"type": "integer", "minimum": 20, "maximum": 2000, "default": 90}},
         "required": ["button"]}},
    {"name": "release_controls",
     "description": "Release the virtual gamepad lease so the physical controller is in control again.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "autopilot",
     "description": "Let the in-process autopilot drive for a few seconds (closed-loop throttle/brake, yaw-damped steering, automatic shifting, optional D3 decision-model guidance). Returns speed, distance and sample telemetry.",
     "inputSchema": {"type": "object", "properties": {
         "seconds": {"type": "number", "default": 4.0},
         "target_kmh": {"type": "number", "default": 60.0},
         "steer_bias": {"type": "number", "default": 0.0},
         "use_d3": {"type": "boolean", "default": False},
         "use_shifts": {"type": "boolean", "default": True},
         "shift_up": {"type": "string", "default": "rb"},
         "shift_down": {"type": "string", "default": "lb"}}}},
    {"name": "screenshot",
     "description": "Capture the X11 game window to a new PNG filename in shots/ and return its path.",
     "inputSchema": {"type": "object", "properties": {"path": {"type": "string"}}}},
]


def run_tool(ops, name, args):
    if name == "game_state":
        return ops.state()
    if name == "set_controls":
        return ops.control(**args)
    if name == "press_button":
        return ops.tap(args.get("button", "a"), int(args.get("hold_ms", 90)))
    if name == "release_controls":
        return ops.release()
    if name == "autopilot":
        return ops.autopilot(**args)
    if name == "screenshot":
        return ops.screenshot(args.get("path"))
    raise KeyError(f"unknown tool {name}")


def mcp_server():
    bridge = Bridge()
    ops = RemixOps(bridge)
    stdin = sys.stdin.buffer
    stdout = sys.stdout.buffer

    def reply(obj):
        stdout.write(json.dumps(obj, separators=(",", ":")).encode() + b"\n")
        stdout.flush()

    def handle(msg):
        mid = msg.get("id")
        method = msg.get("method", "")
        params = msg.get("params") or {}
        if mid is None:
            return None  # notification
        try:
            if method == "initialize":
                proto = params.get("protocolVersion") or "2025-06-18"
                return {"jsonrpc": "2.0", "id": mid, "result": {
                    "protocolVersion": proto,
                    "capabilities": {"tools": {"listChanged": False}},
                    "serverInfo": {"name": "midtown-madness-remix", "version": "1.0.0"},
                    "instructions": "Use game_state to inspect the race and set_controls / press_button / autopilot to play Midtown Madness Remix through the virtual gamepad."}}
            if method == "ping":
                return {"jsonrpc": "2.0", "id": mid, "result": {}}
            if method == "tools/list":
                return {"jsonrpc": "2.0", "id": mid, "result": {"tools": TOOLS}}
            if method == "resources/list":
                return {"jsonrpc": "2.0", "id": mid, "result": {"resources": []}}
            if method == "prompts/list":
                return {"jsonrpc": "2.0", "id": mid, "result": {"prompts": []}}
            if method == "tools/call":
                name = params.get("name")
                args = params.get("arguments") or {}
                try:
                    result = run_tool(ops, name, args)
                    text = json.dumps(result)
                    return {"jsonrpc": "2.0", "id": mid, "result": {
                        "content": [{"type": "text", "text": text}],
                        "structuredContent": result, "isError": False}}
                except Exception as exc:
                    return {"jsonrpc": "2.0", "id": mid, "result": {
                        "content": [{"type": "text", "text": f"error: {exc}"}],
                        "isError": True}}
            return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"method not found: {method}"}}
        except Exception as exc:
            return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32000, "message": str(exc)}}

    try:
        for raw in stdin:
            line = raw.strip()
            if not line:
                continue
            try:
                msg = json.loads(line.decode())
            except Exception as exc:
                reply({"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": str(exc)}})
                continue
            resp = handle(msg)
            if resp is not None:
                reply(resp)
    finally:
        bridge.close()


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
def main(argv=None):
    ap = argparse.ArgumentParser(description="Midtown Madness Remix agent bridge")
    sub = ap.add_subparsers(dest="cmd")
    sub.add_parser("state")
    p_serve = sub.add_parser("serve")
    p_serve.add_argument("--port", type=int, default=9932)
    p_serve.add_argument("--host", choices=["127.0.0.1"], default="127.0.0.1")
    sub.add_parser("mcp")
    p_auto = sub.add_parser("drive")
    p_auto.add_argument("seconds", type=float, nargs="?", default=4.0)
    p_auto.add_argument("--target", type=float, default=60.0)
    p_auto.add_argument("--bias", type=float, default=0.0)
    p_auto.add_argument("--d3", action="store_true")
    p_auto.add_argument("--shift-up", default="rb")
    p_auto.add_argument("--shift-down", default="lb")
    p_auto.add_argument("--no-shifts", action="store_true")
    args = ap.parse_args(argv)

    if args.cmd == "state":
        b = Bridge(heartbeat=False)
        print(json.dumps(b.state(), indent=1))
        return 0
    if args.cmd == "serve":
        serve(args.port, args.host)
        return 0
    if args.cmd == "mcp":
        mcp_server()
        return 0
    if args.cmd == "drive":
        b = Bridge()
        ops = RemixOps(b)
        try:
            res = ops.autopilot(seconds=args.seconds, target_kmh=args.target,
                                steer_bias=args.bias, use_d3=args.d3,
                                shift_up=args.shift_up, shift_down=args.shift_down,
                                use_shifts=not args.no_shifts)
            print(json.dumps(res, indent=1))
        finally:
            b.close()
        return 0
    ap.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
