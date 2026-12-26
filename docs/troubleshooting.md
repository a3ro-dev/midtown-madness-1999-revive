# Troubleshooting

Start by preserving the original game data, working archives, DLLs, profiles and logs. Stop the game before replacing files. For an agent, inspect scripts and paths before executing them: `build.sh` installs a DLL, the asset scripts replace archives, and `lab-test.sh` launches a game.

| Symptom | Check | Next step |
| --- | --- | --- |
| Launcher exits immediately | Hash of `remix/Open1560.exe`; whether another session holds `session.lock`; `remix.log` | Use the expected binary and close the other session. Do not remove a lock from a running process. |
| No game window or graphics errors | `remix.log`, `remix/Open1560.log`, `lighting.log`; Wine and Vulkan/32-bit driver availability | The launcher hardcodes NVIDIA Zink and an ICD path. Adapt only after checking the target system; lighting failure and game failure are separate issues. |
| Build fails at a tool or header | Read the failing command in `build.sh`; verify the tools and Python dependencies in [setup](setup.md) | Install or provide the missing tool in the intended environment; do not copy an unknown DLL over `base.dll`. |
| Game fails after DLL rebuild | Confirm the executable hash, `base.dll` provenance and backup | Restore the previously working `SDL3.dll` and `base.dll` with the game stopped. A proxy accidentally saved as `base.dll` can cause forwarding problems. |
| Missing textures or broken archives | Check that the working archives came from matching original data and that `tune.py` ran before `materials.py` | Restore backed-up working archives. Never overwrite the original `game/` copies to repair `remix/`. |
| Controller does not respond or bindings are wrong | Connect before launch; confirm Joystick and the selected profile | Back up the profile before changing bindings. The local combined trigger axis cannot express simultaneous independent throttle and brake. |
| Agent bridge has stale data | Confirm which `agent.bin` path `mcb.py` resolves and whether the game is actually running | Do not interpret an existing file alone as a live session. Keep any control server local and stop it when unused. |
| Multiplayer cannot connect | The current launcher uses `--unshare-net` | Multiplayer is a future milestone; don't remove isolation and claim support without a separate design and test. |

Logs and profiles can contain local paths or personal data. Review them before sharing. The local screenshots and historical measurements are not a substitute for a new test after changes.

## Optional extensions

- **No agent steering** — Start with `MMR_AGENT_PAD=1` when there is no controller and select Joystick. Check the [bridge path and ticking state](agents.md).
- **No traffic changes** — Check that npc.bin changes during a drive. Inspect npc-director.log. If CUDA fails, traffic rules continue locally. Follow the [separate model test](../NPC.md) before attributing decisions to D3.
- **No ray lighting** — Check for a changing camera in lighting.log and received frames in remix.log. A successful sample camera alone only proves that the worker runs. The optional worker needs Vulkan ray queries and a local Chicago mesh.
- **Build fails during HUD generation** — Set REMIX_FONT to a readable bold font and ensure ImageMagick is on PATH. On Windows prefer magick.exe over the unrelated Windows convert utility.
- **Wrong SDL hash** — Obtain a matching stock copy from the same build. Keep saves separate. Never rename an unverified mod DLL to base.dll.
- **Mac or Windows rendering errors** — Check the OpenGL and GLSL versions in the game log. Restore the original DLL if the graphics driver or compatibility layer lacks the required entry points.
