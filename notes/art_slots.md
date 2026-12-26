# Midtown Madness Remix — Art Slot Specification (14 Primary Slots)

Verified read-only against pristine `~/Games/MidtownMadness/game/{core.ar,ui.ar}`, live `~/Games/MidtownMadness/remix/{core.ar,ui.ar,1560.ar}`, and Open1560 source (`agigl/gltexdef.cpp`, `agi/surface.cpp`, `agigl/glbitmap.cpp`, `mmcityinfo/state.h`).

## Format & Engine Rules (Verified)

| Archive Path Pattern | On-Disk Format | Mipmaps | Row Order (`flip_y`) | Open1560 Notes |
|---|---|---|---|---|
| `core.ar`: `TEX16O/*.DDS` | RGB565 DDS (`masks=0xF800/0x07E0/0x001F/0x0`, `hdr_flags=0x2100F` or `0x3100F`) | Full chain down to `1x1` (`1 + floor(log2(max(w,h)))`) | **Bottom-up (`flip_y=True`)** | `materials.py` already 2× upscaled 1,520 `TEX16O` entries. Open1560 has **no 256px cap** (`glTexStorage2D` accepts 512/1024). Entries with `hdr_flags & 0x10000` (`AGISD_CKSRCBLT`, e.g. `VW_DASHM.DDS`) use exact `#000000` chromakey — do **not** dither black. |
| `core.ar`: `TEX16A/*.DDS` | ARGB4444 DDS (`masks=0x0F00/0x00F0/0x000F/0xF000`, `hdr_flags=0x2100F`) | Full chain down to `1x1` | **Bottom-up (`flip_y=True`)** | Skipped by `materials.py` — still at original resolution! Straight alpha (premultiplication only happens inside Open1560 if `AlphaGlow`). |
| `ui.ar`: `BMP16/*.JPG` (screen art) | Baseline non-progressive RGB JPEG (`progressive=False`, 4:4:4 recommended) | None | **Bottom-up (`flip_y=True`)** | Verified directly on `TITLE_SCREEN.JPG`, `MAIN_BACK.JPG`, `VPBUG_SHOW.JPG`, `CHICAGOCR.JPG` — raw JPEGs in `ui.ar` are stored upside-down. Keep exact `640x480` default so UI hitboxes/text line up cleanly. |
| `ui.ar`: `BMP16/CHICAGO640.JPG`, `CHICAGO320.JPG` | Baseline non-progressive RGB JPEG | None | **Top-down (`flip_y=False`)** | Verified (`upright_corr=0.990`): map images are stored **upright**, north at top, Lake Michigan on the right. |
| `ui.ar`: `BMP16/*.DDS` | RGB565 DDS (`hdr_flags=0x100F`) | **None (`mips=0`)** | **Top-down (`flip_y=False`)** | Exact pixel payload = `w * h * 2`. `SPEED.DDS` uses `#000000` as outer cutout. |

### Sky & Reflection Code Key (Verified Visually + `mmcityinfo/state.h`)
- **First letter = Time of day**: `M` Morning (`0`), `N` Noon (`1`), `S` Sunset (`2`), `D` Dark/Night (`3`) *(note: visually `SKY_DC` is starry night and `SKY_NC` is bright blue noon!)*.
- **Second letter = Weather**: `C` Clear/Sun (`0`), `F` Fog (`1`), `R` Rain (`2`), `S` Snow (`3`).
- **ARES size limit**: max single archive entry is `0x7FFFFF` bytes (8 MiB). Every target below is well under 1 MiB.
- **No trademarked logos**: omit VW/Ford/Panoz/Freightliner/Cubs/Wrigley/real brand marks; keep period-correct late-1990s/early-2000s generic Chicago styling.
- **Supply upright PNG/JPGs** in `art/src/<slot_id>.png` — `artpack.py` handles resizing, `flip_y`, RGB565/ARGB4444/JPEG conversion, mip generation, night `_N.DDS` derivation, chromakey protection, and read-back verification automatically.

---

## Primary 14 Slots (Prioritized)

### P1 — `main_menu`
- **Archive & path(s)**: `ui.ar` → `BMP16/MAIN_BACK.JPG`
- **Current → Target**: `640x480` baseline JPEG (`flip_y=True`) → `640x480` (4:3)
- **What it should depict**: Late-90s Chicago Loop meets 2026 editorial minimalism. Moody dusk/blue-hour view looking down a wet Dearborn/LaSalle canyon toward illuminated limestone Art Deco towers and steel elevated "L" tracks, warm sodium-vapour streetlamps pooling on damp asphalt. Grounded silhouettes/3/4 hero lineup of generic late-90s American vehicles (compact hatchback, classic fastback coupe, yellow cab, city transit bus) tucked into the lower-right — no floating cut-outs, no giant "MIDTOWN MADNESS" chrome wordmark competing with crisp UI buttons.
- **Safe zones**: Keep left rail (`x: 0..240`, `y: 200..465` in upright 640×480) calm dark slate/indigo gradient so yellow menu text (`Quick Race`, `Single Player`, `Multiplayer`, `Race Records`) stays ultra-legible. Keep top-right corner (`x: 410..640`, `y: 0..55`) dark/clean for `OPTIONS` + window controls. Keep top band (`y: 0..170`) uncluttered if the game's title overlay or subtle logo sits there.
- **Image-gen prompt**:
  > Wide cinematic photograph-inspired architectural illustration of downtown Chicago Loop at blue hour dusk circa 1999, subtle 2026 color grading, looking down a wet asphalt canyon toward limestone Art Deco skyscrapers and steel elevated train tracks, glowing sodium-vapour amber streetlamps casting long reflections on damp pavement, teal-indigo twilight sky fading to a warm apricot horizon. In the lower-right quadrant, two sleek generic unbranded late-1990s cars (a yellow rounded compact coupe and a dark teal classic fastback) parked slightly angled with soft warm taillights and realistic contact shadows. Left third of the frame fades cleanly into a quiet dark slate-navy atmospheric shadow gradient for menu text legibility. Top-right corner quiet and dark. No floating vehicles, no text, no logos, no trademarks, no watermarks, no border frame. 4:3 aspect ratio.

---

### P2 — `title_splash`
- **Archive & path(s)**: `ui.ar` → `BMP16/TITLE_SCREEN.JPG`
- **Current → Target**: `640x480` baseline JPEG (`flip_y=True`) → `640x480` (4:3)
- **What it should depict**: Cohesive boot/splash hero frame pairing the dusk Chicago skyline with Lake Michigan shoreline reflection, warm amber bridge lights, and dramatic low-angle motion feel — zero cheesy 1999 collage clutter or baked text (keep title area clean so any game title/overlay breathes).
- **Safe zones**: Calm dark-teal upper sky and quiet lower-center band. Avoid baking brand logos or distorted text.
- **Image-gen prompt**:
  > Moody editorial automotive key art of a Chicago riverfront drawbridge and iconic stepped limestone and glass skyline at golden-hour-into-twilight, 1999 urban atmosphere with crisp 2026 photographic polish. Low wide-angle camera skimming damp dark asphalt toward glowing steel truss arches, sodium-vapour amber lamps and warm gold office windows reflecting across teal-blue Lake Michigan mist. Faint motion trails of white headlights and ruby taillights streaking into the distance. Subtle film grain, clean shadow rolloff, rich amber-and-teal palette, generous breathing room in upper sky and center. Zero text, zero logos, zero watermarks, zero borders. 4:3 aspect ratio.

---

### P3 — `minimap_chicago`
- **Archive & path(s)**: `ui.ar` → `BMP16/CHICAGO640.JPG` (+ auto-resized `BMP16/CHICAGO320.JPG`)
- **Current → Target**: `640x719` (+ `320x360`) baseline JPEG (**`flip_y=False` — upright!**) → `640x719` (auto-derives `320x360`)
- **What it should depict**: Modern dark-mode navigation map replacing the dated beige/salmon/baby-blue 1999 diagram! **Must align 1:1 geographically with the original `CHICAGO640.JPG` geometry** (same coastline, Chicago River Y-split, Loop inner grid box, Navy Pier / Museum Campus / Meigs Field peninsula, highway cloverleaf on lower-left) so the game's moving player arrow and checkpoint dots land accurately on streets! Use charcoal-slate landmass (`#1E242D`), deep slate-teal Lake Michigan & river (`#122C3A`), muted warm-graphite city blocks (`#2B323D`), crisp thin off-white/cool-gray arterial roads (`#7B8898`), subtle amber highway highlights (`#D99B38`), muted sage parks (`#223A30`). **No baked text labels or tiny illegible street names** (or minimal clean geometric map only).
- **Image-gen prompt** *(best done as image-to-image / edit using the original upright `CHICAGO640.JPG` as exact layout reference!)*:
  > Clean modern dark-mode flat vector navigation map redrawing the EXACT same road geometry, coastline, river fork, parks, piers, islands, and highway cloverleaf as the reference Chicago game map, preserving 100% identical pixel alignment. Style: contemporary minimal automotive GPS map. Deep slate-teal water and river (#122C3A), dark matte charcoal landmass (#1E242D), subtle dark graphite city blocks (#2B323D), muted sage-green parks (#223A30), crisp thin cool-gray street lines (#7B8898), thin muted amber expressway edges (#D99B38), clean thin cyan waterfront outline. Perfectly flat orthographic top-down view, zero perspective, zero drop shadows, zero pins, zero player arrows, zero text labels, zero border frame. Exact portrait 640:719 aspect ratio.

---

### P4 — `hud_speedo`
- **Archive & path(s)**: `ui.ar` → `BMP16/SPEED.DDS` (+ auto-resized `BMP16/SPEED_HALF.DDS`)
- **Current → Target**: `194x110` (+ `97x55`) RGB565 DDS, **`mips=0`**, **`flip_y=False`**, `#000000` outer cutout → `194x110` (auto-derives `97x55`; keep exact size so dynamic digits/RPM ticks align!)
- **What it should depict**: Sleek modern brushed-graphite / anodized-aluminum rounded half-baffle instrument housing replacing the flat 1999 plastic pod. **Must preserve the exact silhouette and dark interior window cutouts** (where Open1560 composites the speed digits, gear box, red warning light, and horizontal RPM ticks!) and pure `#000000` outside the curve. Subtle dark-titanium chamfer rim, ultra-thin amber accent arc (`#FFB84D`) above the dial edge.
- **Safe zones**: Keep exact cutout boxes and outer arc from original `SPEED.DDS` (use img2img/template overlay). Outer background must be pure `#000000` (no JPEG artifacts, no soft glow bleeding into transparent black!).
- **Image-gen prompt** *(best done as edit over original `SPEED.DDS` template!)*:
  > Flat orthographic 2D game HUD speedometer housing sprite matching the EXACT outer arch silhouette and inner dark digital readout cutouts of the reference template. Modern 2026 minimal automotive cockpit style fused with late-1990s digital cluster restraint: matte dark graphite brushed metal bezel (#1B2028) with fine subtle horizontal grain, razor-thin machined gunmetal bevel highlight (#4A5568), understated thin warm amber accent pinstripe (#F5A623) along the upper curve, crisp recessed dark matte screens inside the exact same positions for digits, gear indicator, warning lamp, and bottom RPM bar. Perfectly solid pure black (#000000) background outside the curved bezel with hard clean anti-free outer edge, zero drop shadow, zero numbers or letters baked in, zero glare. Landscape 194:110 aspect ratio.

---

### P5 — `sky_sunset`
- **Archive & path(s)**: `core.ar` → `TEX16O/SKY_SC.DDS`
- **Current → Target**: `256x256` (512×512 in `remix/`) RGB565 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: Signature golden-hour/dusk Chicago Lake Michigan sky dome (**Sunset Clear**). Wraps around the horizon skybox cylinder/dome — **must tile seamlessly left-to-right (horizontal wrap)**, with a warm sodium-amber/apricot band near the bottom horizon transitioning cleanly through dusty rose and slate-periwinkle up to deep teal-indigo zenith! Realistic high-altitude stratocumulus lit warmly from below, zero sun disc clipped harshly, zero buildings or trees baked into the bottom edge.
- **Image-gen prompt**:
  > Seamless horizontally-tileable sky dome texture looking toward a late-1990s Midwest sunset over Lake Michigan, photographed on fine-grain 35mm film with 2026 dynamic range. Bottom horizon band glows muted warm amber and pale apricot (#E89A54 to #F2C080), transitioning smoothly upward through smoky slate-violet (#5E607A) to deep cool teal-indigo at the top zenith (#142842). Delicate broken stratocumulus and cirrus clouds lit warm copper on their undersides with soft cool-blue cloud tops. No harsh clipped sun orb, no silhouettes, no buildings, no birds, no text, no vignette. Left and right edges match seamlessly for cylindrical wrap. 1:1 square aspect ratio.

---

### P6 — `sky_night`
- **Archive & path(s)**: `core.ar` → `TEX16O/SKY_DC.DDS`
- **Current → Target**: `256x256` (512×512 in `remix/`) RGB565 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: Moody 2026 nocturnal Chicago sky (**Dark/Night Clear**). Replaces the harsh black-and-speckled original with authentic urban light-pollution atmosphere: faint sodium-vapour amber-brown haze band hugging the lower horizon, fading cleanly up through deep midnight slate-teal (`#0E2236`) to crisp navy zenith (`#060D1A`), subtle wispy translucent night clouds faintly backlit by the city, and restrained delicate pinpoint stars only in the upper 45% (avoid noisy salt-and-pepper RGB565 speckling!). Must wrap horizontally seamlessly.
- **Image-gen prompt**:
  > Seamless horizontally-tileable night sky texture above a major American city circa 2000 with realistic urban light pollution and 2026 cinema color grading. Lower horizon carries a subtle soft hazy sodium-vapour amber-bronze glow (#4A3222) blending softly through muted steel-blue (#1B2D44) into deep crisp teal-navy zenith (#07111F). Very soft, sparse high-altitude cloud wisps catching faint warm city underglow. Restraint with stars: only a handful of crisp subtle cool-white pinpoint stars in the upper half. Smooth tonal gradients with gentle fine film dither to prevent banding. No moon disc, no skyline silhouettes, no harsh neon, no text, no vignette. Seamless left-to-right wrap. 1:1 square aspect ratio.

---

### P7 — `refl_city_sunset`
- **Archive & path(s)**: `core.ar` → `TEX16A/REFL_SC.DDS`
- **Current → Target**: `256x256` (**untouched by `materials.py`!**) ARGB4444 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: **Hidden high-ROI upgrade!** Upright alpha-masked Chicago skyline reflection map painted onto player & traffic car bodywork and glass during Sunset Clear. Matches the original `REFL_SC.DDS` layout (glowing sunset horizon band with stepped limestone Chicago skyscrapers rising in the upper center, converging wet highway lane stripes dropping across the lower center, transparent alpha mask outside the reflected city/road silhouette — notice the engine wraps it over curved car panels!). Upgrading from blurry 256×256 ARGB4444 to crisp 512×512 dramatically lifts perceived material quality on every car on screen.
- **Image-gen prompt** *(preserve upright alpha-masked skyline+road silhouette matching reference `REFL_SC.DDS`)*:
  > Stylized high-contrast automotive reflection map matching the EXACT upright skyline-and-road layout of the reference Chicago sunset probe on a transparent (or pure black) background. Center horizon ring shows crisp dark silhouettes of stepped limestone downtown skyscrapers with glowing warm tungsten windows under smoky golden-apricot sunset clouds (#E89A54); lower center shows dark damp asphalt road with converging crisp white dashed lane reflections receding toward the skyline vanishing point. Strong specular contrast so glossy car paint pops cleanly when mapped over curved hoods and roofs. No text, no logos, no lens dirt, no rectangular border. 1:1 square aspect ratio.

---

### P8 — `road_asphalt`
- **Archive & path(s)**: `core.ar` → `TEX16O/ROAD.DDS` (+ auto-derived `ROAD_N.DDS` at `0.65×` luminance) and optional sibling `TEX16O/RINTER.DDS` (+ `RINTER_N.DDS`)
- **Current → Target**: `256x256` (512×512 in `remix/`) RGB565 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: Rich, tactile, seamlessly tileable urban Chicago asphalt — more organic character than pure FFT noise! Fine crushed granite aggregate, dark rubberized tire-wear polishing tracks subtly darker down wheel lanes, repaired tar crack snakes, subtle aggregate sheen variance (damp micro-variation that plays beautifully with `effect.glsl`'s wetness and RT shadow masks!). Neutral cool-charcoal base (`#353A40`–`#464C54`) so sunset/night lighting tints it naturally without mud. **Zero baked lane stripes or arrows** (this tiles on intersections/open stretches).
- **Image-gen prompt**:
  > Seamless tileable orthographic top-down PBR albedo texture of weathered urban Chicago street asphalt, late 1990s realism with 2026 photogrammetry sharpness. Balanced neutral cool-charcoal gray base (#3A3F46) with fine crushed dark basalt and pale limestone aggregate speckle, faint broad patched asphalt sections of slightly darker tone, delicate hairline sealed tar cracks, subtle oil-darkened wheel-track sheen, slight micro-damp variation. Even diffuse flat overcast lighting with zero directional shadows, zero painted lines, zero crosswalks, zero leaves, zero trash, zero perspective distortion. Seamless wrap on all four edges. 1:1 square aspect ratio.

---

### P9 — `road_crosswalk`
- **Archive & path(s)**: `core.ar` → `TEX16O/RWALK.DDS` (+ auto-derived `RWALK_N.DDS` at `0.65×` luminance)
- **Current → Target**: `256x256` (512×512 in `remix/`) RGB565 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: Damp weathered Chicago zebra crosswalk matching the exact **4 horizontal white thermoplastic stripes** band rhythm of the original `RWALK.DDS` (see `race-00.png`!). Slightly scuffed paint with fine tire skid darkening along the wheel paths, asphalt grain peeking through chipped stripe edges, crisp neutral off-white (`#C9CDD2`, **not clipped `#FFFFFF`** so ACES tonemap + sunlight have headroom!). Must match `road_asphalt` charcoal base so seams stay invisible at intersections!
- **Image-gen prompt**:
  > Seamless tileable orthographic top-down road surface texture showing exactly four evenly spaced horizontal thick white painted zebra crosswalk stripes over weathered dark cool-charcoal Chicago asphalt (#3A3F46), matching classic city intersection proportions. Off-white weathered thermoplastic road paint (#C8CCD2, not blown-out pure white) with realistic fine chipped edges, subtle gritty asphalt aggregate showing through scuffed tire-wear zones, faint dark rubber streaks across stripes, one subtle hairline tar seam. Completely flat diffuse lighting, zero cast shadows, zero curbs, zero manholes overlapping stripes, zero perspective. Seamless tiling left-to-right and aligned stripe spacing top-to-bottom. 1:1 square aspect ratio.

---

### P10 — `facade_loop_downtown`
- **Archive & path(s)**: `core.ar` → `TEX16O/DT_SKY01_WIN_01.DDS` (+ auto-graded warm-interior `DT_SKY01_WIN_01_N.DDS`)
- **Current → Target**: `64x64` (128×128 in `remix/`) RGB565 DDS, `flip_y=True` → `256x256` (9 mips)
- **What it should depict**: Iconic Chicago Loop architectural curtain wall replacing flat repeating 64×64 boxes visible across `menu-01.png` and `shot.jpg`! Warm weathered limestone / buff terra-cotta piers and spandrels framing recessed dark slate-blue glass office windows with subtle **interior depth cues** (Venetian blinds, ceiling strip lights, quiet warm desks in ~30% of bays — `artpack.py` cools the stone and lifts those warm amber bays when auto-deriving `_N.DDS` for night!). Even orthogonal elevation, zero perspective distortion, seamless 2D grid tiling.
- **Image-gen prompt**:
  > Seamless tileable flat orthographic architectural facade texture of a classic Chicago Loop skyscraper window bay (late-1990s Chicago, 2026 photographic crispness). One pair of tall recessed double-hung commercial windows side by side (1x2 paired bay matching original UV proportions) framed by finely weathered buff-gray limestone piers, subtle carved lintels, and dark bronze mullions. Tinted slate-teal reflective glass showing restrained interior depth: half-drawn Venetian blinds, soft cool sky reflection gradients, and warm pale-amber tungsten office glow in the right window pane. Subtle soot patina under window sills. Dead-flat front-on elevation, zero perspective, zero harsh cast shadows, zero signs, zero text, zero awnings. Seamless tiling on all four edges. 1:1 square aspect ratio.

---

### P11 — `shopfront_chicago`
- **Archive & path(s)**: `core.ar` → `TEX16O/CT_SHOP_WIN_01.DDS` (+ auto-graded warm-interior `CT_SHOP_WIN_01_N.DDS`)
- **Current → Target**: `64x64` (128×128 in `remix/`) RGB565 DDS, `flip_y=True` → `256x256` (9 mips)
- **What it should depict**: Street-level Chicago brick-and-iron storefront window (used at eye level beside the player car!). Warm aged cast-iron dark-green/charcoal window mullions, cozy warm-lit diner/record-shop/bookshop interior silhouette visible behind lightly reflective glass (shelves, warm pendant lamps, subtle blinds), weathered transom glass above, brick/stone bulkhead kickplate along the bottom. Zero readable brand names or trademarked logos — purely period-correct retro-2000s urban texture!
- **Image-gen prompt**:
  > Seamless horizontally-tileable flat orthographic street-level storefront window texture from a late-1990s Chicago neighborhood street, photographed crisp and clean for 2026 game remastering. Dark weathered charcoal-green cast-iron frame with tall plate-glass panes over a low red-brown brick bulkhead panel and narrow multi-pane transom window at top. Behind lightly dusty reflective glass: cozy warm amber tungsten pendant lamps illuminating blurred generic bookshelves, café counter silhouettes, and warm wooden wall paneling (no sharp readable text). Flat straight-on elevation, even overcast ambient light, zero harsh sun shadows, zero brand logos, zero readable signage text, zero people in front. 1:1 square aspect ratio.

---

### P12 — `checkpoint_banner`
- **Archive & path(s)**: `core.ar` → `TEX16O/CHECK_POINT_02.DDS`
- **Current → Target**: `128x128` (256×256 in `remix/`) RGB565 DDS, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: The giant overhead street banners visible in almost every race screenshot (`menu-01.png`, `now8.png`). **Must preserve the exact 4 equal horizontal stacked bands** (verified upright top-to-bottom order!):
  1. `0–25%` (top): **CHECKPOINT** (deep slate-navy with crisp amber accent bars & bold condensed sans-serif lettering!)
  2. `25–50%`: **FINISH** (crisp matte off-white/graphite with racing checkered end tabs)
  3. `50–75%`: **BANK** (brushed amber-gold / bronze banner)
  4. `75–100%` (bottom): **HIDEOUT** (muted emerald-teal motorsport banner)
  Replaces loud 1999 wrinkled plastic gradient vinyl with taut, modern motorsport-clean woven mesh banners — zero garish neon!
- **Image-gen prompt** *(verify upright lettering and exact band order before packing — `artpack.py` handles `flip_y=True` automatically!)*:
  > Flat orthographic 2D game texture atlas divided into exactly four equal horizontal rectangular banner strips stacked tightly edge-to-edge with zero gaps (each strip 4:1 wide). Subtle taut woven vinyl mesh texture with dark reinforced stitched top/bottom hems and tiny brass corner grommets. Modern motorsport-clean typography, bold condensed geometric sans-serif centered in each band: Band 1 (top, deep slate navy #132135 with thin amber horizontal accent stripes) crisp white text "CHECKPOINT"; Band 2 (crisp off-white #E4E7EC with slim subtle dark checkered end tabs) charcoal text "FINISH"; Band 3 (warm brushed amber gold #C98A2C) dark charcoal text "BANK"; Band 4 (bottom, muted deep emerald green #1D5E4C) white text "HIDEOUT". Clean flat studio lighting, zero wrinkles, zero distortion, zero drop shadows outside the strips, exact horizontal dividers at 25%, 50%, 75%. 1:1 square aspect ratio.

---

### P13 — `cockpit_beetle_dash`
- **Archive & path(s)**: `core.ar` → `TEX16O/VW_DASHM.DDS` *(primary cockpit view for the default starter car)*
- **Current → Target**: `256x256` (512×512 in `remix/`) RGB565 DDS, **`hdr_flags=0x3100F` (`AGISD_CKSRCBLT` chromakey!)**, `flip_y=True` → `512x512` (10 mips)
- **What it should depict**: Center interior dashboard panel for the starter compact hatchback (cockpit view is key for the driving-simulator goal in `notes/BRIEF.md`!). **Must match the exact UV layout of original `VW_DASHM.DDS`**: upper band above the curved dashboard cowl is **solid pure `#000000` chromakey** (where the windshield shows the live city!), center holds dark textured matte-vinyl dashboard top, air vents, compact late-90s single-DIN amber-backlit radio face, and center console trim (omit any trademarked car badge or goofy daisy unless desired — keeping a tasteful minimalist late-90s Chicago urban dash feels way sharper!).
- **Safe zones**: Pure `#000000` in the windshield region with crisp hard edge; avoid pure `#000000` inside dark plastics (`#0A0D12` minimum so chromakey never punches holes through the dashboard!). `artpack.py` disables RGB565 dithering on chromakey textures to protect `#000000`.
- **Image-gen prompt** *(best done as img2img edit referencing upright `VW_DASHM.DDS`!)*:
  > Flat orthographic interior car dashboard center texture matching the EXACT silhouette, air vent positions, cowl curve, and upper windshield cutout shape of the reference template. Late-1990s compact coupe upgraded with crisp 2026 material realism: fine matte dark-charcoal soft-touch grained vinyl (#23272E), dark satin brushed aluminum air-vent slats and subtle switchgear surrounds, understated amber-backlit (#F5A623) late-90s digital radio LCD readout with crisp clean buttons, realistic subtle leather seam stitching. The entire upper windshield cutout region MUST be completely solid pure black (#000000) with a clean hard edge (never pure black inside the plastic dash itself; keep darkest plastic >= #10141A). Even soft interior overcast lighting, zero windshield glare, zero logos, zero brand badges, zero flowers, zero text clutter. 1:1 square aspect ratio.

---

### P14 — `fx_lamp_glow_amber`
- **Archive & path(s)**: `core.ar` → `TEX16A/FXLTGLOWAMBER.DDS`
- **Current → Target**: `64x64` (**untouched by `materials.py`!**) ARGB4444 DDS, `flip_y=True`, straight alpha → `256x256` (9 mips)
- **What it should depict**: Replaces the blocky, pixelated 1999 orange blotch used on Chicago streetlamps and amber traffic signals! A silky smooth, physically motivated sodium-vapour glow halo (`#FFD9A0` hot core → `#F59B23` golden amber mid → `#C95B10` deep falloff → transparent edge) with a subtle 4-point optical diffraction glint and clean Gaussian-squared radial alpha dropping smoothly to **0 at pixel border** (no visible hard square billboard box!).
- **Image-gen prompt** *(note: `artgen.py --procedural` also generates a mathematically perfect zero-seam ARGB4444 halo with clean alpha!)*:
  > Centered radial optical sodium-vapour streetlamp glow sprite isolated on a completely pure black or transparent background, game VFX additive halo asset. Intense small warm cream-white core (#FFF0C8) smoothly blooming outward through luminous golden amber (#FF9E2C) to soft deep copper-orange (#B8480A) with ultra-smooth exponential inverse-square falloff reaching 0% opacity well before the square edges. Very subtle delicate optical star-streak spikes (4 soft feathered rays) centered tightly inside the halo. Perfectly symmetrical, zero banding, zero hard circular ring cutoff, zero smoke, zero lens dirt, zero square edge clipping. 1:1 square aspect ratio.

---

## Bonus Follow-On Slots (Verified Paths, Ready for Wave 2)

| Wave 2 Group | Verified Path(s) | Orig Format / Size | Notes |
|---|---|---|---|
| **Day / Storm Skies** | `core.ar`: `TEX16O/SKY_NC.DDS` (noon clear), `SKY_MC.DDS` (morning), `SKY_DR.DDS` (night rain), `SKY_DR_FLASH.DDS` (lightning), `BGSKY.DDS` | RGB565 `256x256` (512² in `remix/`), `flip_y=True` | Same seamless horizontal-wrap prompt recipe as P5/P6. |
| **Other Reflection Maps** | `core.ar`: `TEX16A/REFL_DC.DDS` (night), `REFL_MC.DDS` (morning), `REFL_NC.DDS` (noon) + fog/rain/snow variants | ARGB4444 `256x256` (**untouched by `materials.py`!**), `flip_y=True` | Massive night/day car-reflection jump. |
| **Missed Roads** | `core.ar`: `TEX16O/R2.DDS`, `R2C.DDS`, `R2I.DDS`, `R2_NO.DDS`, `R6.DDS`, `FREEWAY2.DDS`, `LMMALL_LOT.DDS` (+ `_FALL`/`_WIN`/`_N`) | RGB565 `256x256` (512² in `remix/`), `flip_y=True` | `materials.py` missed these! `R2`/`R6`/`FREEWAY2` carry yellow double lines & white dashed lane lines. |
| **Park & Water** | `core.ar`: `TEX16O/T_GRASS.DDS` (+ `_FALL`/`_WIN`), `TEX16O/T_WATER.DDS` (+ `_WIN`), `TEX16O/T_WALK_ALLEY.DDS` | RGB565 `64x64` (128² in `remix/`), `flip_y=True` | Lake Michigan deep teal-slate water + muted realistic Grant Park turf. |
| **Retro Signs (Genericized)** | `core.ar`: `TEX16O/H_PIZZA_SIGN.DDS` (64²), `CT_MOTEL_SIGN.DDS` (32²), `CT_LIQR_SIGN.DDS` (32²), `OT_BAR_SIGN_02.DDS` (64²), `OT_THETR_POSTER_01.DDS` (32²) | RGB565, `flip_y=True` | Replace real/dated names (`YATES`, `WRIGLEY`/Cubs `24_SIGN_ON.DDS`) with period-correct fictional Chicago businesses (`LAKEFRONT DINER`, `MIDTOWN MOTOR INN`, `STATE ST. CINEMA`). |
| **Vehicle Livery (Generic GT1)** | `core.ar`: `TEX16O/VPPANOZGT_{FT,BK,SDLFTA,SDLFTB,SDRGTA,SDRGTB}.DDS` | RGB565 `128x128` (256² in `remix/`), `flip_y=True` | Period-correct late-90s endurance livery — racing stripes, number roundel `#99`, fictional sponsors (`LAKEFRONT OIL`, `ILLINOIS AERO`), **no real brands**. |
| **Particle & Skid Atlases** | `core.ar`: `TEX16A/PARTICLES.DDS` (128² 4×4 atlas), `EXPLOSION.DDS` (256² 8×8 flipbook), `TIRE_TRACK.DDS` (32²), `FXLTGLOW.DDS` (64²), `FXLTGLOWRED.DDS` (64²), `FXLTCONE.DDS` (64²) | ARGB4444 (**untouched by `materials.py`!**), `flip_y=True` | Fixing `PARTICLES.DDS` eliminates blown-out white smoke puffs seen in `state-a.png`! |
| **Foliage Cutout** | `core.ar`: `TEX16A/T_TREE_15M.DDS` (+ `_FALL`/`_WIN`), `T_TREE_SPARCE.DDS` | ARGB4444 `256x256` / `128x128` (**untouched!**), `flip_y=True` | Crisper oak/maple leaf clusters with cleaner alpha edge. |
| **UI Cursor & Loading Cards** | `ui.ar`: `BMP16/MIDCURSOR.DDS` (32×32, `mips=0`, `flip_y=False`), `BMP16/CHICAGOCR.JPG`, `CHICAGOCI1..10.JPG`, `CHICAGOBL1..10.JPG`, `CHICAGOCH1..12.JPG`, `RESULT_BACK.JPG`, `VEH_BACK.JPG` | DDS / Baseline JPEG (`flip_y=True` for JPGs!) | Modern crisp minimal pointer replacing chunky 1999 arrow cursor in `menu-00.png` & `now8.png`. |
| **Other Cockpit Dashes** | `core.ar`: `TEX16O/{VPBULLET,VPMUSTANG99,VPCAD,VPCOP,VPBUS,VPSEMI,VPTRUCK,VPPANOZGT,PANOZ}_DASH{L,M,R}.DDS` | RGB565 `256x256` (512² in `remix/`), chromakey `0x3100F`, `flip_y=True` | Same chromakey-safe rules as P13. |

## Tooling Note: Local Image-Generation Availability
Checked read-only during design pass:
- `127.0.0.1:11434` (Ollama): only `snowflake-arctic-embed:33m` (embedding model, no image generation).
- `127.0.0.1:7437`: `qenlo-memory` daemon (not an image server).
- `127.0.0.1:9931`: `llama-server` (`vllm-d3-edge-Q8_0.gguf`, CPU text/decision model).
- No ComfyUI (`8188`), A1111/Forge (`7860`), `diffusers`, or `torch` environment found locally.

Use an external image-gen model (or run `artgen.py --prompts` to export a structured prompt pack, and `artgen.py --procedural` for clean procedural fallbacks on non-illustrative slots like `road_*`, `fx_lamp_glow_amber`, `sky_*`, `hud_speedo`).
