# Architecture and evidence

## Data flow

1. The Wine-hosted Open1560 executable loads `remix/SDL3.dll`, the proxy built by [build.sh](../build.sh). Pinned exports forward other SDL calls to `base.dll`; the wrapper intercepts selected controller and presentation calls.
2. [renderer.c](../renderer.c) uses [driving.h](../driving.h), [suspension.h](../suspension.h), [agent.h](../agent.h), [coach_native.h](../coach_native.h), [lighting.h](../lighting.h), and a generated shader assembled from [effect_next.glsl](../effect_next.glsl) and AMD FSR headers. It draws guidance and screen-space effects; the lower-resolution mode uses FSR 1 EASU. This is not DLSS or full-scene path tracing.
3. The local launcher starts [lighting.cpp](../lighting.cpp); its Vulkan ray-query shader uses scene data and exchanges frames through `remix/scene3.bin` (v1.0.0 used `remix/light.bin`). The rendering path can run without a valid lighting response. The existence of this experimental path is not proof of visual correctness or performance on another GPU.
4. [tune.py](../tune.py) derives gameplay/audio archives from `game/`; [materials.py](../materials.py) applies texture changes to the working core archive. The originals are inputs, not outputs.
5. [mcb.py](../mcb.py) communicates via `remix/agent.bin`. It can expose local control interfaces; treat these as control access to the game, and keep them bound to a trusted local interface.

The executable hash matters because the extension reads fields at fixed offsets. Use the installer before starting a new copy.

## Release test

On Linux, Wine ran the packaged extension in an isolated copy of River Wild & Wacker. Zink on the RTX 4050 presented 718–720 frames per roughly five seconds over the last six samples at 1920×1080 on a virtual display. These counters measure application presents. Panel delivery and input latency were not measured. The [dashboard capture](screenshots/cluster.png) used a separate software OpenGL run with hardware Vulkan lighting.

The ray worker logged 79,252 hits at the opening camera. As the car moved, its camera changed from (-612.5, 2.6, -344.7) to (-593.4, 2.6, -374.4). The game acknowledged returned frames. The 384×216 lighting buffer represents static geometry. Wet-road effects still use screen information.

A virtual controller delivered steering readings of +0.0469 and −0.0469. The bridge reported 100 ambient vehicles and applied 16 commands in one sample with deterministic traffic rules. The damage and vehicle modules supply instruments and feedback alongside the stock simulation. Standalone physics tests do not establish that every modeled force changes the running game.

## Earlier evidence

- The two unaltered PNG captures in [screenshots](screenshots/) were copied from the installation's `shots/race-00.png` and `shots/menu-00.png`. Their SHA-256 hashes are respectively `f7bfc0f6eebf10e21df634245af029eca165af2348badea497ca0d9b8a22fafd` and `de07da06485ebb3d9fb5b3e1fb8fb168635e32f687015e1055188c9cece9d232`. Capture dates and exact build configuration are not established.
- [verification.txt](../verification.txt) records prior local present-call samples: the remix sample has seven five-second intervals, median 143.94 and minimum 141.06 FPS. These are historical application counters, not a fresh benchmark, display delivery measurement, latency measurement, or general performance guarantee. [report.py](../report.py) shows the calculation.
- [test_mod.py](../test_mod.py) checks archive contents and a copied controller profile for this particular installation. The other `*_test.c` and Python tests exercise individual experimental components; passing one does not establish runtime integration.

Multiplayer remains a separate milestone. The Linux launcher isolates the game from the network.

## Local dynamic lighting experiment after v1.0.0

The Linux worker reads privately generated `cars.xyz` and `chicago.xyz`. It builds one bottom-level acceleration structure per body and rebuilds the top level for each camera request. The game supplies the selected body name, the simulation transform and up to 16 nearby vehicle poses. The latter use a compact-car proxy. The camera, poses, lighting, reflection color and projected coordinates share `remix/scene3.bin`. Use matching builds of the proxy, worker and shader.

At 384×216 the worker tests direct sun visibility, samples a diffuse direction and traces a mirror direction. For reflected points visible to the original camera it supplies a texture coordinate after a visibility check. Otherwise it approximates material color. Compositing uses the original 3D frame and estimates paint and asphalt regions. Expect aliasing, delayed reflections and occasional mismatch at silhouettes. Pedestrians, individual traffic models, wheels and deformed panels are missing from the ray scene. This is hybrid lighting, with no path-traced replacement for the original renderer.

The mesh tool subdivides existing panels and rounds curved joins while retaining stock texture coordinates. It revolves new wheel profiles for compatible playable cars. In the local archive 237 parts and detail variants went from 17,413 to 109,300 triangles. This includes alternative detail levels that never draw simultaneously.

Impact direction is inferred from velocity change. On controller and agent axes, damage reduces available throttle by up to 45%, affects steering lock and introduces a speed-dependent pull that varies under braking. A damaged wheel adds rumble linked to distance traveled. These are gameplay approximations. Controls still use the original simulation and collisions. No structural deformation solver or validated driver assessment is included.

Earshot generated five short mono effects from tick/switch, switch/lamp, thump/soft, car_door/slam and hit/metal. Cropping and fades bring the transient close to the input. SDL queues cues for signal flashes, shifts, kerbs and two impact levels. An impact interrupts quieter cues and suppresses repeat sounds for 350 ms. Set `MMR_NO_SFX=1` before launch to disable these cues.
