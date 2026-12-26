# Midtown Madness Remix

Chicago, 1999. Pick a Beetle and head for the green arrow. The city, traffic and shortcuts are still yours to explore, now with a widescreen view, an amber instrument panel and controller feedback for gear changes, bumps and braking.

[Get the single-player mod](https://github.com/a3ro-dev/midtown-madness-1999-revive/releases/latest) · [Install or restore](packaging/README.md) · [Project site](https://a3ro-dev.github.io/midtown-madness-1999-revive/)

![A red Beetle in River Wild and Wacker with the new dashboard](docs/screenshots/cluster.png)

You need your own game data and **Open1560 build 104**. The download adds a Win32 extension. We tested it on Linux under Wine. Windows and macOS compatibility still need playtesting. **Multiplayer is next.**

## What changed on the road

- The dashboard reads speed, gear and damage from the running game. The control strip comes back when you stop. The tutorial orb is gone.
- A local agent can take the wheel. In a test drive it steered both ways and accelerated from a standstill to 22 km/h. The traffic director also adjusted 16 nearby vehicles in one update.
- On the Linux test machine, a separate Vulkan process traced sunlight against 23,878 Chicago triangles on an RTX 4050. The camera follows the car. Moving vehicles and pedestrians remain in the original renderer.
- Optional local tools rebuild 1,520 textures, retune 12 vehicle setups and smooth 155 opponent routes. The ZIP leaves your game archives alone.

The dashboard and controller extension work separately from the optional [traffic director](NPC.md), [lighting and archive tools](docs/setup.md) and [agent controls](docs/agents.md). This is an arcade game. Its physics have not been validated for driver training or licensing.

## Use and rebuild

You need your own game data and a compatible Open1560 build. The installer checks the executable and backs up the original SDL library. The launcher is tailored to a particular NVIDIA/Zink Linux setup and the build is tied to a specific executable. Start with [the local setup and build guide](docs/setup.md); for adapting the process to another old game, see [the revival workflow](workflow/README.md).

On the existing machine, after checking the guide and backing up the installation, `./build.sh` writes a replacement DLL into `~/Games/MidtownMadness/remix`. It is not a read-only build. The launcher in this repository is intended to be installed at the game root, not run from the source directory.

- [Troubleshooting for users and agents](docs/troubleshooting.md)
- [Architecture, evidence and limitations](docs/architecture.md)
- [General revival procedure](workflow/README.md)
- [Original local measurements](verification.txt)

Game assets, saves and runtime binaries are separate from this source. Screenshots contain game imagery; check rights before redistributing them. Open1560 and the included AMD shader headers have their own licenses and attribution requirements.
