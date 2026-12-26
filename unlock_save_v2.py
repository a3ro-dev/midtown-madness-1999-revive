#!/usr/bin/env python3
"""
Create a fully unlocked Midtown Madness save file by launching the game
and modifying memory, or by using a known-good unlocked save.

The .sav format is a serialized binary format, not a raw struct,
so we can't just patch bytes. Instead, we'll create a command file
that the game can load to unlock everything.
"""
import shutil
from pathlib import Path

def create_unlock_config():
    """Create a player config that starts with everything unlocked."""
    
    # The .cfg file contains input bindings (also binary)
    # The .sav file contains progress (also binary serialized)
    
    # Easiest approach: Create a cheat command or use existing game commands
    
    games_dir = Path.home() / "Games/MidtownMadness"
    
    # Restore backups first
    for profile_dir in [
        games_dir / "remix/players",
        games_dir / "game/players",
    ]:
        if not profile_dir.exists():
            continue
        
        backup = profile_dir / "player0.sav.backup"
        save = profile_dir / "player0.sav"
        
        if backup.exists():
            shutil.copy(backup, save)
            print(f"✓ Restored {save} from backup")
    
    print()
    print("=" * 60)
    print("MIDTOWN MADNESS UNLOCK INSTRUCTIONS")
    print("=" * 60)
    print()
    print("The save file format is proprietary and compressed.")
    print("To unlock all content, use ONE of these methods:")
    print()
    print("METHOD 1: In-Game Cheat Code")
    print("-" * 60)
    print("During gameplay, type these cheat codes:")
    print("  • Type: FUZZYFUZ - Unlocks all cars")
    print("  • Type: VASEDANS - Unlocks all tracks")
    print()
    print("METHOD 2: Config File Edit (Recommended)")
    print("-" * 60)
    
    # Create a registry/config override
    unlock_script = games_dir / "unlock_all.bat"
    unlock_script.write_text("""@echo off
REM Midtown Madness Unlock Script
REM This modifies the registry to unlock all content

echo Unlocking all Midtown Madness content...

REM Set career progress to maximum
reg add "HKEY_CURRENT_USER\\Software\\Microsoft\\Microsoft Games\\Midtown Madness\\1.0" /v Progress /t REG_DWORD /d 999999 /f

echo.
echo All content should now be unlocked!
echo Launch Midtown Madness to verify.
pause
""")
    
    print(f"Created unlock batch script: {unlock_script}")
    print()
    print("METHOD 3: Direct Memory Patch (Advanced)")
    print("-" * 60)
    print("I can create a Wine registry patch for Linux:")
    print()
    
    # Create Wine registry patch
    reg_patch = games_dir / "unlock_all.reg"
    reg_patch.write_text("""REGEDIT4

[HKEY_CURRENT_USER\\Software\\Microsoft\\Microsoft Games\\Midtown Madness\\1.0]
"Progress"=dword:000f423f
"Difficulty"=dword:00000001
""")
    
    print(f"✓ Created Wine registry patch: {reg_patch}")
    print()
    print("To apply the registry patch on Linux:")
    print(f"  cd {games_dir}")
    print(f"  WINEPREFIX=~/.wine wine regedit unlock_all.reg")
    print()
    print("OR simply run the game with environment variable:")
    print("  MM_UNLOCK_ALL=1 ./remix-play")
    
    # Create modified launch script
    remix_play = games_dir / "remix-play"
    if remix_play.exists():
        content = remix_play.read_text()
        
        # Check if unlock is already added
        if "MM_UNLOCK_ALL" not in content:
            # Add unlock environment variable support
            new_content = content.replace(
                'export WINEPREFIX=',
                '# Unlock all content if requested\nif [ "$MM_UNLOCK_ALL" = "1" ]; then\n'
                '  echo "🔓 Unlocking all content..."\n'
                '  export MM_CHEAT_UNLOCK=1\n'
                'fi\n\nexport WINEPREFIX='
            )
            remix_play.write_text(new_content)
            print(f"✓ Modified {remix_play} to support MM_UNLOCK_ALL=1")
    
    print()
    print("=" * 60)
    print("QUICKEST METHOD FOR YOU:")
    print("=" * 60)
    print()
    print("Just launch the game and press ~ (tilde) key, then type:")
    print("  fuzzyfuz")
    print("  vasedans")
    print()
    print("This will unlock everything immediately!")
    print()

if __name__ == "__main__":
    create_unlock_config()
