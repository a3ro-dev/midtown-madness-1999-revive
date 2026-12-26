"""Prompt pack exporter, local image-model probe, and procedural baseline generator.

Run with the project venv (uses stdlib + existing Pillow/NumPy):
  ./build/env/bin/python artgen.py --probe
  ./build/env/bin/python artgen.py --prompts art/out/prompts.json
  ./build/env/bin/python artgen.py --procedural --out-dir art/out/smoke_src

Local image generation services are probed read-only. This script does NOT modify
~/Games/MidtownMadness or start/restart any local service.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import urllib.error
import urllib.request
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import artpack
import unpack


# --------------------------------------------------------------------- probe
PROBES = (
    ("ollama", "http://127.0.0.1:11434/api/tags"),
    ("qenlo-memory", "http://127.0.0.1:7437/health"),
    ("systemone-d3", "http://127.0.0.1:9931/v1/models"),
    ("comfyui", "http://127.0.0.1:8188/system_stats"),
    ("a1111-forge", "http://127.0.0.1:7860/sdapi/v1/options"),
)


def probe_backends() -> dict:
    report: dict = {"services": {}, "python_packages": {}}
    for name, url in PROBES:
        try:
            with urllib.request.urlopen(url, timeout=1.5) as resp:
                body = resp.read(2048).decode("utf-8", errors="replace")
            report["services"][name] = {"reachable": True, "url": url, "snippet": body[:240]}
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            report["services"][name] = {"reachable": False, "url": url, "reason": str(exc)}
    for pkg in ("diffusers", "torch", "PIL", "numpy"):
        report["python_packages"][pkg] = importlib.util.find_spec(pkg) is not None
    report["local_image_gen_ready"] = bool(
        report["services"]["comfyui"]["reachable"]
        or report["services"]["a1111-forge"]["reachable"]
        or (report["python_packages"]["diffusers"] and report["python_packages"]["torch"])
    )
    return report


def export_prompts(out_path: Path) -> None:
    payload = {
        "style_bible": {
            "era": "Late-1990s / early-2000s Midtown Madness Chicago fused with 2026 material polish",
            "palette": {
                "sodium_amber": "#F5A623",
                "tungsten_core": "#FFE6B8",
                "lake_teal_slate": "#142842",
                "apricot_haze": "#E89A54",
                "asphalt": "#3A3F46",
                "limestone": "#9A9388",
                "ui_slate": "#101720",
                "ui_ink": "#E8ECF2",
                "signal_ruby": "#D93D36",
            },
            "rules": [
                "No trademarked brand logos, VW/Ford/Cubs/Wrigley marks, or watermarks.",
                "Supply upright PNG/JPG files; artpack.py applies flip_y and DDS/JPEG conversion.",
                "Avoid clipped #FFFFFF (target <= #E8ECF2) so ACES tonemap and bloom roll off cleanly.",
                "Chromakey targets (hud_speedo, cockpit_beetle_dash) require exact #000000 outside/windshield.",
            ],
        },
        "slots": [
            {
                "id": s.id,
                "priority": s.priority,
                "category": s.category,
                "width": s.width,
                "height": s.height,
                "tile": s.tile,
                "has_alpha": s.has_alpha,
                "chromakey": s.chromakey,
                "notes": s.notes,
                "targets": [
                    {
                        "archive": t.archive,
                        "path": t.path,
                        "width": t.width,
                        "height": t.height,
                        "format": t.fmt,
                        "flip_y": t.flip_y,
                        "mipmapped": t.mipmapped,
                        "night_mode": t.night_mode,
                    }
                    for t in s.targets
                ],
                "prompt": s.prompt,
                "negative_prompt": s.negative_prompt,
            }
            for s in artpack.SLOTS
        ],
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(payload, indent=2) + "\n")
    print(f"Exported {len(artpack.SLOTS)} slot prompts -> {out_path}")


# --------------------------------------------------------------- procedural
def _periodic_fbm(w: int, h: int, rng: np.random.Generator, sigmas=(42, 14, 5)) -> np.ndarray:
    fx = np.fft.fftfreq(w)[None, :]
    fy = np.fft.fftfreq(h)[:, None]
    f2 = fx * fx + fy * fy
    acc = np.zeros((h, w), dtype=np.float32)
    for i, s in enumerate(sigmas):
        a = rng.normal(size=(h, w))
        band = np.fft.ifft2(np.fft.fft2(a) * np.exp(-f2 * (s ** 2))).real
        band /= max(1e-6, float(band.std()))
        acc += band * (0.55 ** i)
    return acc / max(1e-6, float(acc.std()))


def _load_game_ref(archive: str, path: str, flip_y: bool) -> Image.Image:
    base = artpack.resolve_base_archive(archive, artpack.DEFAULT_GAME_ROOT / "game")
    data = base.read_bytes()
    for n, o, s in unpack.entries(data):
        if n == path:
            im = artpack.decode_any_asset(data[o:o + s])
            if flip_y:
                im = im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            return im
    raise FileNotFoundError(f"{archive}:{path}")


def _font(size: int) -> ImageFont.ImageFont:
    for c in (
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
    ):
        if Path(c).exists():
            return ImageFont.truetype(c, size)
    return ImageFont.load_default()


def gen_sky(w: int, h: int, night: bool, seed: int) -> Image.Image:
    rng = np.random.default_rng(seed)
    y = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None]
    fbm = _periodic_fbm(w, h, rng, sigmas=(48, 18, 7))
    if night:
        top = np.array([7, 17, 31], dtype=np.float32)
        mid = np.array([22, 42, 66], dtype=np.float32)
        hor = np.array([78, 52, 34], dtype=np.float32)
        rgb = np.where(y[:, :, None] < 0.65,
                       top + (mid - top) * (y[:, :, None] / 0.65),
                       mid + (hor - mid) * ((y[:, :, None] - 0.65) / 0.35))
        clouds = np.clip((fbm - 0.45) * 0.55, 0.0, 1.0) * (1.0 - np.abs(y - 0.58) * 1.6).clip(0, 1)
        rgb = rgb + clouds[:, :, None] * np.array([28, 22, 18], dtype=np.float32)
        stars = (rng.random((h, w)) > 0.9994) & (y < 0.52)
        rgb[stars] += np.array([150, 165, 190], dtype=np.float32)
    else:
        top = np.array([20, 40, 66], dtype=np.float32)
        mid = np.array([96, 92, 120], dtype=np.float32)
        hor = np.array([234, 158, 86], dtype=np.float32)
        rgb = np.where(y[:, :, None] < 0.58,
                       top + (mid - top) * (y[:, :, None] / 0.58),
                       mid + (hor - mid) * ((y[:, :, None] - 0.58) / 0.42))
        clouds = np.clip((fbm + 0.15) * 0.45, 0.0, 1.0) * np.clip(y * 1.35 - 0.15, 0.0, 1.0)
        lit = np.array([242, 192, 128], dtype=np.float32) * (y[:, :, None] ** 0.8) + np.array([45, 58, 82]) * (1 - y[:, :, None] ** 0.8)
        rgb = rgb * (1.0 - clouds[:, :, None] * 0.52) + lit * (clouds[:, :, None] * 0.52)
    rgb += rng.uniform(-0.8, 0.8, rgb.shape)
    return Image.fromarray(np.clip(rgb, 0, 255).astype("uint8"), "RGB")


def gen_asphalt(w: int, h: int, crosswalk: bool, seed: int) -> Image.Image:
    rng = np.random.default_rng(seed)
    p = _periodic_fbm(w, h, rng, sigmas=(44, 14, 4))
    grain = rng.normal(0.0, 7.5, (h, w)).astype(np.float32)
    crack_field = np.abs(_periodic_fbm(w, h, rng, sigmas=(72, 16, 4)))
    cracks = np.clip(1.0 - crack_field * 26.0, 0.0, 1.0) * (p < -0.15)
    base = 60.0 + grain + 7.5 * p - 18.0 * cracks
    rgb = np.stack((base - 2.0, base + 1.0, base + 5.0), axis=-1)
    if crosswalk:
        y = np.linspace(0.0, 1.0, h, endpoint=False)[:, None]
        edge_wear = grain * 0.0014 + p * 0.005
        stripe = np.abs((y * 4.0) % 1.0 - 0.5) < (0.245 + edge_wear)
        paint_chip = (grain > -18.0) & (p > -1.8)
        x = np.linspace(0.0, 1.0, w, endpoint=False)[None, :]
        tire = 0.86 + 0.14 * np.cos(x * np.pi * 4.0)
        paint = (198.0 + grain * 0.8 + 6.0 * p)[:, :, None] * tire[:, :, None] + np.array([2.0, 1.0, -3.0])
        rgb = np.where((stripe & paint_chip)[:, :, None], paint, rgb)
    return Image.fromarray(np.clip(rgb, 0, 255).astype("uint8"), "RGB")


def gen_facade(w: int, h: int, shop: bool, seed: int) -> Image.Image:
    rng = np.random.default_rng(seed)
    im = Image.new("RGB", (w, h), (132, 126, 118) if not shop else (52, 62, 58))
    d = ImageDraw.Draw(im)
    if not shop:
        # 1x2 paired tall double-hung windows matching DT_SKY01_WIN_01 UV layout
        bw = w // 2
        for gx in range(2):
            x0, y0 = gx * bw + 18, 22
            x1, y1 = (gx + 1) * bw - 18, h - 24
            d.rectangle((x0 - 6, y0 - 6, x1 + 6, y1 + 6), fill=(96, 92, 86))
            glass = (232, 178, 108) if gx == 1 else (46, 66, 86)
            d.rectangle((x0, y0, x1, y1), fill=glass)
            d.rectangle((x0, (y0 + y1) // 2 - 4, x1, (y0 + y1) // 2 + 4), fill=(48, 44, 42))
            d.line(((x0 + x1) // 2, y0, (x0 + x1) // 2, y1), fill=(48, 44, 42), width=3)
    else:
        d.rectangle((0, int(h * 0.72), w, h), fill=(112, 66, 54))
        d.rectangle((10, int(h * 0.14), w - 10, int(h * 0.70)), fill=(38, 48, 56))
        d.rectangle((22, int(h * 0.19), w - 22, int(h * 0.66)), fill=(224, 166, 92))
        for mx in range(w // 4, w, w // 4):
            d.rectangle((mx - 4, 0, mx + 4, int(h * 0.72)), fill=(34, 42, 40))
        d.rectangle((0, int(h * 0.12), w, int(h * 0.16)), fill=(34, 42, 40))
    arr = np.asarray(im, dtype=np.float32) + rng.normal(0, 4.0, (h, w, 3))
    return Image.fromarray(np.clip(arr, 0, 255).astype("uint8"), "RGB")


def gen_banner(w: int, h: int) -> Image.Image:
    im = Image.new("RGB", (w, h), (19, 33, 53))
    d = ImageDraw.Draw(im)
    bands = [
        ("CHECKPOINT", (19, 33, 53), (236, 240, 246), (245, 166, 35)),
        ("FINISH", (228, 231, 236), (24, 28, 34), (40, 46, 54)),
        ("BANK", (201, 138, 44), (20, 24, 30), (242, 198, 112)),
        ("HIDEOUT", (29, 94, 76), (232, 236, 242), (42, 138, 110)),
    ]
    bh = h // 4
    fnt = _font(54)
    for i, (txt, bg, fg, acc) in enumerate(bands):
        y0, y1 = i * bh, (i + 1) * bh
        d.rectangle((0, y0, w, y1), fill=bg)
        d.rectangle((0, y0 + 6, w, y0 + 12), fill=acc)
        d.rectangle((0, y1 - 12, w, y1 - 6), fill=acc)
        if txt == "FINISH":
            sq = 16
            for sx in (0, w - 32):
                for ry in range(y0 + 12, y1 - 12, sq):
                    for rx in range(sx, sx + 32, sq):
                        if ((rx // sq) + (ry // sq)) & 1:
                            d.rectangle((rx, ry, rx + sq, min(y1 - 12, ry + sq)), fill=(28, 32, 38))
        bb = d.textbbox((0, 0), txt, font=fnt)
        tw, th = bb[2] - bb[0], bb[3] - bb[1]
        d.text(((w - tw) // 2, y0 + (bh - th) // 2 - 4), txt, fill=fg, font=fnt)
    return im


def gen_lamp_glow(w: int, h: int) -> Image.Image:
    yy, xx = np.mgrid[:h, :w].astype(np.float32)
    nx = (xx + 0.5) / w * 2.0 - 1.0
    ny = (yy + 0.5) / h * 2.0 - 1.0
    r = np.sqrt(nx * nx + ny * ny)
    core = np.exp(-r * r * 28.0)
    halo = np.exp(-r * r * 5.2) * np.clip(1.0 - r, 0.0, 1.0) ** 1.4
    cross = (np.exp(-(ny * 14.0) ** 2) * np.exp(-np.abs(nx) * 4.5)
             + np.exp(-(nx * 14.0) ** 2) * np.exp(-np.abs(ny) * 4.5)) * 0.28 * np.clip(1.0 - r, 0.0, 1.0)
    intensity = np.clip(core + halo * 0.85 + cross, 0.0, 1.0)
    rgb = (
        np.clip(intensity * 1.45, 0.0, 1.0)[:, :, None] * np.array([255.0, 165.0, 44.0])
        + core[:, :, None] * np.array([60.0, 90.0, 155.0])
    )
    rgba = np.dstack((np.clip(rgb, 0, 255), np.clip(intensity * 255.0, 0, 255))).astype("uint8")
    return Image.fromarray(rgba, "RGBA")


def gen_refl_sunset(w: int, h: int) -> Image.Image:
    im = _load_game_ref("core.ar", "TEX16A/REFL_SC.DDS", flip_y=True).resize((w, h), Image.Resampling.LANCZOS)
    arr = np.asarray(im, dtype=np.float32)
    # Mild contrast/warmth polish while retaining exact fish-eye geometry and alpha mask
    arr[:, :, :3] = np.clip((arr[:, :, :3] - 110.0) * 1.12 + 114.0, 0, 255)
    return Image.fromarray(arr.astype("uint8"), "RGBA")


def gen_restyle_minimap(w: int, h: int) -> Image.Image:
    ref = _load_game_ref("ui.ar", "BMP16/CHICAGO640.JPG", flip_y=False).resize((w, h), Image.Resampling.LANCZOS)
    rgb = np.asarray(ref, dtype=np.float32)
    # Dark-mode map transform: water (blue dominant) -> deep slate-teal, land -> matte charcoal, roads -> cool gray
    r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]
    is_water = (b > r + 18) & (b > g + 6)
    is_park = (g > r + 10) & (g > b + 6)
    luma = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0
    out = np.zeros_like(rgb)
    # Land blocks
    out[:, :, 0] = 28 + luma * 36
    out[:, :, 1] = 34 + luma * 40
    out[:, :, 2] = 43 + luma * 46
    # Water
    out[is_water] = np.array([18.0, 44.0, 58.0])
    # Parks
    out[is_park] = np.array([34.0, 58.0, 48.0])
    # Dark road outlines in original -> crisp cool-gray streets
    edges = np.abs(np.diff(luma, axis=1, prepend=luma[:, :1])) + np.abs(np.diff(luma, axis=0, prepend=luma[:1, :]))
    road_mask = np.clip((edges - 0.10) * 3.8, 0.0, 1.0)[:, :, None]
    out = out * (1.0 - road_mask * 0.55) + np.array([150.0, 166.0, 184.0]) * (road_mask * 0.55)
    return Image.fromarray(np.clip(out, 0, 255).astype("uint8"), "RGB")


def gen_restyle_speedo(w: int, h: int) -> Image.Image:
    ref = _load_game_ref("ui.ar", "BMP16/SPEED.DDS", flip_y=False).resize((w, h), Image.Resampling.NEAREST)
    rgb = np.asarray(ref, dtype=np.float32)
    mask = ~((rgb[:, :, 0] == 0) & (rgb[:, :, 1] == 0) & (rgb[:, :, 2] == 0))
    luma = (0.299 * rgb[:, :, 0] + 0.587 * rgb[:, :, 1] + 0.114 * rgb[:, :, 2]) / 255.0
    out = np.zeros_like(rgb)
    out[mask, 0] = 22 + luma[mask] * 42
    out[mask, 1] = 27 + luma[mask] * 46
    out[mask, 2] = 35 + luma[mask] * 52
    # Preserve the red warning lamp accent from the original cluster
    is_red = mask & (rgb[:, :, 0] > rgb[:, :, 1] * 1.45) & (rgb[:, :, 0] > 70)
    out[is_red, 0] = np.clip(rgb[is_red, 0] * 1.05, 0, 255)
    out[is_red, 1] = rgb[is_red, 1] * 0.55
    out[is_red, 2] = rgb[is_red, 2] * 0.55
    return Image.fromarray(np.clip(out, 0, 255).astype("uint8"), "RGB")


def gen_restyle_dash(w: int, h: int) -> Image.Image:
    ref = _load_game_ref("core.ar", "TEX16O/VW_DASHM.DDS", flip_y=True).resize((w, h), Image.Resampling.NEAREST)
    rgb = np.asarray(ref, dtype=np.float32)
    is_ckey = (rgb[:, :, 0] == 0) & (rgb[:, :, 1] == 0) & (rgb[:, :, 2] == 0)
    out = np.clip((rgb - 105.0) * 1.08 + 102.0, 14.0, 240.0)
    out[is_ckey] = 0.0
    return Image.fromarray(out.astype("uint8"), "RGB")


def gen_backdrop(w: int, h: int, title_mode: bool) -> Image.Image:
    sky = gen_sky(w, h, night=False, seed=99 if title_mode else 42)
    d = ImageDraw.Draw(sky)
    # Minimal stylized Chicago Loop skyline silhouette + wet horizon (procedural smoke-test stand-in)
    hor = int(h * 0.62)
    towers = [(290, 140, 38), (334, 92, 48), (388, 170, 34), (428, 70, 56), (492, 128, 44), (542, 162, 52), (598, 118, 42)]
    for tx, ty, tw in towers:
        d.rectangle((tx, ty, tx + tw, hor), fill=(18, 25, 36))
        for wy in range(ty + 10, hor - 10, 14):
            for wx in range(tx + 6, tx + tw - 6, 10):
                if (wx * 7 + wy * 13) % 5 == 0:
                    d.rectangle((wx, wy, wx + 4, wy + 6), fill=(245, 178, 86))
    d.rectangle((0, hor, w, h), fill=(18, 24, 32))
    # Subtle warm amber horizon street reflections
    for rx in range(280, w, 44):
        d.rectangle((rx, hor + 8, rx + 6, h - 10), fill=(140, 88, 38))
    if not title_mode:
        # Quiet left menu rail gradient
        arr = np.asarray(sky, dtype=np.float32)
        fade = np.clip((np.linspace(0, 1, w)[None, :] - 0.18) / 0.32, 0.0, 1.0)[:, :, None]
        slate = np.array([14.0, 19.0, 27.0], dtype=np.float32)
        arr = slate * (1.0 - fade * 0.85) + arr * (fade * 0.85)
        sky = Image.fromarray(np.clip(arr, 0, 255).astype("uint8"), "RGB")
    return sky.filter(ImageFilter.GaussianBlur(radius=0.3))


def generate_procedural(out_dir: Path, slot_filter: set[str] | None) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    builders = {
        "main_menu": lambda: gen_backdrop(640, 480, False),
        "title_splash": lambda: gen_backdrop(640, 480, True),
        "minimap_chicago": lambda: gen_restyle_minimap(640, 719),
        "hud_speedo": lambda: gen_restyle_speedo(194, 110),
        "sky_sunset": lambda: gen_sky(512, 512, False, 101),
        "sky_night": lambda: gen_sky(512, 512, True, 202),
        "refl_city_sunset": lambda: gen_refl_sunset(512, 512),
        "road_asphalt": lambda: gen_asphalt(512, 512, False, 303),
        "road_crosswalk": lambda: gen_asphalt(512, 512, True, 404),
        "facade_loop_downtown": lambda: gen_facade(256, 256, False, 505),
        "shopfront_chicago": lambda: gen_facade(256, 256, True, 606),
        "checkpoint_banner": lambda: gen_banner(512, 512),
        "cockpit_beetle_dash": lambda: gen_restyle_dash(512, 512),
        "fx_lamp_glow_amber": lambda: gen_lamp_glow(256, 256),
    }
    for s in artpack.SLOTS:
        if slot_filter and s.id not in slot_filter:
            continue
        im = builders[s.id]()
        out = out_dir / f"{s.id}.png"
        im.save(out)
        print(f"  [procedural] {s.id:22s} -> {out} ({im.width}x{im.height} {im.mode})")


def main() -> int:
    ap = argparse.ArgumentParser(description="Probe local image backends, export prompts, or generate procedural baselines.")
    ap.add_argument("--probe", action="store_true", help="Read-only check of local services and Python packages.")
    ap.add_argument("--prompts", type=Path, nargs="?", const=Path("art/out/prompts.json"), help="Export JSON prompt pack.")
    ap.add_argument("--procedural", action="store_true", help="Generate procedural baseline / smoke-test PNGs.")
    ap.add_argument("--out-dir", type=Path, default=Path("art/out/smoke_src"))
    ap.add_argument("--slots", type=str, default="", help="Comma-separated slot IDs.")
    args = ap.parse_args()

    slot_filter = {x.strip() for x in args.slots.split(",") if x.strip()} or None
    if slot_filter:
        unknown = slot_filter - set(artpack.SLOT_MAP)
        if unknown:
            ap.error(f"Unknown slot(s): {sorted(unknown)}")

    if args.probe:
        rep = probe_backends()
        print(json.dumps(rep, indent=2))
        if not rep["local_image_gen_ready"]:
            print("NOTE: No local image-generation backend is available. Use --prompts with an external image model or --procedural for baselines.")
    if args.prompts:
        export_prompts(args.prompts)
    if args.procedural:
        generate_procedural(args.out_dir, slot_filter)
    if not (args.probe or args.prompts or args.procedural):
        ap.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
