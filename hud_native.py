"""Generate native 1999-meets-2026 Midtown Madness HUD textures & previews.

Outputs (OpenGL bottom-up RGBA uint8 arrays, matching build/guide.h format):
  build/native_guide.h    224 x 760        Menu right-margin legend
  build/native_hints.h    1020 x 42        Compact bottom control strip
  build/native_tips.h     680 x (52 * 24)  Contextual Driving Instructor bar (no orb)
  build/native_cluster.h  640 x 132        Native metallic telemetry cluster base

Previews (top-down PNGs for visual inspection):
  notes/hud_preview_guide.png
  notes/hud_preview_hints.png
  notes/hud_preview_tips_sheet.png
  notes/hud_preview_tips_active.png
  notes/hud_preview_cluster.png
  notes/hud_preview_cluster_active.png
  notes/hud_preview_ingame_composite.png
  notes/hud_preview_menu_composite.png

Pure Python stdlib + ImageMagick (`magick`). Zero Pillow/external deps.
"""

import os
import subprocess
import sys
import shutil

ROOT = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(ROOT, "build")
NOTES = os.path.join(ROOT, "notes")
SHOTS = os.path.expanduser("~/Games/MidtownMadness/shots")

FONT_COND = "/usr/share/fonts/gsfonts/NimbusSansNarrow-Bold.otf"
FONT_SANS = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
FONT_REG = "/usr/share/fonts/noto/NotoSans-Regular.ttf"
FONT_MONO = "/usr/share/fonts/Adwaita/AdwaitaMono-Bold.ttf"

if os.getenv("REMIX_FONT"):
    FONT_COND = FONT_SANS = FONT_REG = FONT_MONO = os.environ["REMIX_FONT"]
MAGICK = shutil.which("magick") or shutil.which("convert")
if not MAGICK:
    raise RuntimeError("Install ImageMagick before building the HUD")

# Palette sampled from native 1999 Midtown Madness dashboard & menu assets
# (state-a.png, menu-01.png, menu-00.png) — warm brushed gunmetal + amber/gold.
C_BG_TOP = "#1c1b18"
C_BG_BOT = "#100f0d"
C_BG_WELL = "#080807"
C_BEVEL_HI = "#5c5649"
C_BEVEL_MID = "#3e3a31"
C_BEVEL_LO = "#24211c"
C_OUTER_BLK = "#050504"
C_GOLD_LINE = "#9d8331"
C_AMBER_HI = "#ffce42"
C_AMBER = "#e8a820"
C_AMBER_DIM = "#8f6a1c"
C_TEXT = "#f0eee6"
C_MUTED = "#9c9789"
C_GREEN = "#3cd160"
C_GREEN_DIM = "#213325"
C_GREEN_BTN = "#7ad952"
C_RED = "#df3d34"
C_RED_BTN = "#f06257"
C_BLUE = "#4b91e8"
C_BLUE_BTN = "#62b1f6"
C_LAMP_OFF = "#2a2722"
C_SLOT_OFF = "#1f1d19"
C_STEEL_BLUE = "#5c7fd9"

GUIDE_W, GUIDE_H = 224, 760
HINTS_W, HINTS_H = 1020, 42
TIP_W, TIP_H = 680, 52
CLUSTER_W, CLUSTER_H = 640, 132

# Tip indices 0..9 match coach.h menu IDs; 10..23 are driving-school tips.
TIPS = [
    ("MENU GUIDE", "Use D-pad to move. A selects, B goes back."),
    ("MENU GUIDE", "Choose Single Player to set up your drive."),
    ("MENU GUIDE", "Adjust setting. Press B to return."),
    ("MENU GUIDE", "Balance engine, road and voice audio levels."),
    ("MENU GUIDE", "Use 1920x1080 for sharp dash and gauges."),
    ("MENU GUIDE", "Pick Joystick for analog steering and pedals."),
    ("MENU GUIDE", "Select a driver, then choose Select Race."),
    ("MENU GUIDE", "Try Cruise first. Pick Rain for wet streets."),
    ("MENU GUIDE", "Turn off Automatic for manual LB/RB shifts."),
    ("MENU GUIDE", "Inspect your car before taking the street."),
    # Driving instructor prompts (10..23)
    ("INSTRUCTOR", "Smooth throttle. Squeeze RT off the line."),
    ("INSTRUCTOR", "Shift up — tap RB before the redline."),
    ("INSTRUCTOR", "Reverse. Brake to a stop before shifting."),
    ("INSTRUCTOR", "Neutral. Tap RB to engage first gear."),
    ("INSTRUCTOR", "Threshold brake straight; ease off to turn."),
    ("INSTRUCTOR", "Wet road — brake early and steer smoothly."),
    ("INSTRUCTOR", "Build speed steadily. Keep stopping room."),
    ("INSTRUCTOR", "Stalled. Hold brake and shift to Neutral."),
    ("INSTRUCTOR", "Signal before turning or changing lanes."),
    ("INSTRUCTOR", "Handbrake on. Release A before moving."),
    ("INSTRUCTOR", "ABS active — hold steady pressure, steer."),
    ("INSTRUCTOR", "Low light — turn headlights on now."),
    ("INSTRUCTOR", "Tight lock — unwind steering smoothly."),
    ("INSTRUCTOR", "Damage rising. Ease off and brake earlier."),
]


def run_magick(args):
    subprocess.check_call([MAGICK] + args)


def magick_rgba(args, w, h, flip=True):
    tail = (["-flip"] if flip else []) + ["-depth", "8", "rgba:-"]
    raw = subprocess.check_output([MAGICK] + args + tail)
    expected = w * h * 4
    if len(raw) != expected:
        raise RuntimeError(f"Expected {expected} RGBA bytes, got {len(raw)}")
    return raw


def write_c_array(path, raw, header_comment):
    with open(path, "w", encoding="ascii") as f:
        f.write(f"/* {header_comment} */\n")
        for i in range(0, len(raw), 64):
            f.write(",".join(map(str, raw[i : i + 64])) + ",\n")


def brushed_panel_cmds(w, h, alpha=0.92, corner=5, gold_top=False):
    """Return ImageMagick drawing commands for a bevelled 1999 gunmetal panel."""
    a_hex = f"{int(round(alpha * 255)):02x}"
    # Base transparent canvas with vertical gunmetal gradient inside rounded rect
    cmds = [
        "-size", f"{w}x{h}",
        f"gradient:{C_BG_TOP}-{C_BG_BOT}",
        "-alpha", "set",
        "(",
        "-size", f"{w}x{h}", "xc:black",
        "-fill", "white",
        "-draw", f"roundrectangle 1,1 {w-2},{h-2} {corner},{corner}",
        "-alpha", "off",
        ")",
        "-compose", "CopyOpacity", "-composite",
        "-compose", "Over",
        "-channel", "A", "-evaluate", "Multiply", f"{alpha:.4f}", "+channel",
    ]
    # Separate light/dark lines so grain stays subtle and clean
    light_lines = [f"line 3,{y} {w-4},{y}" for y in range(4, h - 4, 6)]
    dark_lines = [f"line 3,{y} {w-4},{y}" for y in range(7, h - 4, 6)]
    if light_lines:
        cmds += ["-fill", "none", "-stroke", "rgba(255,250,235,0.032)",
                 "-strokewidth", "1", "-draw", " ".join(light_lines)]
    if dark_lines:
        cmds += ["-fill", "none", "-stroke", "rgba(0,0,0,0.08)",
                 "-strokewidth", "1", "-draw", " ".join(dark_lines)]
    # Outer dark border, top-left lit bevel, bottom-right recessed bevel
    cmds += [
        "-fill", "none", "-stroke", f"{C_OUTER_BLK}{a_hex}", "-strokewidth", "1",
        "-draw", f"roundrectangle 0.5,0.5 {w-1.5},{h-1.5} {corner},{corner}",
        "-stroke", C_BEVEL_HI, "-strokewidth", "1",
        "-draw", f"line {corner+1},1.5 {w-corner-2},1.5 line 1.5,{corner+1} 1.5,{h-corner-2}",
        "-stroke", C_BEVEL_LO, "-strokewidth", "1",
        "-draw", f"line {corner+1},{h-1.5} {w-corner-2},{h-1.5} line {w-1.5},{corner+1} {w-1.5},{h-corner-2}",
    ]
    if gold_top:
        cmds += [
            "-stroke", "none", "-fill", C_GOLD_LINE,
            "-draw", f"rectangle {corner+2},2 {w-corner-3},3",
            "-fill", C_AMBER_HI,
            "-draw", f"rectangle {corner+2},2 {min(corner+64, w-corner-3)},3",
        ]
    return cmds


def add_keycap_text(cmds, x, y, w, h, label, fg=C_TEXT, font=FONT_SANS, pts=12,
                    canvas_w=0, canvas_h=0, edge=C_BEVEL_MID, fill=C_BG_WELL):
    cmds += [
        "-stroke", edge, "-strokewidth", "1", "-fill", fill,
        "-draw", f"roundrectangle {x},{y} {x+w},{y+h} 3,3",
        "-stroke", "none", "-fill", "rgba(255,248,220,0.16)",
        "-draw", f"line {x+3},{y+1} {x+w-3},{y+1}",
        "-gravity", "Center", "-font", font, "-pointsize", str(pts), "-fill", fg,
        "-annotate", f"{(x + w/2) - canvas_w/2:+.1f}{(y + h/2) - canvas_h/2:+.1f}",
        label,
        "-gravity", "NorthWest",
    ]


def icon_turn_arrow(x, y, direction, color, scale=1.0):
    """Polygon draw string for left (-1) or right (+1) automotive turn arrow."""
    s = scale
    pts = [
        (-8 * s, 0),
        (-1 * s, -6.5 * s),
        (-1 * s, -2.8 * s),
        (7.5 * s, -2.8 * s),
        (7.5 * s, 2.8 * s),
        (-1 * s, 2.8 * s),
        (-1 * s, 6.5 * s),
    ]
    coords = " ".join(f"{x + px * (-direction):.1f},{y + py:.1f}" for px, py in pts)
    return ["-stroke", "none", "-fill", color, "-draw", f"polygon {coords}"]


def icon_headlight(x, y, color, high_beam=False):
    """ISO automotive headlight glyph centered at (x, y)."""
    cmds = [
        "-fill", "none", "-stroke", color, "-strokewidth", "1.6",
        "-draw", f"arc {x-4:.1f},{y-5.5:.1f} {x+8:.1f},{y+5.5:.1f} -90,90 line {x+1.5:.1f},{y-5.3:.1f} {x+1.5:.1f},{y+5.3:.1f}",
    ]
    if high_beam:
        cmds += ["-draw",
                 f"line {x-1.2:.1f},{y-4:.1f} {x-7.5:.1f},{y-4:.1f} "
                 f"line {x-1.2:.1f},{y:.1f} {x-7.5:.1f},{y:.1f} "
                 f"line {x-1.2:.1f},{y+4:.1f} {x-7.5:.1f},{y+4:.1f}"]
    else:
        cmds += ["-draw",
                 f"line {x-1.2:.1f},{y-3.5:.1f} {x-7.2:.1f},{y-1.5:.1f} "
                 f"line {x-1.2:.1f},{y:.1f} {x-7.2:.1f},{y+2:.1f} "
                 f"line {x-1.2:.1f},{y+3.5:.1f} {x-7.2:.1f},{y+5.5:.1f}"]
    return cmds


def icon_abs(x, y, color, canvas_w, canvas_h):
    cmds = [
        "-fill", "none", "-stroke", color, "-strokewidth", "1.2",
        "-draw", f"circle {x:.1f},{y:.1f} {x+7.5:.1f},{y:.1f} "
                 f"arc {x-9.5:.1f},{y-7.5:.1f} {x+9.5:.1f},{y+7.5:.1f} 140,220 "
                 f"arc {x-9.5:.1f},{y-7.5:.1f} {x+9.5:.1f},{y+7.5:.1f} -40,40",
        "-stroke", "none", "-gravity", "Center", "-font", FONT_COND, "-pointsize", "7",
        "-fill", color,
        "-annotate", f"{x - canvas_w/2:+.1f}{y - canvas_h/2 + 0.3:+.1f}", "ABS",
        "-gravity", "NorthWest",
    ]
    return cmds


def icon_handbrake(x, y, color, canvas_w, canvas_h):
    return [
        "-fill", "none", "-stroke", color, "-strokewidth", "1.2",
        "-draw", f"circle {x:.1f},{y:.1f} {x+6.8:.1f},{y:.1f} "
                 f"arc {x-9.0:.1f},{y-7.0:.1f} {x+9.0:.1f},{y+7.0:.1f} 140,220 "
                 f"arc {x-9.0:.1f},{y-7.0:.1f} {x+9.0:.1f},{y+7.0:.1f} -40,40",
        "-stroke", "none", "-gravity", "Center", "-font", FONT_COND, "-pointsize", "9",
        "-fill", color,
        "-annotate", f"{x - canvas_w/2 + 0.3:+.1f}{y - canvas_h/2 + 0.4:+.1f}", "P",
        "-gravity", "NorthWest",
    ]


def icon_shift_up(x, y, color):
    return [
        "-stroke", "none", "-fill", color,
        "-draw", f"polygon {x:.1f},{y-6.5:.1f} {x-6.2:.1f},{y+1.0:.1f} "
                 f"{x-2.6:.1f},{y+1.0:.1f} {x-2.6:.1f},{y+6.0:.1f} "
                 f"{x+2.6:.1f},{y+6.0:.1f} {x+2.6:.1f},{y+1.0:.1f} "
                 f"{x+6.2:.1f},{y+1.0:.1f}",
    ]


def icon_gear_badge(x, y, text, color, canvas_w, canvas_h, edge=C_BEVEL_MID):
    return [
        "-fill", "#0c0b09", "-stroke", edge, "-strokewidth", "1",
        "-draw", f"roundrectangle {x-7.5:.1f},{y-7.5:.1f} {x+7.5:.1f},{y+7.5:.1f} 2,2",
        "-stroke", "none", "-gravity", "Center", "-font", FONT_MONO, "-pointsize", "10",
        "-fill", color,
        "-annotate", f"{x - canvas_w/2:+.1f}{y - canvas_h/2 + 0.2:+.1f}", text,
        "-gravity", "NorthWest",
    ]


def build_guide():
    """224x760 native menu side legend (sits cleanly in the 4:3 right margin)."""
    cmds = brushed_panel_cmds(GUIDE_W, GUIDE_H, alpha=0.97, corner=4, gold_top=True)
    cmds += ["-gravity", "NorthWest", "-stroke", "none"]

    # Header bar
    cmds += [
        "-fill", C_BG_WELL, "-stroke", C_BEVEL_MID, "-strokewidth", "1",
        "-draw", f"roundrectangle 12,14 {GUIDE_W-12},54 3,3",
        "-stroke", "none",
        "-font", FONT_COND, "-pointsize", "11", "-fill", C_MUTED,
        "-annotate", "+22+19", "MIDTOWN MADNESS  ·  '99",
        "-font", FONT_COND, "-pointsize", "20", "-fill", C_AMBER_HI,
        "-annotate", "+22+31", "DRIVER CONTROLS",
    ]

    def section(title, y):
        cmds.extend([
            "-font", FONT_COND, "-pointsize", "13", "-fill", C_AMBER_HI,
            "-annotate", f"+14+{y}", title,
            "-fill", C_GOLD_LINE, "-stroke", "none",
            "-draw", f"rectangle 14,{y+18} {GUIDE_W-14},{y+19}",
        ])

    def row(y, key, label, fg=C_TEXT, kw=54):
        add_keycap_text(cmds, 14, y, kw, 21, key, fg=fg,
                        font=FONT_COND, pts=12, canvas_w=GUIDE_W, canvas_h=GUIDE_H)
        cmds.extend([
            "-font", FONT_SANS, "-pointsize", "13", "-fill", C_TEXT,
            "-annotate", f"+{14+kw+10}+{y+2}", label,
        ])

    # MENU section
    section("MENU", 68)
    row(96, "D-PAD", "Move", C_TEXT)
    row(124, "A", "Select", C_GREEN_BTN)
    row(152, "B", "Back", C_RED_BTN)

    # DRIVE section
    section("DRIVE", 190)
    drive_rows = [
        ("RT", "Throttle", C_TEXT),
        ("LT", "Brake / ABS", C_TEXT),
        ("A", "Handbrake", C_GREEN_BTN),
        ("B", "Look back", C_RED_BTN),
        ("X", "Horn", C_BLUE_BTN),
        ("Y", "Camera", C_AMBER_HI),
        ("RB", "Shift up", C_TEXT),
        ("LB", "Shift down", C_TEXT),
        ("F8", "Cockpit view", C_AMBER),
    ]
    for i, (k, txt, fg) in enumerate(drive_rows):
        row(218 + i * 28, k, txt, fg)

    # SIGNALS & LIGHTS section
    section("SIGNALS & LIGHTS", 482)
    sig_rows = [
        ("D-L / R", "Turn signal", C_GREEN),
        ("D-DOWN", "Hazards", C_AMBER_HI),
        ("D-UP", "Headlights", C_BLUE),
    ]
    for i, (k, txt, fg) in enumerate(sig_rows):
        row(510 + i * 29, k, txt, fg, kw=60)

    # Gearbox note
    cmds += [
        "-fill", C_BG_WELL, "-stroke", C_BEVEL_LO, "-strokewidth", "1",
        "-draw", f"roundrectangle 12,608 {GUIDE_W-12},658 3,3",
        "-stroke", "none",
        "-font", FONT_COND, "-pointsize", "11", "-fill", C_AMBER,
        "-annotate", "+22+614", "MANUAL TRANSMISSION",
        "-font", FONT_REG, "-pointsize", "11", "-fill", C_MUTED,
        "-annotate", "+22+632", "Disable Automatic in Car menu",
    ]

    # Wheel-ready footer badge
    cmds += [
        "-fill", C_BG_WELL, "-stroke", C_GOLD_LINE, "-strokewidth", "1",
        "-draw", f"roundrectangle 12,670 {GUIDE_W-12},744 3,3",
        "-stroke", "none", "-fill", C_GREEN,
        "-draw", "circle 26,690 29,690",
        "-font", FONT_COND, "-pointsize", "14", "-fill", C_AMBER_HI,
        "-annotate", "+36+680", "WHEEL-READY",
        "-font", FONT_REG, "-pointsize", "11", "-fill", C_TEXT,
        "-annotate", "+22+701", "Linear stick, pedals & FFB",
        "-font", FONT_REG, "-pointsize", "10", "-fill", C_MUTED,
        "-annotate", "+22+719", "Analog axis calibration ready",
    ]

    run_magick(cmds + [os.path.join(NOTES, "hud_preview_guide.png")])
    raw = magick_rgba(cmds, GUIDE_W, GUIDE_H, flip=True)
    write_c_array(os.path.join(BUILD, "native_guide.h"), raw,
                  f"native_guide.h: {GUIDE_W}x{GUIDE_H} RGBA bottom-up")


def build_hints():
    """1020x42 translucent dark instrument bottom control strip."""
    items = [
        ("LS", "Steer", C_AMBER_HI, 30),
        ("RT", "Gas", C_AMBER_HI, 32),
        ("LT", "Brake", C_AMBER_HI, 32),
        ("A", "Handbrake", C_GREEN_BTN, 24),
        ("LB/RB", "Shift", C_TEXT, 48),
        ("D-L/R", "Signal", C_GREEN, 46),
        ("D-UP", "Lights", C_BLUE, 44),
        ("X", "Horn", C_BLUE_BTN, 24),
        ("Y", "Cam", C_AMBER_HI, 24),
    ]
    widths = []
    for k, name, fg, kw in items:
        out = subprocess.check_output([
            MAGICK, "-font", FONT_SANS, "-pointsize", "13",
            f"label:{name}", "-format", "%w", "info:"
        ]).decode().strip()
        widths.append((kw, int(out)))
    total_items_w = sum(kw + 7 + nw for kw, nw in widths)
    sep_gap = (HINTS_W - 28 - total_items_w) / (len(items) - 1)

    cmds = brushed_panel_cmds(HINTS_W, HINTS_H, alpha=0.84, corner=4, gold_top=False)
    cmds += [
        "-stroke", "none", "-fill", C_GOLD_LINE,
        "-draw", f"rectangle 8,1 {HINTS_W-8},2",
    ]
    cx = 14.0
    for idx, ((k, name, fg, kw), (_, nw)) in enumerate(zip(items, widths)):
        kx = int(round(cx))
        add_keycap_text(cmds, kx, 10, kw, 22, k, fg=fg,
                        font=FONT_COND, pts=12, canvas_w=HINTS_W, canvas_h=HINTS_H)
        cmds += [
            "-gravity", "NorthWest", "-font", FONT_SANS, "-pointsize", "13",
            "-fill", C_TEXT, "-annotate", f"+{kx+kw+7}+12", name,
        ]
        end = cx + kw + 7 + nw
        if idx < len(items) - 1:
            sx = int(round(end + sep_gap / 2.0))
            cmds += [
                "-stroke", C_BEVEL_MID, "-strokewidth", "1",
                "-draw", f"line {sx},10 {sx},{HINTS_H-10}",
                "-stroke", "none",
            ]
        cx = end + sep_gap

    run_magick(cmds + [os.path.join(NOTES, "hud_preview_hints.png")])
    raw = magick_rgba(cmds, HINTS_W, HINTS_H, flip=True)
    write_c_array(os.path.join(BUILD, "native_hints.h"), raw,
                  f"native_hints.h: {HINTS_W}x{HINTS_H} RGBA bottom-up")


def draw_tip_row_cmds(tag, text, active=False, menu_style=False):
    """Build a single 680x52 Driving Instructor status bar image."""
    cmds = brushed_panel_cmds(TIP_W, TIP_H, alpha=0.92, corner=4, gold_top=True)
    # Left recessed instrument lamp bay (replaces old cyan orb completely!)
    cmds += [
        "-fill", C_BG_WELL, "-stroke", C_BEVEL_MID, "-strokewidth", "1",
        "-draw", f"roundrectangle 10,8 158,{TIP_H-8} 3,3",
        "-stroke", "none",
    ]
    # Vertical machined divider separating lamp bay from prompt text
    cmds += [
        "-stroke", C_BEVEL_MID, "-strokewidth", "1",
        "-draw", f"line 167,8 167,{TIP_H-8}",
        "-stroke", "rgba(0,0,0,0.65)",
        "-draw", f"line 168,8 168,{TIP_H-8}",
        "-stroke", "none",
    ]
    if menu_style:
        # Subtle native Midtown gold chevron + key badge (NO orb!)
        cmds += [
            "-fill", C_AMBER_HI,
            "-draw", "polygon 24,18 36,26 24,34",
            "-fill", C_AMBER_DIM,
            "-draw", "polygon 38,20 46,26 38,32",
            "-gravity", "NorthWest",
            "-font", FONT_COND, "-pointsize", "13", "-fill", C_AMBER_HI,
            "-annotate", "+56+19", "MM '99 SIM",
        ]
    else:
        # 6 dimmed automotive telltale icons (effect_next.glsl lights them live!)
        cy = TIP_H / 2.0
        # Exact X centers: 24, 48, 72, 96, 120, 144 (GL y = 26)
        cmds += icon_turn_arrow(24, cy, -1, C_GREEN if active else C_LAMP_OFF, 0.95)
        cmds += icon_headlight(48, cy, C_BLUE if active else C_LAMP_OFF, high_beam=active)
        cmds += icon_abs(72, cy, C_AMBER if active else C_LAMP_OFF, TIP_W, TIP_H)
        cmds += icon_shift_up(96, cy, C_AMBER_HI if active else C_LAMP_OFF)
        cmds += icon_gear_badge(120, cy, "R" if active else "N",
                                C_RED if active else C_LAMP_OFF, TIP_W, TIP_H,
                                edge=C_RED if active else C_BEVEL_LO)
        cmds += icon_turn_arrow(144, cy, +1, C_LAMP_OFF, 0.95)

    # Upper micro-tag + concise driving-school instruction
    cmds += [
        "-gravity", "NorthWest",
        "-font", FONT_COND, "-pointsize", "10", "-fill", C_AMBER,
        "-annotate", "+178+7", tag,
        "-font", FONT_SANS, "-pointsize", "16", "-fill", C_TEXT,
        "-annotate", "+178+20", text,
    ]
    return cmds


def build_tips():
    """680x(52*24) RGBA texture stack, row i at GL y=[i*52 .. (i+1)*52-1]."""
    tmp_dir = os.path.join(BUILD, "_tips_tmp")
    os.makedirs(tmp_dir, exist_ok=True)
    # Check width of every tip string so nothing ever clips!
    for idx, (tag, text) in enumerate(TIPS):
        tw = int(subprocess.check_output([
            MAGICK, "-font", FONT_SANS, "-pointsize", "16",
            f"label:{text}", "-format", "%w", "info:"
        ]).decode().strip())
        if tw > 488:
            raise RuntimeError(f"Tip {idx} too wide ({tw}px > 488px): {text}")

    paths = []
    # Top-down order reversed so after -flip, index 0 sits at GL y=0..51
    for i in range(len(TIPS) - 1, -1, -1):
        tag, text = TIPS[i]
        out_p = os.path.join(tmp_dir, f"row_{i:02d}.png")
        run_magick(draw_tip_row_cmds(tag, text, active=False, menu_style=(i < 10)) + [out_p])
        paths.append(out_p)

    sheet_p = os.path.join(tmp_dir, "stack.png")
    run_magick(paths + ["-append", sheet_p])
    raw = magick_rgba([sheet_p], TIP_W, TIP_H * len(TIPS), flip=True)
    write_c_array(os.path.join(BUILD, "native_tips.h"), raw,
                  f"native_tips.h: {TIP_W}x{TIP_H*len(TIPS)} RGBA ({len(TIPS)} rows x {TIP_H}px) bottom-up")

    # Save readable preview sheet of key menu + driving tips (top-down order)
    sample_idx = [1, 7, 10, 11, 12, 14, 15, 17, 18, 20, 23]
    sample_paths = [os.path.join(tmp_dir, f"row_{i:02d}.png") for i in sample_idx]
    run_magick(
        ["-size", f"{TIP_W+20}x10", "xc:#2a2824"] +
        [x for p in sample_paths for x in (p, "-bordercolor", "#141311", "-border", "10x5")] +
        ["-append", os.path.join(NOTES, "hud_preview_tips_sheet.png")]
    )
    # Save active driving-lamp preview
    run_magick(
        draw_tip_row_cmds("INSTRUCTOR", TIPS[11][1], active=True, menu_style=False) +
        [os.path.join(NOTES, "hud_preview_tips_active.png")]
    )
    # Clean temp pngs
    for f in os.listdir(tmp_dir):
        os.remove(os.path.join(tmp_dir, f))
    os.rmdir(tmp_dir)


def cluster_cmds(active_demo=False):
    """Build 640x132 native metallic telemetry cluster housing (+ optional demo)."""
    cmds = brushed_panel_cmds(CLUSTER_W, CLUSTER_H, alpha=0.90, corner=6, gold_top=True)

    # Four recessed dark instrument wells (exact GL coordinates documented in notes)
    # Top-down y_top = 132 - y_gl
    wells = [
        (14, 14, 202, 118),   # Speed pod: 188x104
        (212, 14, 298, 118),  # Gear pod: 86x104
        (308, 14, 504, 118),  # RPM bar + telltale rail: 196x104
        (514, 14, 626, 118),  # Damage-zone car silhouette: 112x104
    ]
    for x0, y0, x1, y1 in wells:
        cmds += [
            "-fill", C_BG_WELL, "-stroke", C_BEVEL_MID, "-strokewidth", "1",
            "-draw", f"roundrectangle {x0},{y0} {x1},{y1} 4,4",
            "-stroke", "rgba(0,0,0,0.8)", "-fill", "none",
            "-draw", f"line {x0+4},{y0+1} {x1-4},{y0+1}",
        ]

    # Pod 1: Speed labels
    cmds += [
        "-stroke", "none", "-gravity", "NorthWest",
        "-font", FONT_COND, "-pointsize", "11", "-fill", C_AMBER,
        "-annotate", "+26+22", "SPEED",
        "-font", FONT_COND, "-pointsize", "12", "-fill", C_MUTED,
        "-annotate", "+150+70", "KM/H",
        "-font", FONT_COND, "-pointsize", "10", "-fill", C_MUTED,
        "-annotate", "+150+98", "MPH",
    ]
    if active_demo:
        cmds += [
            "-gravity", "NorthEast",
            "-font", FONT_MONO, "-pointsize", "46", "-fill", C_AMBER_HI,
            "-annotate", "+496+30", "142",
            "-font", FONT_MONO, "-pointsize", "16", "-fill", C_TEXT,
            "-annotate", "+496+90", "88",
            "-gravity", "NorthWest",
        ]

    # Pod 2: Gear labels
    cmds += [
        "-font", FONT_COND, "-pointsize", "11", "-fill", C_AMBER,
        "-annotate", "+224+22", "GEAR",
        "-fill", "#151412", "-stroke", C_BEVEL_LO, "-strokewidth", "1",
        "-draw", "roundrectangle 228,94 282,111 2,2",
        "-stroke", "none",
    ]
    if active_demo:
        cmds += [
            "-gravity", "Center",
            "-font", FONT_MONO, "-pointsize", "48", "-fill", C_AMBER_HI,
            "-annotate", f"{255 - CLUSTER_W/2:+.0f}{62 - CLUSTER_H/2:+.0f}", "4",
            "-font", FONT_COND, "-pointsize", "11", "-fill", C_TEXT,
            "-annotate", f"{255 - CLUSTER_W/2:+.0f}{102.5 - CLUSTER_H/2:+.0f}", "MAN",
            "-gravity", "NorthWest",
        ]

    # Pod 3: Telltale rail (y_top=30 -> gl_y=102) + 24-tick Midtown bar-graph tach
    ty = 32
    cmds += icon_turn_arrow(330, ty, -1, C_GREEN if active_demo else C_LAMP_OFF, 0.9)
    cmds += icon_headlight(366, ty, C_BLUE if active_demo else C_LAMP_OFF, high_beam=False)
    cmds += icon_abs(404, ty, C_AMBER if active_demo else C_LAMP_OFF, CLUSTER_W, CLUSTER_H)
    cmds += icon_handbrake(442, ty, C_LAMP_OFF, CLUSTER_W, CLUSTER_H)
    cmds += icon_turn_arrow(480, ty, +1, C_LAMP_OFF, 0.9)
    # Subtle separator under telltales
    cmds += [
        "-stroke", C_BEVEL_LO, "-strokewidth", "1",
        "-draw", "line 318,48 494,48",
        "-stroke", "none",
        "-font", FONT_COND, "-pointsize", "10", "-fill", C_AMBER,
        "-annotate", "+320+53", "TACH  ·  RPM ×1000",
    ]
    # 24 vertical tick bars (authentic Midtown steel-blue -> amber -> red!)
    for i in range(24):
        bx = 320 + i * 7.3
        bh = 10 + int(i * 0.72)
        by1 = 96
        by0 = by1 - bh
        if active_demo and i < 19:
            col = C_STEEL_BLUE if i < 14 else (C_AMBER_HI if i < 20 else C_RED)
        else:
            col = C_SLOT_OFF
        cmds += ["-fill", col, "-draw", f"rectangle {bx:.1f},{by0} {bx+4.8:.1f},{by1}"]
    for label, lx in [("0", 320), ("2", 361), ("4", 403), ("6", 445), ("8", 486)]:
        cmds += [
            "-font", FONT_COND, "-pointsize", "9", "-fill", C_MUTED,
            "-annotate", f"+{lx}+100", label,
        ]

    # Pod 4: Top-down 5-zone car damage silhouette (F / R / L / R / ENG)
    cmds += [
        "-font", FONT_COND, "-pointsize", "11", "-fill", C_AMBER,
        "-annotate", "+526+22", "CHASSIS",
    ]
    cx, cy = 570, 74
    z_f = C_AMBER if active_demo else "#2b2924"
    z_r = "#305836" if active_demo else "#2b2924"
    z_l = "#305836" if active_demo else "#2b2924"
    z_ri = C_RED if active_demo else "#2b2924"
    z_e = "#305836" if active_demo else "#2b2924"
    # Outer wireframe body + 5 distinct zones
    cmds += [
        # Front bumper / hood edge (F)
        "-fill", z_f, "-stroke", C_BEVEL_HI, "-strokewidth", "1",
        "-draw", f"roundrectangle {cx-16},{cy-34} {cx+16},{cy-23} 4,4",
        # Rear bumper / tail (R)
        "-fill", z_r,
        "-draw", f"roundrectangle {cx-16},{cy+23} {cx+16},{cy+34} 4,4",
        # Left flank (L)
        "-fill", z_l,
        "-draw", f"roundrectangle {cx-20},{cy-21} {cx-10},{cy+21} 2,2",
        # Right flank (R)
        "-fill", z_ri,
        "-draw", f"roundrectangle {cx+10},{cy-21} {cx+20},{cy+21} 2,2",
        # Center engine / cabin core (ENG)
        "-fill", z_e,
        "-draw", f"roundrectangle {cx-8},{cy-19} {cx+8},{cy+4} 2,2",
        # Rear deck glass silhouette
        "-fill", "#141311", "-stroke", C_BEVEL_MID,
        "-draw", f"roundrectangle {cx-8},{cy+6} {cx+8},{cy+21} 2,2",
        # Micro zone labels
        "-stroke", "none", "-gravity", "Center", "-font", FONT_COND, "-pointsize", "8",
        "-fill", C_TEXT,
        "-annotate", f"{cx - CLUSTER_W/2:+.0f}{cy - 28.5 - CLUSTER_H/2:+.0f}", "F",
        "-annotate", f"{cx - CLUSTER_W/2:+.0f}{cy + 28.5 - CLUSTER_H/2:+.0f}", "R",
        "-annotate", f"{cx - 28 - CLUSTER_W/2:+.0f}{cy - CLUSTER_H/2:+.0f}", "L",
        "-annotate", f"{cx + 28 - CLUSTER_W/2:+.0f}{cy - CLUSTER_H/2:+.0f}", "R",
        "-font", FONT_COND, "-pointsize", "7",
        "-annotate", f"{cx - CLUSTER_W/2:+.0f}{cy - 7.5 - CLUSTER_H/2:+.0f}", "ENG",
        "-gravity", "NorthWest",
    ]
    return cmds


def build_cluster():
    base_cmds = cluster_cmds(active_demo=False)
    run_magick(base_cmds + [os.path.join(NOTES, "hud_preview_cluster.png")])
    raw = magick_rgba(base_cmds, CLUSTER_W, CLUSTER_H, flip=True)
    write_c_array(os.path.join(BUILD, "native_cluster.h"), raw,
                  f"native_cluster.h: {CLUSTER_W}x{CLUSTER_H} RGBA bottom-up")
    run_magick(cluster_cmds(active_demo=True) +
               [os.path.join(NOTES, "hud_preview_cluster_active.png")])


def build_composites():
    """Composite previews onto real screenshots so we verify zero overlap & feel."""
    menu_shot = os.path.join(SHOTS, "menu-00.png")
    race_shot = os.path.join(SHOTS, "state-a.png")
    guide_png = os.path.join(NOTES, "hud_preview_guide.png")
    hints_png = os.path.join(NOTES, "hud_preview_hints.png")
    tip_act = os.path.join(NOTES, "hud_preview_tips_active.png")
    cluster_act = os.path.join(NOTES, "hud_preview_cluster_active.png")

    if os.path.exists(menu_shot):
        # Generate one crisp menu tip png for composite mockup
        tmp_mt = os.path.join(BUILD, "_menu_tip.png")
        run_magick(draw_tip_row_cmds(TIPS[1][0], TIPS[1][1], menu_style=True) + [tmp_mt])
        run_magick([
            menu_shot,
            # Mask out old right-side guide & old cyan orb box only in our preview
            "-fill", "black", "-draw", "rectangle 1680,100 1920,960",
            guide_png, "-geometry", "+1688+160", "-composite",
            tmp_mt, "-geometry", "+620+1018", "-composite",
            os.path.join(NOTES, "hud_preview_menu_composite.png"),
        ])
        os.remove(tmp_mt)

    if os.path.exists(race_shot):
        # In-race positions (OpenGL bottom-left -> ImageMagick top-left):
        # hints:   GL (450, 12)   -> top (450, 1026)   [hidden in cluster mode, shown lifted here]
        # cluster: GL (640, 62)   -> top (640, 886)    (sits cleanly above hints when stopped)
        # tips:    GL (18, 956)   -> top (18, 72)      (clears Check: 1/4 at y_top=42..53!)
        run_magick([
            race_shot,
            tip_act, "-geometry", "+18+72", "-composite",
            cluster_act, "-geometry", "+640+886", "-composite",
            hints_png, "-geometry", "+450+1026", "-composite",
            os.path.join(NOTES, "hud_preview_ingame_composite.png"),
        ])


def main():
    os.makedirs(BUILD, exist_ok=True)
    os.makedirs(NOTES, exist_ok=True)
    build_guide()
    build_hints()
    build_tips()
    build_cluster()
    build_composites()
    for name in ("native_guide.h", "native_hints.h", "native_tips.h", "native_cluster.h"):
        p = os.path.join(BUILD, name)
        print(f"wrote {p} ({os.path.getsize(p):,} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
