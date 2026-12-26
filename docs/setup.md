# Local setup and build

## What you need

This guide describes the existing Linux installation at `~/Games/MidtownMadness`, not a fully automated fresh install. Supply your own legally obtained Midtown Madness data and a compatible Open1560 build. The observed installation has `game/` (original data), `remix/` (working copy), `prefix/` (Wine prefix), `runtime/`, and a root-level launcher. Original game files and profiles should remain backed up outside the working copy.

The launcher accepts only Open1560 build 104 with this SHA-256:

```text
1674cee6a79230a490aef4d36cbe865cd5055bef58ca7df1ab83949239f7c724
```

Check it without running the game:

```sh
sha256sum ~/Games/MidtownMadness/remix/Open1560.exe
```

The offsets in the DLL are tied to this binary. A different version needs a new layout investigation, not a bypass of the hash check. The local `remix/` also needs matching game archives, the upstream SDL3 DLL, and configuration. The precise creation of the Wine prefix and runtime is not captured by the current scripts; do not assume copying this repository alone recreates them.

## Build the DLL

Follow the [cross-platform packaging guide](../packaging/README.md). A build-only check uses `python3 packaging/build.py --package`. Running `./build.sh` without options also installs into the default game folder. The installer verifies both upstream hashes and retains the original SDL library as `base.dll`.

## Optional asset rebuild

`python tune.py` reads `game/core.ar` and `game/audio.ar` and replaces the corresponding archives in `remix/`. `python materials.py` then modifies `remix/core.ar` using the original core archive; order matters. Both target the fixed home-directory installation, even if the DLL was built elsewhere. Back up the destination archives and profiles first. NumPy and Pillow are needed; these scripts can be time and disk intensive. They do not create the original files.

```sh
python tune.py
python materials.py
python test_mod.py
```

The last test expects the local archives and `remix/players/player0.before-controls`; it checks specific counts for this installation, not general compatibility. Use a separate game copy for live testing.

## Running, when desired

The existing root-level `remix-play` expects `runtime/`, `prefix/`, `home/`, `remix/`, `lighting`, `lighting.spv`, Bubblewrap, Wine and the NVIDIA Vulkan ICD at the paths in the script. It edits `remix/video.cfg`, starts lighting, and writes logs. Native mode is the default; `remix-play fsr` selects the lower input resolution. It isolates the game from the network. These machine-specific prerequisites must be adapted and tested for other systems. Connect a controller before launching and select Joystick in the game; the local profile's bindings are shown in the menu screenshot. The two triggers share an axis in that profile.

`build-lighting.sh` writes into the game root and executes a lighting self-test; it also expects Vulkan headers under `build/vk/usr/include`. It is separate from `build.sh` and is not a portable dependency installer.


For optional Linux lighting, install Vulkan development headers, a C++ compiler and glslangValidator. With the game closed and the directory layout above, run `python3 geometry.py` with NumPy installed, then follow the vehicle build steps below to supply cars.xyz before running `bash build-lighting.sh`. The test writes a sample camera into the lighting exchange file. Place `remix-play` and `npc_director.py` side by side in the game root. See [GPU setup](../NPC.md). To check live lighting, compare increasing frame numbers in `lighting.log` with `RTX: received frame` in `remix.log` while driving.

### Local experimental vehicle and lighting build

Keep the game closed and save copies of the working archive, DLL, lighting executable, shader and any previous cars.xyz. Start with a texture-tuned archive that has never been through the mesh rebuild. Use the same source revision for all components. From this checkout run the following commands on the Linux test layout.

```bash
set -e
root="$HOME/Games/MidtownMadness"
python3 rebuild.py "$root/remix/core.ar" build/next
cp build/next/cars.xyz "$root/"
python3 geometry.py
bash build-lighting.sh
bash build.sh
cp build/next/core.ar "$root/remix/"
```

If the game exits when loading a vehicle, restore the saved files together. If the log reports only one instance during a drive, check the selected model and the NPC bridge. The Linux lighting worker requires the locally generated files and an NVIDIA Vulkan ray-query device. The GitHub v1.0.0 download predates this experiment.
