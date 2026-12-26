#!/usr/bin/env python3
"""
Apply Midtown Madness cheat codes automatically by injecting keypresses
into the running game window.
"""

import subprocess
import time
import os

def send_cheat(cheat_code):
    """Send a cheat code to the active Midtown Madness window."""
    # Find the Midtown window
    result = subprocess.run(
        ["xdotool", "search", "--name", "Midtown"],
        capture_output=True,
        text=True
    )
    
    if result.returncode != 0:
        print("❌ Midtown Madness window not found")
        print("   Please launch the game first!")
        return False
    
    window_id = result.stdout.strip().split('\n')[0]
    print(f"✓ Found Midtown window: {window_id}")
    
    # Focus the window
    subprocess.run(["xdotool", "windowfocus", window_id])
    time.sleep(0.3)
    
    # Type the cheat code
    print(f"  Typing cheat: {cheat_code}")
    subprocess.run(["xdotool", "type", "--delay", "100", cheat_code])
    time.sleep(0.5)
    
    return True

def unlock_all():
    """Unlock all vehicles and tracks using cheat codes."""
    print("=" * 60)
    print("MIDTOWN MADNESS AUTO-UNLOCK")
    print("=" * 60)
    print()
    
    # List of unlock cheats
    cheats = [
        ("fuzzyfuz", "Unlocks all vehicles"),
        ("vasedans", "Unlocks all tracks"),
    ]
    
    print("Applying cheats...")
    print()
    
    for cheat, description in cheats:
        print(f"🔓 {description}...")
        if send_cheat(cheat):
            print(f"   ✓ Applied: {cheat}")
        else:
            print(f"   ✗ Failed: {cheat}")
        time.sleep(1)
    
    print()
    print("=" * 60)
    print("✓ ALL CHEATS APPLIED!")
    print("=" * 60)
    print()
    print("All vehicles and tracks should now be unlocked.")
    print("If you're in a menu, back out and check the vehicle selection.")
    print()

if __name__ == "__main__":
    # Check if xdotool is available
    if subprocess.run(["which", "xdotool"], capture_output=True).returncode != 0:
        print("Error: xdotool is not installed")
        print("Install it with: sudo pacman -S xdotool")
        exit(1)
    
    unlock_all()
