"""Install or restore the SDL3 proxy in a local copy of Open1560 build 104."""
import argparse
import hashlib
import os
from pathlib import Path
import tempfile

GAME_SHA = "1674cee6a79230a490aef4d36cbe865cd5055bef58ca7df1ab83949239f7c724"
SDL_SHA = "3e25a5c3ede3647ee9250e89da96374531d63984b228166f411570f731366dd7"
HERE = Path(__file__).resolve().parent
PROXY = HERE / "SDL3.dll" if (HERE / "SDL3.dll").is_file() else HERE.parent / "build/SDL3.dll"


def require_hash(path, expected):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"{path} does not match Open1560 build 104's expected files")
    return data


def replace_file(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temporary:
        staged = Path(temporary.name)
    try:
        staged.write_bytes(data)
        os.replace(staged, path)
    finally:
        staged.unlink(missing_ok=True)


def install(game, proxy, restore):
    require_hash(game / "Open1560.exe", GAME_SHA)
    original = game / "base.dll"
    active = game / "SDL3.dll"
    if original.is_symlink() or active.is_symlink():
        raise ValueError("Use a game copy with regular DLL files")
    if restore:
        replace_file(active, require_hash(original, SDL_SHA))
        return

    data = proxy.read_bytes()
    # Reject accidental selection of the stock DLL or a non-Win32 proxy.
    if len(data) < 64 or data[:2] != b"MZ":
        raise ValueError(f"{proxy} is not a Win32 DLL")
    header = int.from_bytes(data[60:64], "little")
    if (data[header:header + 6] != b"PE\0\0\x4c\x01"
            or not int.from_bytes(data[header + 22:header + 24], "little") & 0x2000
            or hashlib.sha256(data).hexdigest() == SDL_SHA):
        raise ValueError(f"{proxy} is not the Win32 mod DLL")

    if original.exists():
        require_hash(original, SDL_SHA)
    else:
        replace_file(original, require_hash(active, SDL_SHA))
    replace_file(active, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="directory containing Open1560.exe")
    parser.add_argument("--dll", type=Path, default=PROXY, help="path to the built SDL3 proxy")
    parser.add_argument("--restore", action="store_true", help="restore stock SDL3.dll from base.dll")
    args = parser.parse_args()
    try:
        install(args.game, args.dll, args.restore)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"{'Restored' if args.restore else 'Installed'} {args.game / 'SDL3.dll'}")


if __name__ == "__main__":
    main()
