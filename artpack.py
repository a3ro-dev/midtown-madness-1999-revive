"""Validate, convert, pack, and roundtrip-verify replacement art for Midtown Madness Remix.

Run with the project venv (uses stdlib + existing Pillow/NumPy):
  ./build/env/bin/python artpack.py --placeholder
  ./build/env/bin/python artpack.py --check
  ./build/env/bin/python artpack.py --archive all
  ./build/env/bin/python artpack.py --src art/src --base-dir ~/Games/MidtownMadness/remix --out-dir art/out

Never writes into ~/Games/MidtownMadness unless --out-dir explicitly points there.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import sys
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from struct import pack_into, unpack_from

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import unpack

DEFAULT_GAME_ROOT = Path.home() / "Games" / "MidtownMadness"
MAX_ARES_FILE_SIZE = 0x7FFFFF  # 23-bit length field in ARES directory entries
SRC_EXTS = (".png", ".jpg", ".jpeg")


@dataclass(frozen=True)
class Target:
    archive: str
    path: str
    width: int
    height: int
    fmt: str  # "rgb565" | "argb4444" | "jpeg"
    flip_y: bool
    mipmapped: bool = True
    chromakey: bool = False
    night_mode: str | None = None  # None | "road" | "window"
    optional_override: str | None = None  # e.g. "<slot>_night"


@dataclass(frozen=True)
class Slot:
    id: str
    priority: int
    category: str
    summary: str
    width: int
    height: int
    tile: str  # "none" | "x" | "xy" | "radial" | "atlas4" | "sphere"
    has_alpha: bool
    chromakey: bool
    notes: str
    targets: tuple[Target, ...]
    prompt: str = ""
    negative_prompt: str = ""
    extra: dict = field(default_factory=dict)


SLOTS: tuple[Slot, ...] = (
    Slot(
        id="main_menu",
        priority=1,
        category="ui",
        summary="Main menu hero backdrop (clean left button rail)",
        width=640,
        height=480,
        tile="none",
        has_alpha=False,
        chromakey=False,
        notes="Keep x:0..240 y:200..465 quiet dark slate for menu buttons; top-right quiet for OPTIONS.",
        targets=(
            Target("ui.ar", "BMP16/MAIN_BACK.JPG", 640, 480, "jpeg", flip_y=True, mipmapped=False),
        ),
        prompt=(
            "Wide cinematic photograph-inspired architectural illustration of downtown Chicago Loop at blue hour dusk circa 1999, "
            "subtle 2026 color grading, looking down a wet asphalt canyon toward limestone Art Deco skyscrapers and steel elevated train tracks, "
            "glowing sodium-vapour amber streetlamps casting long reflections on damp pavement, teal-indigo twilight sky fading to a warm apricot horizon. "
            "In the lower-right quadrant, two sleek generic unbranded late-1990s cars (a yellow rounded compact coupe and a dark teal classic fastback) "
            "parked slightly angled with soft warm taillights and realistic contact shadows. Left third of the frame fades cleanly into a quiet dark "
            "slate-navy atmospheric shadow gradient for menu text legibility. Top-right corner quiet and dark. No floating vehicles, no text, no logos, "
            "no trademarks, no watermarks, no border frame. 4:3 aspect ratio."
        ),
        negative_prompt="text, logos, brand badges, watermarks, floating cars, border frame, neon cyan, cyberpunk, cartoon",
    ),
    Slot(
        id="title_splash",
        priority=2,
        category="ui",
        summary="Boot/title splash screen key art",
        width=640,
        height=480,
        tile="none",
        has_alpha=False,
        chromakey=False,
        notes="Keep upper sky & center uncluttered. No baked text or logos.",
        targets=(
            Target("ui.ar", "BMP16/TITLE_SCREEN.JPG", 640, 480, "jpeg", flip_y=True, mipmapped=False),
        ),
        prompt=(
            "Moody editorial automotive key art of a Chicago riverfront drawbridge and iconic stepped limestone and glass skyline at "
            "golden-hour-into-twilight, 1999 urban atmosphere with crisp 2026 photographic polish. Low wide-angle camera skimming damp dark asphalt "
            "toward glowing steel truss arches, sodium-vapour amber lamps and warm gold office windows reflecting across teal-blue Lake Michigan mist. "
            "Faint motion trails of white headlights and ruby taillights streaking into the distance. Subtle film grain, clean shadow rolloff, "
            "rich amber-and-teal palette, generous breathing room in upper sky and center. Zero text, zero logos, zero watermarks, zero borders. 4:3 aspect ratio."
        ),
        negative_prompt="text, title wordmark, logos, watermarks, collage, floating cars, neon magenta, border frame",
    ),
    Slot(
        id="minimap_chicago",
        priority=3,
        category="ui",
        summary="Dark-mode minimal Chicago minimap (exact geography)",
        width=640,
        height=719,
        tile="none",
        has_alpha=False,
        chromakey=False,
        notes="UPRIGHT (flip_y=False)! Must match original CHICAGO640.JPG road/coastline coordinates 1:1. Auto-derives CHICAGO320.JPG.",
        targets=(
            Target("ui.ar", "BMP16/CHICAGO640.JPG", 640, 719, "jpeg", flip_y=False, mipmapped=False),
            Target("ui.ar", "BMP16/CHICAGO320.JPG", 320, 360, "jpeg", flip_y=False, mipmapped=False),
        ),
        prompt=(
            "Clean modern dark-mode flat vector navigation map redrawing the EXACT same road geometry, coastline, river fork, parks, piers, islands, "
            "and highway cloverleaf as the reference Chicago game map, preserving 100% identical pixel alignment. Style: contemporary minimal automotive GPS map. "
            "Deep slate-teal water and river (#122C3A), dark matte charcoal landmass (#1E242D), subtle dark graphite city blocks (#2B323D), muted sage-green parks (#223A30), "
            "crisp thin cool-gray street lines (#7B8898), thin muted amber expressway edges (#D99B38), clean thin cyan waterfront outline. "
            "Perfectly flat orthographic top-down view, zero perspective, zero drop shadows, zero pins, zero player arrows, zero text labels, zero border frame. "
            "Exact portrait 640:719 aspect ratio."
        ),
        negative_prompt="text labels, pins, markers, perspective, 3d buildings, drop shadow, pastel beige, salmon pink, border",
    ),
    Slot(
        id="hud_speedo",
        priority=4,
        category="ui",
        summary="Brushed-graphite speedometer bezel (exact cutouts)",
        width=194,
        height=110,
        tile="none",
        has_alpha=False,
        chromakey=True,
        notes="UPRIGHT (flip_y=False), mips=0. Pure #000000 outer background preserved. Auto-derives SPEED_HALF.DDS.",
        targets=(
            Target("ui.ar", "BMP16/SPEED.DDS", 194, 110, "rgb565", flip_y=False, mipmapped=False, chromakey=True),
            Target("ui.ar", "BMP16/SPEED_HALF.DDS", 97, 55, "rgb565", flip_y=False, mipmapped=False, chromakey=True),
        ),
        prompt=(
            "Flat orthographic 2D game HUD speedometer housing sprite matching the EXACT outer arch silhouette and inner dark digital readout cutouts "
            "of the reference template. Modern 2026 minimal automotive cockpit style fused with late-1990s digital cluster restraint: matte dark graphite "
            "brushed metal bezel (#1B2028) with fine subtle horizontal grain, razor-thin machined gunmetal bevel highlight (#4A5568), understated thin warm amber "
            "accent pinstripe (#F5A623) along the upper curve, crisp recessed dark matte screens inside the exact same positions for digits, gear indicator, "
            "warning lamp, and bottom RPM bar. Perfectly solid pure black (#000000) background outside the curved bezel with hard clean edge, zero drop shadow, "
            "zero numbers or letters baked in, zero glare. Landscape 194:110 aspect ratio."
        ),
        negative_prompt="digits, letters, numbers, needles, glow outside bezel, drop shadow, glossy plastic, gray background",
    ),
    Slot(
        id="sky_sunset",
        priority=5,
        category="sky",
        summary="Lake Michigan golden-hour sunset dome (SKY_SC)",
        width=512,
        height=512,
        tile="x",
        has_alpha=False,
        chromakey=False,
        notes="Must wrap seamlessly left-to-right. Bottom=horizon, top=zenith.",
        targets=(
            Target("core.ar", "TEX16O/SKY_SC.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
        ),
        prompt=(
            "Seamless horizontally-tileable sky dome texture looking toward a late-1990s Midwest sunset over Lake Michigan, photographed on fine-grain 35mm film "
            "with 2026 dynamic range. Bottom horizon band glows muted warm amber and pale apricot (#E89A54 to #F2C080), transitioning smoothly upward through "
            "smoky slate-violet (#5E607A) to deep cool teal-indigo at the top zenith (#142842). Delicate broken stratocumulus and cirrus clouds lit warm copper "
            "on their undersides with soft cool-blue cloud tops. No harsh clipped sun orb, no silhouettes, no buildings, no birds, no text, no vignette. "
            "Left and right edges match seamlessly for cylindrical wrap. 1:1 square aspect ratio."
        ),
        negative_prompt="buildings, trees, birds, harsh sun disc, vignette, text, seam, lens flare",
    ),
    Slot(
        id="sky_night",
        priority=6,
        category="sky",
        summary="Sodium-haze teal-navy night sky (SKY_DC)",
        width=512,
        height=512,
        tile="x",
        has_alpha=False,
        chromakey=False,
        notes="Must wrap seamlessly left-to-right. Avoid noisy salt-and-pepper stars (RGB565).",
        targets=(
            Target("core.ar", "TEX16O/SKY_DC.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
        ),
        prompt=(
            "Seamless horizontally-tileable night sky texture above a major American city circa 2000 with realistic urban light pollution and 2026 cinema color grading. "
            "Lower horizon carries a subtle soft hazy sodium-vapour amber-bronze glow (#4A3222) blending softly through muted steel-blue (#1B2D44) into deep crisp teal-navy zenith (#07111F). "
            "Very soft, sparse high-altitude cloud wisps catching faint warm city underglow. Restraint with stars: only a handful of crisp subtle cool-white pinpoint stars in the upper half. "
            "Smooth tonal gradients with gentle fine film dither to prevent banding. No moon disc, no skyline silhouettes, no harsh neon, no text, no vignette. Seamless left-to-right wrap. 1:1 square aspect ratio."
        ),
        negative_prompt="moon disc, skyline, bright milky way, excessive speckles, purple neon, text, vignette",
    ),
    Slot(
        id="refl_city_sunset",
        priority=7,
        category="sky",
        summary="Upright Chicago skyline reflection probe (REFL_SC)",
        width=512,
        height=512,
        tile="sphere",
        has_alpha=True,
        chromakey=False,
        notes="ARGB4444 (untouched by materials.py!). Upright alpha-masked skyline + road reflection matching REFL_SC.DDS.",
        targets=(
            Target("core.ar", "TEX16A/REFL_SC.DDS", 512, 512, "argb4444", flip_y=True, mipmapped=True),
        ),
        prompt=(
            "Stylized high-contrast automotive reflection map matching the EXACT upright skyline-and-road layout of the reference Chicago sunset probe "
            "on a transparent (or pure black) background. Center horizon ring shows crisp dark silhouettes of stepped limestone downtown skyscrapers with glowing "
            "warm tungsten windows under smoky golden-apricot sunset clouds (#E89A54); lower center shows dark damp asphalt road with converging crisp white dashed "
            "lane reflections receding toward the skyline vanishing point. Strong specular contrast so glossy car paint pops cleanly when mapped over curved hoods and roofs. "
            "No text, no logos, no lens dirt, no rectangular border. 1:1 square aspect ratio."
        ),
        negative_prompt="rectangular frame, text, logos, camera reflection, warped face, flat gray",
    ),
    Slot(
        id="road_asphalt",
        priority=8,
        category="roads",
        summary="Seamless weathered Chicago asphalt (ROAD + RINTER)",
        width=512,
        height=512,
        tile="xy",
        has_alpha=False,
        chromakey=False,
        notes="Neutral cool-charcoal base (#3A3F46), no lane stripes. Auto-derives _N at 0.65x and updates RINTER.",
        targets=(
            Target("core.ar", "TEX16O/ROAD.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
            Target("core.ar", "TEX16O/ROAD_N.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True, night_mode="road", optional_override="road_asphalt_night"),
            Target("core.ar", "TEX16O/RINTER.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
            Target("core.ar", "TEX16O/RINTER_N.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True, night_mode="road", optional_override="road_asphalt_night"),
        ),
        prompt=(
            "Seamless tileable orthographic top-down PBR albedo texture of weathered urban Chicago street asphalt, late 1990s realism with 2026 photogrammetry sharpness. "
            "Balanced neutral cool-charcoal gray base (#3A3F46) with fine crushed dark basalt and pale limestone aggregate speckle, faint broad patched asphalt sections of slightly darker tone, "
            "delicate hairline sealed tar cracks, subtle oil-darkened wheel-track sheen, slight micro-damp variation. Even diffuse flat overcast lighting with zero directional shadows, "
            "zero painted lines, zero crosswalks, zero leaves, zero trash, zero perspective distortion. Seamless wrap on all four edges. 1:1 square aspect ratio."
        ),
        negative_prompt="painted lines, arrows, crosswalk, directional shadows, curbs, trash, leaves, perspective",
    ),
    Slot(
        id="road_crosswalk",
        priority=9,
        category="roads",
        summary="4-stripe damp zebra crosswalk matching road_asphalt",
        width=512,
        height=512,
        tile="x",
        has_alpha=False,
        chromakey=False,
        notes="Exactly 4 evenly spaced horizontal off-white stripes (#C8CCD2). Auto-derives RWALK_N at 0.65x.",
        targets=(
            Target("core.ar", "TEX16O/RWALK.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
            Target("core.ar", "TEX16O/RWALK_N.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True, night_mode="road", optional_override="road_crosswalk_night"),
        ),
        prompt=(
            "Seamless tileable orthographic top-down road surface texture showing exactly four evenly spaced horizontal thick white painted zebra crosswalk stripes "
            "over weathered dark cool-charcoal Chicago asphalt (#3A3F46), matching classic city intersection proportions. Off-white weathered thermoplastic road paint "
            "(#C8CCD2, not blown-out pure white) with realistic fine chipped edges, subtle gritty asphalt aggregate showing through scuffed tire-wear zones, "
            "faint dark rubber streaks across stripes, one subtle hairline tar seam. Completely flat diffuse lighting, zero cast shadows, zero curbs, zero manholes overlapping stripes, "
            "zero perspective. Seamless tiling left-to-right and aligned stripe spacing top-to-bottom. 1:1 square aspect ratio."
        ),
        negative_prompt="vertical stripes, diagonal stripes, 3 stripes, 5 stripes, shadows, curbs, pure white clip, perspective",
    ),
    Slot(
        id="facade_loop_downtown",
        priority=10,
        category="architecture",
        summary="Chicago Loop limestone & glass curtain wall (DT_SKY01_WIN_01)",
        width=256,
        height=256,
        tile="xy",
        has_alpha=False,
        chromakey=False,
        notes="Flat orthographic 1x2 paired window bay. Auto-derives _N night variant with cooled stone + glowing amber pane.",
        targets=(
            Target("core.ar", "TEX16O/DT_SKY01_WIN_01.DDS", 256, 256, "rgb565", flip_y=True, mipmapped=True),
            Target("core.ar", "TEX16O/DT_SKY01_WIN_01_N.DDS", 256, 256, "rgb565", flip_y=True, mipmapped=True, night_mode="window", optional_override="facade_loop_downtown_night"),
        ),
        prompt=(
            "Seamless tileable flat orthographic architectural facade texture of a classic Chicago Loop skyscraper window bay (late-1990s Chicago, 2026 photographic crispness). "
            "One pair of tall recessed double-hung commercial windows side by side (1x2 paired bay matching original UV proportions) framed by finely weathered buff-gray limestone piers, "
            "subtle carved lintels, and dark bronze mullions. Tinted slate-teal reflective glass showing restrained interior depth: half-drawn Venetian blinds, soft cool sky reflection gradients, "
            "and warm pale-amber tungsten office glow in the right window pane. Subtle soot patina under window sills. Dead-flat front-on elevation, zero perspective, zero harsh cast shadows, "
            "zero signs, zero text, zero awnings. Seamless tiling on all four edges. 1:1 square aspect ratio."
        ),
        negative_prompt="perspective, angle view, signs, text, awnings, harsh shadows, garish neon, people",
    ),
    Slot(
        id="shopfront_chicago",
        priority=11,
        category="architecture",
        summary="Street-level iron & warm brick storefront (CT_SHOP_WIN_01)",
        width=256,
        height=256,
        tile="x",
        has_alpha=False,
        chromakey=False,
        notes="Eye-level urban storefront. Auto-derives _N night glow variant. Keep logos/text absent.",
        targets=(
            Target("core.ar", "TEX16O/CT_SHOP_WIN_01.DDS", 256, 256, "rgb565", flip_y=True, mipmapped=True),
            Target("core.ar", "TEX16O/CT_SHOP_WIN_01_N.DDS", 256, 256, "rgb565", flip_y=True, mipmapped=True, night_mode="window", optional_override="shopfront_chicago_night"),
        ),
        prompt=(
            "Seamless horizontally-tileable flat orthographic street-level storefront window texture from a late-1990s Chicago neighborhood street, photographed crisp and clean for 2026 game remastering. "
            "Dark weathered charcoal-green cast-iron frame with tall plate-glass panes over a low red-brown brick bulkhead panel and narrow multi-pane transom window at top. "
            "Behind lightly dusty reflective glass: cozy warm amber tungsten pendant lamps illuminating blurred generic bookshelves, cafe counter silhouettes, and warm wooden wall paneling (no sharp readable text). "
            "Flat straight-on elevation, even overcast ambient light, zero harsh sun shadows, zero brand logos, zero readable signage text, zero people in front. 1:1 square aspect ratio."
        ),
        negative_prompt="brand logos, readable signs, trademarks, people, cars, harsh sun shadow, perspective tilt",
    ),
    Slot(
        id="checkpoint_banner",
        priority=12,
        category="world_ui",
        summary="4-band overhead gantry banner (CHECKPOINT/FINISH/BANK/HIDEOUT)",
        width=512,
        height=512,
        tile="atlas4",
        has_alpha=False,
        chromakey=False,
        notes="EXACT 4 equal horizontal bands top-to-bottom: 0-25% CHECKPOINT, 25-50% FINISH, 50-75% BANK, 75-100% HIDEOUT.",
        targets=(
            Target("core.ar", "TEX16O/CHECK_POINT_02.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True),
        ),
        prompt=(
            "Flat orthographic 2D game texture atlas divided into exactly four equal horizontal rectangular banner strips stacked tightly edge-to-edge with zero gaps (each strip 4:1 wide). "
            "Subtle taut woven vinyl mesh texture with dark reinforced stitched top/bottom hems and tiny brass corner grommets. Modern motorsport-clean typography, bold condensed geometric sans-serif "
            "centered in each band: Band 1 (top, deep slate navy #132135 with thin amber horizontal accent stripes) crisp white text 'CHECKPOINT'; "
            "Band 2 (crisp off-white #E4E7EC with slim subtle dark checkered end tabs) charcoal text 'FINISH'; Band 3 (warm brushed amber gold #C98A2C) dark charcoal text 'BANK'; "
            "Band 4 (bottom, muted deep emerald green #1D5E4C) white text 'HIDEOUT'. Clean flat studio lighting, zero wrinkles, zero distortion, zero drop shadows outside the strips, "
            "exact horizontal dividers at 25%, 50%, 75%. 1:1 square aspect ratio."
        ),
        negative_prompt="wrinkles, gaps between strips, wrong spelling, 3d wave, neon gradient, extra logos, drop shadow",
    ),
    Slot(
        id="cockpit_beetle_dash",
        priority=13,
        category="vehicle",
        summary="Starter compact coupe center dashboard (VW_DASHM)",
        width=512,
        height=512,
        tile="none",
        has_alpha=False,
        chromakey=True,
        notes="Chromakey AGISD_CKSRCBLT (0x3100F): upper windshield region MUST be exact #000000; plastic >= #10141A.",
        targets=(
            Target("core.ar", "TEX16O/VW_DASHM.DDS", 512, 512, "rgb565", flip_y=True, mipmapped=True, chromakey=True),
        ),
        prompt=(
            "Flat orthographic interior car dashboard center texture matching the EXACT silhouette, air vent positions, cowl curve, and upper windshield cutout shape of the reference template. "
            "Late-1990s compact coupe upgraded with crisp 2026 material realism: fine matte dark-charcoal soft-touch grained vinyl (#23272E), dark satin brushed aluminum air-vent slats and subtle switchgear surrounds, "
            "understated amber-backlit (#F5A623) late-90s digital radio LCD readout with crisp clean buttons, realistic subtle leather seam stitching. "
            "The entire upper windshield cutout region MUST be completely solid pure black (#000000) with a clean hard edge (never pure black inside the plastic dash itself; keep darkest plastic >= #10141A). "
            "Even soft interior overcast lighting, zero windshield glare, zero logos, zero brand badges, zero flowers, zero text clutter. 1:1 square aspect ratio."
        ),
        negative_prompt="brand logo, steering wheel, flower, glare, windshield scene, pure black shadow inside plastic, text clutter",
    ),
    Slot(
        id="fx_lamp_glow_amber",
        priority=14,
        category="fx",
        summary="Sodium-vapour streetlamp & signal halo (FXLTGLOWAMBER)",
        width=256,
        height=256,
        tile="radial",
        has_alpha=True,
        chromakey=False,
        notes="ARGB4444 (untouched by materials.py!). Straight alpha dropping cleanly to 0 at edges.",
        targets=(
            Target("core.ar", "TEX16A/FXLTGLOWAMBER.DDS", 256, 256, "argb4444", flip_y=True, mipmapped=True),
        ),
        prompt=(
            "Centered radial optical sodium-vapour streetlamp glow sprite isolated on a completely pure black or transparent background, game VFX additive halo asset. "
            "Intense small warm cream-white core (#FFF0C8) smoothly blooming outward through luminous golden amber (#FF9E2C) to soft deep copper-orange (#B8480A) with ultra-smooth exponential "
            "inverse-square falloff reaching 0% opacity well before the square edges. Very subtle delicate optical star-streak spikes (4 soft feathered rays) centered tightly inside the halo. "
            "Perfectly symmetrical, zero banding, zero hard circular ring cutoff, zero smoke, zero lens dirt, zero square edge clipping. 1:1 square aspect ratio."
        ),
        negative_prompt="hard edge box, square clip, smoke, lens dirt, rainbow flare, blue tint, asymmetrical",
    ),
)

SLOT_MAP = {s.id: s for s in SLOTS}


# ------------------------------------------------------------------- helpers
def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def resolve_base_archive(archive: str, base_dir: Path | None) -> Path:
    candidates = []
    if base_dir:
        candidates.append(base_dir / archive)
    candidates.extend([
        DEFAULT_GAME_ROOT / "remix" / archive,
        DEFAULT_GAME_ROOT / "game" / archive,
    ])
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(f"Base archive not found: {archive} (searched {candidates})")


def find_source_file(src_dir: Path, stem: str) -> Path | None:
    if not src_dir.exists():
        return None
    low = stem.lower()
    for p in sorted(src_dir.iterdir()):
        if p.is_file() and p.suffix.lower() in SRC_EXTS and p.stem.lower() == low:
            return p
    return None


def derive_night_variant(im: Image.Image, mode: str) -> Image.Image:
    rgb = np.asarray(im.convert("RGB"), dtype=np.float32)
    if mode == "road":
        out = rgb * 0.65
    elif mode == "window":
        cool = rgb * np.array([0.42, 0.45, 0.56], dtype=np.float32)
        warm_score = np.clip((rgb[:, :, 0] - rgb[:, :, 2] - 12.0) / 48.0, 0.0, 1.0)
        luma_gate = np.clip((rgb.mean(axis=2) - 70.0) / 70.0, 0.0, 1.0)
        glow_mask = (warm_score * luma_gate)[:, :, None]
        lit = rgb * np.array([1.28, 1.08, 0.72], dtype=np.float32) + np.array([22.0, 10.0, -4.0], dtype=np.float32)
        out = cool * (1.0 - glow_mask) + lit * glow_mask
    else:
        out = rgb
    return Image.fromarray(np.clip(out, 0, 255).astype("uint8"), "RGB")


def ensure_alpha_from_luma(im: Image.Image) -> Image.Image:
    """If an image-gen model returns an opaque RGB sprite on black, derive smooth alpha from luminance."""
    if im.mode == "RGBA":
        a = np.asarray(im)[:, :, 3]
        if a.min() < 250:
            return im
    rgb = np.asarray(im.convert("RGB"), dtype=np.float32)
    peak = rgb.max(axis=2)
    alpha = np.clip(peak * 1.15, 0.0, 255.0).astype("uint8")
    out = np.dstack((rgb.astype("uint8"), alpha))
    return Image.fromarray(out, "RGBA")


def decode_any_asset(raw: bytes) -> Image.Image:
    """Decode DDS (RGB565 / ARGB4444) or JPEG to an upright-raw PIL Image (no flip applied)."""
    if raw[:4] == b"DDS ":
        info = unpack.dds_info(raw)
        w, h = info["w"], info["h"]
        pix = np.frombuffer(raw, dtype="<u2", count=w * h, offset=128).reshape(h, w).astype(np.uint32)
        if info["masks"][0] == 0xF800:
            r = ((pix >> 11) & 31)
            g = ((pix >> 5) & 63)
            b = pix & 31
            rgb = np.stack((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2), -1).astype("uint8")
            return Image.fromarray(rgb, "RGB")
        if info["masks"][0] == 0x0F00:
            a = ((pix >> 12) & 15) * 17
            r = ((pix >> 8) & 15) * 17
            g = ((pix >> 4) & 15) * 17
            b = (pix & 15) * 17
            return Image.fromarray(np.stack((r, g, b, a), -1).astype("uint8"), "RGBA")
        raise ValueError(f"Unsupported DDS masks: {info['masks']}")
    im = Image.open(io.BytesIO(raw))
    im.load()
    return im.convert("RGB")


def composite_checker(im: Image.Image) -> Image.Image:
    if im.mode != "RGBA":
        return im.convert("RGB")
    w, h = im.size
    yy, xx = np.mgrid[:h, :w]
    bg = np.where(((yy // 12 + xx // 12) & 1)[:, :, None], 56, 30).astype("uint8")
    bg_im = Image.fromarray(np.repeat(bg, 3, axis=-1), "RGB").convert("RGBA")
    return Image.alpha_composite(bg_im, im).convert("RGB")


def full_mip_chain(w: int, h: int) -> list[tuple[int, int]]:
    chain = []
    lw, lh = w, h
    while True:
        chain.append((lw, lh))
        if lw == 1 and lh == 1:
            break
        lw, lh = max(1, lw // 2), max(1, lh // 2)
    return chain


def downsample_rgba_premul(im: Image.Image, w: int, h: int) -> Image.Image:
    arr = np.asarray(im.convert("RGBA"), dtype=np.float32) / 255.0
    a = arr[:, :, 3:4]
    premul = np.concatenate((arr[:, :, :3] * a, a), axis=-1)
    pm_im = Image.fromarray(np.clip(premul * 255.0, 0, 255).astype("uint8"), "RGBA")
    small = np.asarray(pm_im.resize((w, h), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
    sa = small[:, :, 3:4]
    rgb = np.where(sa > 1e-4, small[:, :, :3] / np.maximum(sa, 1e-4), 0.0)
    out = np.concatenate((rgb, sa), axis=-1)
    return Image.fromarray(np.clip(np.rint(out * 255.0), 0, 255).astype("uint8"), "RGBA")


def encode_target(im_upright: Image.Image, target: Target, template: bytes) -> bytes:
    im = im_upright.copy()
    if im.size != (target.width, target.height):
        if target.fmt == "argb4444":
            im = downsample_rgba_premul(im, target.width, target.height)
        else:
            resample = Image.Resampling.NEAREST if target.chromakey else Image.Resampling.LANCZOS
            im = im.convert("RGB").resize((target.width, target.height), resample)
    if target.flip_y:
        im = im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)

    if target.fmt == "jpeg":
        buf = io.BytesIO()
        im.convert("RGB").save(buf, format="JPEG", quality=92, subsampling=0, progressive=False, optimize=True)
        return buf.getvalue()

    info = unpack.dds_info(template)
    if not info:
        raise ValueError(f"Template for {target.path} is not DDS")
    header = bytearray(template[:128])
    chain = full_mip_chain(target.width, target.height) if target.mipmapped else [(target.width, target.height)]
    pack_into("<III", header, 12, target.height, target.width, target.width * 2)
    pack_into("<I", header, 28, len(chain) if target.mipmapped else 0)

    rng = np.random.default_rng(zlib.crc32(target.path.encode()))
    if target.fmt == "rgb565":
        if info["masks"][0] != 0xF800:
            raise ValueError(f"Template {target.path} is not RGB565")
        cur = im.convert("RGB")
        for idx, (lw, lh) in enumerate(chain):
            if idx > 0:
                cur = cur.resize((lw, lh), Image.Resampling.NEAREST if target.chromakey else Image.Resampling.LANCZOS)
            rgb = np.asarray(cur, dtype=np.float32)
            a = rgb * np.array([31.0, 63.0, 31.0], dtype=np.float32) / 255.0
            if target.chromakey:
                is_black = (rgb[:, :, 0] == 0) & (rgb[:, :, 1] == 0) & (rgb[:, :, 2] == 0)
                q = np.clip(np.rint(a), 0, [31, 63, 31]).astype("<u2")
                # Protect non-black dark pixels from collapsing into transparent #0000 chromakey.
                accidental = (~is_black) & (q[:, :, 0] == 0) & (q[:, :, 1] == 0) & (q[:, :, 2] == 0)
                q[:, :, 1] = np.where(accidental, 1, q[:, :, 1])
                q[:, :, 0] = np.where(is_black, 0, q[:, :, 0])
                q[:, :, 1] = np.where(is_black, 0, q[:, :, 1])
                q[:, :, 2] = np.where(is_black, 0, q[:, :, 2])
            else:
                dither = rng.uniform(-0.35, 0.35, (*a.shape[:2], 1))
                q = np.clip(np.rint(a + dither), 0, [31, 63, 31]).astype("<u2")
            r, g, b = q.transpose(2, 0, 1)
            header.extend(((r << 11) | (g << 5) | b).astype("<u2").tobytes())
        return bytes(header)

    if target.fmt == "argb4444":
        if info["masks"][0] != 0x0F00:
            raise ValueError(f"Template {target.path} is not ARGB4444")
        cur = ensure_alpha_from_luma(im)
        for idx, (lw, lh) in enumerate(chain):
            if idx > 0:
                cur = downsample_rgba_premul(cur, lw, lh)
            rgba = np.asarray(cur, dtype=np.float32) / 17.0
            dither = rng.uniform(-0.32, 0.32, rgba.shape)
            # Keep exact zero alpha clean so billboard borders never sparkle.
            dither[:, :, 3] = np.where(rgba[:, :, 3] <= 0.01, 0.0, dither[:, :, 3])
            q = np.clip(np.rint(rgba + dither), 0, 15).astype("<u2")
            r, g, b, al = q.transpose(2, 0, 1)
            header.extend(((al << 12) | (r << 8) | (g << 4) | b).astype("<u2").tobytes())
        return bytes(header)

    raise ValueError(f"Unsupported format: {target.fmt}")


def verify_encoded_asset(raw: bytes, target: Target) -> dict:
    if len(raw) > MAX_ARES_FILE_SIZE:
        raise ValueError(f"{target.path}: size {len(raw)} exceeds ARES 23-bit limit")
    if target.fmt == "jpeg":
        im = Image.open(io.BytesIO(raw))
        im.load()
        assert im.format == "JPEG", f"{target.path}: not JPEG"
        assert not im.info.get("progressive", False), f"{target.path}: progressive JPEG unsupported"
        assert im.size == (target.width, target.height), f"{target.path}: size mismatch {im.size}"
        arr = np.asarray(im.convert("RGB"), dtype=np.float32)
        return dict(width=im.width, height=im.height, mips=0, std=round(float(arr.std()), 2))
    info = unpack.dds_info(raw)
    assert info is not None, f"{target.path}: invalid DDS header"
    assert (info["w"], info["h"]) == (target.width, target.height), f"{target.path}: dims mismatch"
    expected_pitch = target.width * 2
    assert unpack_from("<I", raw, 20)[0] == expected_pitch, f"{target.path}: bad pitch"
    if target.mipmapped:
        chain = full_mip_chain(target.width, target.height)
        assert info["mips"] == len(chain), f"{target.path}: mips {info['mips']} != {len(chain)}"
        expected_payload = sum(lw * lh * 2 for lw, lh in chain)
    else:
        assert info["mips"] == 0, f"{target.path}: expected 0 mips, got {info['mips']}"
        expected_payload = target.width * target.height * 2
    assert len(raw) - 128 == expected_payload, f"{target.path}: payload {len(raw)-128} != {expected_payload}"
    expected_mask = 0xF800 if target.fmt == "rgb565" else 0x0F00
    assert info["masks"][0] == expected_mask, f"{target.path}: mask mismatch {info['masks']}"
    dec = decode_any_asset(raw)
    arr = np.asarray(dec, dtype=np.float32)
    return dict(width=info["w"], height=info["h"], mips=info["mips"], std=round(float(arr.std()), 2))


# ----------------------------------------------------------- ARES node patch
def map_path_to_nodes(data: bytes) -> dict[str, list[int]]:
    magic, count, roots, size = unpack_from("<4sIII", data)
    if magic != b"ARES" or 16 + count * 12 + size > len(data):
        raise ValueError("Invalid ARES directory")
    names = data[16 + count * 12:16 + count * 12 + size]
    out: dict[str, list[int]] = {}

    def text(i: int) -> str:
        return names[i:names.index(0, i)].decode("latin1")

    def walk(start: int, n: int, parent: str, trail: set[int]) -> None:
        for i in range(start, start + n):
            if i in trail:
                raise ValueError("Cycle in ARES directory")
            a, b, c = unpack_from("<III", data, 16 + i * 12)
            name = text(c >> 14).replace("\x01", str((c >> 1) & 8191))
            if b >> 23:
                name += "." + text(b >> 23)
            path = parent + name
            length = b & 0x7FFFFF
            if c & 1:
                walk(a, length, path + "/", trail | {i})
            else:
                out.setdefault(path, []).append(i)

    walk(0, roots, "", set())
    return out


# ----------------------------------------------------------------- validation
def seam_score(im: Image.Image, axis: str) -> float:
    a = np.asarray(im.convert("RGB"), dtype=np.float32)
    if axis == "x":
        return float(np.abs(a[:, 0] - a[:, -1]).mean())
    return float(np.abs(a[0, :] - a[-1, :]).mean())


def check_sources(src_dir: Path, slot_filter: set[str] | None = None) -> tuple[int, int]:
    print(f"=== Checking {src_dir} ===")
    found = 0
    errors = 0
    for s in SLOTS:
        if slot_filter and s.id not in slot_filter:
            continue
        p = find_source_file(src_dir, s.id)
        if not p:
            print(f"  [MISSING] P{s.priority:02d} {s.id:22s} ({s.width}x{s.height}, {s.targets[0].fmt})")
            continue
        found += 1
        issues = []
        try:
            im = Image.open(p)
            im.load()
        except Exception as exc:
            print(f"  [ERROR]   P{s.priority:02d} {s.id:22s} cannot decode {p.name}: {exc}")
            errors += 1
            continue
        w, h = im.size
        target_ratio = s.width / s.height
        src_ratio = w / h
        if abs(src_ratio - target_ratio) / target_ratio > 0.04:
            issues.append(f"aspect {w}x{h} ({src_ratio:.3f}) != {s.width}x{s.height} ({target_ratio:.3f})")
        if w < s.width or h < s.height:
            issues.append(f"smaller than target ({w}x{h} < {s.width}x{s.height})")
        if s.has_alpha and im.mode != "RGBA":
            issues.append("no alpha channel (artpack will derive alpha from luminance)")
        if s.chromakey:
            arr = np.asarray(im.convert("RGB"))
            black_frac = float(((arr[:, :, 0] == 0) & (arr[:, :, 1] == 0) & (arr[:, :, 2] == 0)).mean())
            if black_frac < 0.02:
                issues.append(f"chromakey #000000 coverage very low ({black_frac*100:.1f}%)")
            elif black_frac > 0.90:
                issues.append(f"chromakey #000000 coverage suspiciously high ({black_frac*100:.1f}%)")
        if s.tile in ("x", "xy"):
            sx = seam_score(im, "x")
            if sx > 28.0:
                issues.append(f"X-wrap seam delta high ({sx:.1f})")
        if s.tile == "xy":
            sy = seam_score(im, "y")
            if sy > 28.0:
                issues.append(f"Y-wrap seam delta high ({sy:.1f})")
        if s.tile == "atlas4":
            arr = np.asarray(im.convert("RGB"), dtype=np.float32)
            band_h = h // 4
            b_means = [float(arr[i * band_h:(i + 1) * band_h].mean()) for i in range(4)]
            if max(b_means) - min(b_means) < 8.0:
                issues.append("4-band banner luminance looks uniform — verify HIDEOUT/BANK/FINISH/CHECKPOINT layout")
        status = "OK" if not issues else "WARN"
        detail = "; ".join(issues) if issues else f"{w}x{h} {im.mode}"
        print(f"  [{status:7s}] P{s.priority:02d} {s.id:22s} <- {p.name:28s} {detail}")
    print(f"Summary: {found}/{len(slot_filter) if slot_filter else len(SLOTS)} slots present, {errors} hard error(s).")
    return found, errors


# ------------------------------------------------------------ contact sheets
def load_font(size: int = 12) -> ImageFont.ImageFont:
    for candidate in (
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    ):
        if Path(candidate).exists():
            return ImageFont.truetype(candidate, size)
    return ImageFont.load_default()


def build_contact_sheet(records: list[tuple[str, Target, Image.Image, Image.Image]], out_path: Path) -> None:
    if not records:
        return
    font = load_font(12)
    cell_w, cell_h, label_h = 180, 180, 34
    cols = min(2, max(1, len(records)))  # pairs per row = (before, after)
    rows = (len(records) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (cell_w * 2 + 18) + 12, rows * (cell_h + label_h + 10) + 34), (16, 20, 27))
    draw = ImageDraw.Draw(sheet)
    draw.text((12, 10), f"Midtown Madness Remix — {out_path.name} (LEFT = before, RIGHT = after)", fill=(245, 166, 35), font=font)
    for idx, (slot_id, tgt, before_im, after_im) in enumerate(records):
        cx = 12 + (idx % cols) * (cell_w * 2 + 18)
        cy = 34 + (idx // cols) * (cell_h + label_h + 10)
        for sub, im in enumerate((before_im, after_im)):
            thumb = composite_checker(im)
            thumb.thumbnail((cell_w - 6, cell_h - 6), Image.Resampling.LANCZOS)
            ox = cx + sub * (cell_w + 4) + (cell_w - thumb.width) // 2
            oy = cy + (cell_h - thumb.height) // 2
            draw.rectangle((cx + sub * (cell_w + 4), cy, cx + sub * (cell_w + 4) + cell_w - 2, cy + cell_h - 2), outline=(44, 54, 68))
            sheet.paste(thumb, (ox, oy))
        draw.text((cx + 2, cy + cell_h + 2), f"{slot_id} -> {tgt.path.split('/')[-1]}", fill=(232, 236, 242), font=font)
        draw.text((cx + 2, cy + cell_h + 16), f"{tgt.width}x{tgt.height} {tgt.fmt} m={int(tgt.mipmapped)} flip={int(tgt.flip_y)}", fill=(135, 150, 170), font=font)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_path)


def make_placeholder_strip(base_dir: Path | None, out_path: Path) -> None:
    font_h = load_font(18)
    font = load_font(12)
    font_s = load_font(11)
    cols, cw, ch = 7, 260, 274
    rows = (len(SLOTS) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cw + 24, rows * ch + 66), (14, 18, 24))
    draw = ImageDraw.Draw(sheet)
    draw.text((16, 14), "MIDTOWN MADNESS REMIX — ART SLOT SPEC SHEET (14 PRIMARY SLOTS)", fill=(245, 166, 35), font=font_h)
    draw.text((16, 38), "Place upright PNG/JPG files in art/src/<slot_id>.png  |  artpack.py handles resize, flip_y, RGB565/ARGB4444/JPEG, mips & night _N derivation", fill=(160, 176, 196), font=font)

    cache: dict[str, tuple[bytes, dict[str, tuple[int, int]]]] = {}
    for arc in ("core.ar", "ui.ar"):
        p = resolve_base_archive(arc, base_dir)
        b = p.read_bytes()
        cache[arc] = (b, {n: (o, s) for n, o, s in unpack.entries(b)})

    for i, s in enumerate(SLOTS):
        t0 = s.targets[0]
        raw_arc, amap = cache[t0.archive]
        o, sz = amap[t0.path]
        orig_im = decode_any_asset(raw_arc[o:o + sz])
        if t0.flip_y:
            orig_im = orig_im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        prev = composite_checker(orig_im)
        prev.thumbnail((cw - 24, 148), Image.Resampling.LANCZOS)

        x = 12 + (i % cols) * cw
        y = 60 + (i // cols) * ch
        draw.rectangle((x + 4, y + 4, x + cw - 6, y + ch - 8), fill=(22, 28, 38), outline=(56, 70, 90))
        draw.rectangle((x + 12, y + 28, x + cw - 14, y + 180), fill=(12, 16, 22))
        sheet.paste(prev, (x + (cw - prev.width) // 2, y + 30 + (148 - prev.height) // 2))
        draw.text((x + 12, y + 10), f"P{s.priority:02d}  {s.id}", fill=(245, 166, 35), font=font)
        draw.text((x + 12, y + 186), f"{t0.archive}: {t0.path.split('/')[-1]}", fill=(232, 236, 242), font=font_s)
        tags = [f"{s.width}x{s.height}", t0.fmt.upper(), f"flip={int(t0.flip_y)}"]
        if t0.mipmapped:
            tags.append("mips")
        else:
            tags.append("nomip")
        if s.chromakey:
            tags.append("CKEY")
        if s.tile != "none":
            tags.append(f"tile:{s.tile}")
        draw.text((x + 12, y + 202), " · ".join(tags)[:36], fill=(128, 194, 214), font=font_s)
        draw.text((x + 12, y + 219), s.summary[:34], fill=(176, 188, 204), font=font_s)
        draw.text((x + 12, y + 235), f"+{len(s.targets)-1} derived/sibling" if len(s.targets) > 1 else "single target", fill=(120, 134, 154), font=font_s)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_path)
    print(f"Wrote placeholder spec sheet: {out_path} ({sheet.width}x{sheet.height})")


# ---------------------------------------------------------------------- pack
def pack_archive(archive: str, src_dir: Path, base_dir: Path | None, out_dir: Path, slot_filter: set[str] | None) -> int:
    base_path = resolve_base_archive(archive, base_dir)
    base_bytes = base_path.read_bytes()
    base_entries = list(unpack.entries(base_bytes))
    base_map = {n: (o, s) for n, o, s in base_entries}
    node_map = map_path_to_nodes(base_bytes)

    work = bytearray(base_bytes)
    manifest_items = []
    preview_records = []
    replaced_paths: set[str] = set()

    for s in SLOTS:
        if slot_filter and s.id not in slot_filter:
            continue
        arc_targets = [t for t in s.targets if t.archive == archive]
        if not arc_targets:
            continue
        src_path = find_source_file(src_dir, s.id)
        if not src_path:
            continue
        src_im = Image.open(src_path)
        src_im.load()
        src_sha = sha256_bytes(src_path.read_bytes())

        for t in arc_targets:
            if t.path not in base_map:
                raise KeyError(f"Asset {t.path} not found in {archive}")
            orig_off, orig_sz = base_map[t.path]
            orig_raw = base_bytes[orig_off:orig_off + orig_sz]

            # Allow optional dedicated night source override (<slot>_night.png)
            use_im = src_im
            used_src = src_path
            derived_from = None
            if t.optional_override:
                ov = find_source_file(src_dir, t.optional_override)
                if ov:
                    use_im = Image.open(ov)
                    use_im.load()
                    used_src = ov
                elif t.night_mode:
                    use_im = derive_night_variant(src_im, t.night_mode)
                    derived_from = f"{src_path.name} ({t.night_mode} night grade)"
            elif t.night_mode:
                use_im = derive_night_variant(src_im, t.night_mode)
                derived_from = f"{src_path.name} ({t.night_mode} night grade)"

            new_raw = encode_target(use_im, t, orig_raw)
            vinfo = verify_encoded_asset(new_raw, t)

            if len(new_raw) == orig_sz:
                work[orig_off:orig_off + orig_sz] = new_raw
            else:
                work.extend(bytes(-len(work) % 16))
                new_off = len(work)
                work.extend(new_raw)
                for node_idx in node_map[t.path]:
                    pos = 16 + node_idx * 12
                    flags = unpack_from("<I", work, pos + 4)[0] & 0xFF800000
                    pack_into("<II", work, pos, new_off, flags | len(new_raw))

            replaced_paths.add(t.path)
            before_im = decode_any_asset(orig_raw)
            after_im = decode_any_asset(new_raw)
            if t.flip_y:
                before_im = before_im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
                after_im = after_im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            preview_records.append((s.id, t, before_im, after_im))
            manifest_items.append(dict(
                slot=s.id,
                archive=archive,
                path=t.path,
                source=str(used_src),
                source_sha256=sha256_bytes(used_src.read_bytes()) if used_src != src_path else src_sha,
                derived=derived_from,
                format=t.fmt,
                flip_y=t.flip_y,
                mipmapped=t.mipmapped,
                chromakey=t.chromakey,
                orig_size=orig_sz,
                new_size=len(new_raw),
                out_sha256=sha256_bytes(new_raw),
                verified=vinfo,
            ))

    if not replaced_paths:
        print(f"{archive}: no matching source files in {src_dir} — skipped.")
        return 0

    out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir / archive
    tmp_path = out_path.with_suffix(out_path.suffix + ".tmp")
    tmp_path.write_bytes(work)
    tmp_path.replace(out_path)

    # Full read-back roundtrip verification
    rt_bytes = out_path.read_bytes()
    rt_entries = list(unpack.entries(rt_bytes))
    assert [n for n, _, _ in rt_entries] == [n for n, _, _ in base_entries], "Entry list changed!"
    untouched = 0
    for (n, bo, bs), (_, ro, rs) in zip(base_entries, rt_entries, strict=True):
        if n in replaced_paths:
            assert rs <= MAX_ARES_FILE_SIZE
            continue
        assert bs == rs and base_bytes[bo:bo + bs] == rt_bytes[ro:ro + rs], f"Untouched asset mutated: {n}"
        untouched += 1
    rt_map = {n: (o, s) for n, o, s in rt_entries}
    for item in manifest_items:
        ro, rs = rt_map[item["path"]]
        assert sha256_bytes(rt_bytes[ro:ro + rs]) == item["out_sha256"], f"Roundtrip SHA mismatch: {item['path']}"

    manifest = dict(
        archive=archive,
        base_archive=str(base_path),
        base_sha256=sha256_bytes(base_bytes),
        out_archive=str(out_path),
        out_sha256=sha256_bytes(rt_bytes),
        out_size=len(rt_bytes),
        total_entries=len(rt_entries),
        replaced_count=len(replaced_paths),
        untouched_verified=untouched,
        items=manifest_items,
    )
    manifest_path = out_dir / f"manifest_{archive}.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n")
    sheet_path = out_dir / f"contact_sheet_{archive}.png"
    build_contact_sheet(preview_records, sheet_path)
    print(f"{archive}: packed {len(replaced_paths)} asset(s), verified {untouched} untouched byte-exact -> {out_path} ({len(rt_bytes)} bytes)")
    print(f"  manifest: {manifest_path}")
    print(f"  preview : {sheet_path}")
    return len(replaced_paths)


def main() -> int:
    ap = argparse.ArgumentParser(description="Validate & pack replacement art for Midtown Madness Remix.")
    ap.add_argument("--archive", choices=("core.ar", "ui.ar", "all"), default="all")
    ap.add_argument("--src", type=Path, default=Path("art/src"))
    ap.add_argument("--base-dir", type=Path, default=None, help="Base archive directory (defaults to remix/ then game/, read-only).")
    ap.add_argument("--out-dir", type=Path, default=Path("art/out"), help="Output directory (defaults to art/out).")
    ap.add_argument("--slots", type=str, default="", help="Comma-separated slot IDs to include.")
    ap.add_argument("--check", action="store_true", help="Validate slot files without writing archives.")
    ap.add_argument("--placeholder", action="store_true", help="Generate art/src/PLACEHOLDER_strip.png slot spec sheet.")
    args = ap.parse_args()

    slot_filter = {x.strip() for x in args.slots.split(",") if x.strip()} or None
    if slot_filter:
        unknown = slot_filter - set(SLOT_MAP)
        if unknown:
            ap.error(f"Unknown slot(s): {sorted(unknown)}")

    if args.placeholder:
        make_placeholder_strip(args.base_dir, Path("art/src/PLACEHOLDER_strip.png"))
        if not args.check and len(sys.argv) == 2:
            return 0

    if args.check:
        _, errs = check_sources(args.src, slot_filter)
        return 1 if errs else 0

    archives = ("core.ar", "ui.ar") if args.archive == "all" else (args.archive,)
    total = 0
    for arc in archives:
        total += pack_archive(arc, args.src, args.base_dir, args.out_dir, slot_filter)
    if total == 0:
        print("No assets packed. Drop PNG/JPG files named <slot_id>.png into art/src/ (see --placeholder or notes/art_slots.md).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
