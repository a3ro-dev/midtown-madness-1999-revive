"""Build and optionally package the Win32 proxy on the current host."""
import wave
import argparse
import json
from pathlib import Path
import subprocess
import sys
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
DLL = ROOT / "build/SDL3.dll"


def run(*args):
    return subprocess.run(args, cwd=ROOT, check=True, stdout=subprocess.PIPE, text=True).stdout


def build():
    DLL.parent.mkdir(exist_ok=True)
    run(sys.executable, "-c", "import hud_native as hud; hud.NOTES = hud.BUILD; "
        "hud.build_guide(); hud.build_hints(); hud.build_tips(); hud.build_cluster()")
    run("llvm-dlltool", "-m", "i386", "-k", "-d", "packaging/win.def", "-l", "build/win.lib")
    run("llvm-dlltool", "-m", "i386", "-d", "packaging/base.def", "-l", "build/base.lib")

    shader = "".join((ROOT / name).read_text(encoding="utf-8") for name in (
        "header.glsl", "vendor/ffx_a.h", "vendor/ffx_fsr1.h", "effect_next.glsl",
    ))
    (DLL.parent / "effect.frag").write_text(shader, encoding="utf-8")
    run("glslangValidator", "-S", "frag", "build/effect.frag")
    (DLL.parent / "shader.h").write_text(json.dumps(shader) + "\n", encoding="ascii")

    with (DLL.parent / "samples.h").open("w") as header:
        for cue in ("shift", "kerb", "relay", "crush", "dent"):
            with wave.open(str(ROOT / "sfx" / (cue + ".wav"))) as wav:
                if (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) != (24000, 1, 2):
                    raise ValueError(cue)
                pcm = wav.readframes(wav.getnframes())
                if not 100 < len(pcm) <= 24000:
                    raise ValueError(cue)
                header.write("static const Byte sound_" + cue + "[]={" + ",".join(map(str, pcm)) + "};\n")
    run("clang", "--target=i686-windows-msvc", "-Os", "-ffreestanding",
        "-fno-stack-protector", "-c", "renderer.c", "-o", "build/mod.obj")
    run("lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x86",
        "/def:packaging/exports.def", "build/mod.obj", "build/win.lib", "build/base.lib",
        "/implib:build/SDL3.lib", "/out:build/SDL3.dll")

    headers = run("llvm-readobj", "--file-headers", "--coff-exports", "build/SDL3.dll")
    expected = {line.split("=")[0] for line in
                (ROOT / "packaging/exports.def").read_text().splitlines()[2:]}
    actual = {line.strip().removeprefix("Name: ") for line in headers.splitlines()
              if line.lstrip().startswith("Name: ")}
    if "IMAGE_FILE_MACHINE_I386" not in headers or actual != expected:
        raise ValueError("SDL3.dll has the wrong machine type or export table")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", action="store_true", help="also create the mod-only ZIP")
    args = parser.parse_args()
    try:
        build()
        print(DLL)
        if args.package:
            archive = DLL.with_name("midtown-remix-win32.zip")
            with ZipFile(archive, "w", compression=ZIP_DEFLATED) as bundle:
                for source, name in (
                    ("build/SDL3.dll", "SDL3.dll"),
                    ("LICENSE", "LICENSE"),
                    ("packaging/install.py", "install.py"),
                    ("packaging/README.md", "README.md"),
                    ("vendor/ffx_a.h", "notices/ffx_a.h"),
                    ("vendor/ffx_fsr1.h", "notices/ffx_fsr1.h"),
                ):
                    bundle.write(ROOT / source, name)
            print(archive)
    except subprocess.CalledProcessError as error:
        if error.stdout:
            print(error.stdout, file=sys.stderr, end="")
        parser.exit(1, f"{error}\n")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
