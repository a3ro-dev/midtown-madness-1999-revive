# Build and install the Win32 mod

You need a local copy of Open1560 build 104 with its matching Win32 SDL3.dll
and your own Midtown Madness game data. Work in a separate game copy and close
the game before installing, updating, or restoring. The installer checks the
executable and stock SDL hashes before making changes.

## Install from the ZIP

Extract the entire ZIP. Run the installer with the path to the directory
containing Open1560.exe. Python 3.9 or newer is sufficient for installation.

Windows (PowerShell)

```powershell
py -3 install.py "C:\Games\Midtown Madness\remix"
```

Linux or macOS

```sh
python3 install.py "$HOME/Games/MidtownMadness/remix"
```

On first install, the script saves the matching SDL3.dll as base.dll. It then
replaces SDL3.dll with the mod. Run the same command with a new package to
update. To restore stock SDL3.dll, append `--restore`. The backup remains
available for future installations.

## Launch

- **Windows** requires support for 32-bit Windows applications. Start
  Open1560.exe from its game directory.
- **Linux** requires Wine with 32-bit Windows application support. In the
  game directory, run `wine Open1560.exe` using your own Wine prefix. Use the
  project launcher separately if you have configured its host tools.
- **macOS** requires a Wine-based compatibility layer that can run 32-bit
  Windows applications, such as a suitable CrossOver bottle. Open the
  executable from the game copy in that bottle. The renderer uses GLSL 4.50
  and modern OpenGL entry points. The compatibility layer must expose them
  for the presentation effects to initialize. Test graphics and controller
  behavior with your particular compatibility layer and driver.

The ZIP contains the mod DLL, installer, this guide, and the shader header
notices. Supply the game, Open1560, stock SDL, and your compatibility layer
separately. The optional Vulkan lighting process and machine-specific launcher
setup are installed separately.

## Build from source

Install Python 3.9+, Clang, LLD, LLVM (`llvm-dlltool` and `llvm-readobj`),
glslangValidator, ImageMagick, and a local bold sans-serif font. Put the tools
on PATH. Set `REMIX_FONT` to the absolute font path if your system uses a
different location from `/usr/share/fonts/noto/NotoSans-Bold.ttf`.
See the source repository's workflow for the tool packages and font paths
used on Ubuntu, Windows (MSYS2 CLANG64), and macOS (Homebrew).

From the repository root, build with `python3 packaging/build.py --package`
(on Windows, `python packaging/build.py --package`). This produces
`build/SDL3.dll` and `build/midtown-remix-win32.zip` without installing
anything into a game directory. From source, run `packaging/install.py`
in place of `install.py` in the examples above. On Bash hosts,
`./build.sh /path/to/game-copy` builds and installs in one step.
`./build.sh` uses `~/Games/MidtownMadness/remix`.

The build validates the shader and checks the DLL machine type and export
table. Run `python3 packaging/test_install.py` after building to test
installation and restore with temporary files. CI runs these checks on all
three build hosts. Runtime graphics, compatibility layers, and controls
require separate testing with a local game copy.
